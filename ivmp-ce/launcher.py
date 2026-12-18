import os
import queue
import socket
import threading
import tkinter as tk
import webbrowser
from pathlib import Path
from tkinter import filedialog, ttk

from ce_installer import connection, install, request_connection
from launcher_settings import load_settings, save_settings


PROFILE = "ivmp-ce"
RELEASES = "https://github.com/ROikkrl/LibertyMultiplayer/releases"
BUNDLE = Path(__file__).resolve().parent / "ce_bundle"


class Launcher:
    def __init__(self, root):
        self.root = root
        self.results = queue.Queue()
        self.busy = False
        self.log_offset = 0
        self.log_path = None
        stored = load_settings(PROFILE)
        self.options = {key: tk.StringVar(value=stored.get(key, default)) for key, default in (
            ("folder", ""), ("host", "127.0.0.1"), ("port", "9999"), ("nickname", "Niko"), ("key", ""),
        )}
        self.status = tk.StringVar(value="Выбери папку Steam с GTA IV Complete Edition 1.2.0.59.")
        root.title("LibertyMultiplayer · IV:MP Free Roam")
        root.minsize(560, 310)
        root.columnconfigure(0, weight=1)
        panel = ttk.Frame(root, padding=18)
        panel.grid(sticky="nsew")
        panel.columnconfigure(1, weight=1)

        for row, (key, label) in enumerate((
            ("folder", "Папка GTA IV"), ("host", "Адрес сервера"), ("port", "Порт"),
            ("nickname", "Ник"), ("key", "Пароль сервера"),
        )):
            ttk.Label(panel, text=label).grid(row=row, column=0, sticky="w", padx=(0, 12), pady=4)
            entry = ttk.Entry(panel, textvariable=self.options[key], show="*" if key == "key" else "")
            entry.grid(row=row, column=1, sticky="ew", pady=4)
            entry.bind("<Control-KeyPress>", self.paste)
        browse = ttk.Button(panel, text="Выбрать папку", command=self.browse)
        browse.grid(row=0, column=2, padx=(8, 0))
        patch = ttk.Button(panel, text="Установить / обновить мод", command=self.patch)
        patch.grid(row=5, column=1, sticky="w", pady=(12, 5))
        check = ttk.Button(panel, text="Проверить сервер", command=self.probe)
        check.grid(row=5, column=2, padx=(8, 0))
        connect = ttk.Button(panel, text="Подключиться", command=lambda: self.session(True))
        connect.grid(row=6, column=1, sticky="w", pady=5)
        disconnect = ttk.Button(panel, text="Отключиться", command=lambda: self.session(False))
        disconnect.grid(row=7, column=1, sticky="w", pady=5)
        self.buttons = browse, patch, check, connect, disconnect
        ttk.Button(panel, text="GitHub Releases", command=lambda: webbrowser.open(RELEASES)).grid(
            row=6, column=2, sticky="e", pady=5,
        )
        ttk.Label(panel, textvariable=self.status, wraplength=515).grid(
            row=8, column=0, columnspan=3, sticky="ew", pady=(5, 0),
        )
        self.log = tk.Text(panel, height=8, width=65, state="disabled", wrap="word")
        self.log.grid(row=9, column=0, columnspan=3, sticky="nsew", pady=(10, 0))
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.after(100, self.refresh)

    @staticmethod
    def paste(event):
        if event.keycode == 86:
            event.widget.event_generate("<<Paste>>")
            return "break"

    def browse(self):
        value = filedialog.askdirectory(parent=self.root, initialdir=self.options["folder"].get() or None)
        if value:
            self.options["folder"].set(value)
            self.patch()

    def save(self):
        save_settings({key: value.get() for key, value in self.options.items()}, PROFILE)

    def parsed(self):
        return connection(*(self.options[key].get() for key in ("host", "port", "nickname", "key")))

    def patch(self):
        try:
            folder = self.options["folder"].get().strip()
            if not folder:
                raise ValueError("Выбери папку GTA IV.")
            options = self.parsed()
            self.save()
        except (OSError, ValueError) as error:
            self.status.set(str(error))
            return

        def apply():
            _, backup = install(Path(folder), BUNDLE, options)
            status = "Мод установлен. Запусти GTA IV через Steam, загрузи сохранение и нажми F9."
            if backup:
                status += f" Резервная копия в папке игры: {backup.name}."
            return status

        self.run("Проверяю игру и устанавливаю Free Roam…", apply)

    def session(self, enabled):
        try:
            self.save()
            game = request_connection(Path(self.options["folder"].get().strip()), self.parsed(), enabled)
            path = game / "ivmp-ce.log"
            if self.log_path != path:
                self.log_path = path
                self.log_offset = path.stat().st_size if path.exists() else 0
            if enabled:
                os.startfile("steam://rungameid/12210")
                self.status.set("Запрос подключения отправлен. Ожидаю подтверждения клиента GTA IV…")
            else:
                self.status.set("Запрос отключения отправлен в GTA IV.")
        except (OSError, ValueError) as error:
            self.status.set(str(error))

    def read_log(self):
        if self.log_path is None:
            folder = self.options["folder"].get().strip()
            if folder:
                self.log_path = Path(folder) / "ivmp-ce.log"
        if self.log_path is None or not self.log_path.exists():
            return
        try:
            if self.log_path.stat().st_size < self.log_offset:
                self.log_offset = 0
            with self.log_path.open("rb") as stream:
                stream.seek(self.log_offset)
                data = stream.read(65536)
                self.log_offset = stream.tell()
            if data:
                text = data.decode("utf-8", errors="replace")
                self.log.configure(state="normal")
                self.log.insert("end", text)
                if int(self.log.index("end-1c").split(".")[0]) > 500:
                    self.log.delete("1.0", "100.0")
                self.log.see("end")
                self.log.configure(state="disabled")
                self.status.set(text.strip().splitlines()[-1].removeprefix("IV:MP CE: "))
        except OSError:
            pass

    def probe(self):
        try:
            host, port, _, _ = self.parsed()
            if port > 65398:
                raise ValueError("Для проверки сервера нужен порт не выше 65398.")
        except (OSError, ValueError) as error:
            self.status.set(str(error))
            return

        def query():
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as client:
                client.settimeout(3)
                client.connect((host, port + 137))
                client.send(b"IVMPp")
                reply = client.recv(64)
                if not reply.startswith(b"IVMPp"):
                    raise ValueError("Сервер ответил в другом формате.")
            return "Сервер IV:MP ответил на проверку."

        self.run("Проверяю доступность сервера…", query)

    def run(self, status, operation):
        if self.busy:
            return
        self.busy = True
        for button in self.buttons:
            button.state(["disabled"])
        self.status.set(status)

        def worker():
            try:
                message = operation()
            except Exception as error:
                message = f"Ошибка: {error}"
            self.results.put(message)

        threading.Thread(target=worker, daemon=True).start()

    def refresh(self):
        self.read_log()
        try:
            message = self.results.get_nowait()
        except queue.Empty:
            pass
        else:
            self.status.set(message)
            self.busy = False
            for button in self.buttons:
                button.state(["!disabled"])
        self.root.after(100, self.refresh)

    def close(self):
        if self.busy:
            return
        try:
            self.save()
        except OSError as error:
            self.status.set(str(error))
            return
        self.root.destroy()


if __name__ == "__main__":
    window = tk.Tk()
    Launcher(window)
    window.mainloop()
