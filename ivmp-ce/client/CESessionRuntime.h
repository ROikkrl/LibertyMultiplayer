// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "CELocalPlayer.h"
#include "CERemoteActors.h"
#include "CERemoteVehicles.h"
#include "CEVehicleControl.h"
#include "CESession.h"
#include "CELog.h"
#include <Network/CNetworkModule.h>
#include <cwchar>
#include <string>

namespace ivmp_ce
{
class SessionRuntime
{
    struct Settings
    {
        char host[256]{}, nickname[MAX_NAME_LENGTH + 1]{}, password[128]{};
        unsigned short port = 0;
        bool autoConnect = false;
        bool renderPeers = false;
        bool renderVehicles = false;
        bool serverSpawn = false;
    };

    std::wstring settingsPath, networkPath;
    HMODULE library = nullptr;
    DestroyNetClientInterface_t destroy = nullptr;
    CNetClientInterface* peer = nullptr;
    Session session;
    RemoteActors actors;
    RemoteVehicles vehicles;
    VehicleControl vehicleControl;
    ULONGLONG deadline = 0, nextSync = 0, nextCommand = 0;
    std::wstring lastRequest;
    std::string notification;
    bool f9Down = false, autoAttempted = false, sentPosition = false, renderPeers = false;
    bool renderVehicles = false, serverSpawn = false;
    bool spawnApplied = false;
    bool passengerDown = false;

    void Report(const wchar_t* message)
    {
        const auto line = std::wstring(L"IV:MP CE: ") + message + L"\n";
        Log(line.c_str());
        char text[512]{};
        if (WideCharToMultiByte(CP_UTF8, 0, message, -1, text, sizeof(text), nullptr, nullptr))
            notification = text;
    }

    template<std::size_t Size>
    bool ReadText(const wchar_t* key, const wchar_t* fallback, char (&value)[Size]) const
    {
        wchar_t input[256]{};
        const DWORD length = GetPrivateProfileStringW(L"session", key, fallback, input,
            _countof(input), settingsPath.c_str());
        if (length >= _countof(input) - 1) return false;
        return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, -1,
            value, static_cast<int>(Size), nullptr, nullptr) > 0;
    }

    Settings ReadSettings() const
    {
        Settings settings;
        wchar_t portText[12]{};
        if (settingsPath.empty() ||
            !ReadText(L"host", L"", settings.host) || !settings.host[0] ||
            !ReadText(L"nickname", L"Niko", settings.nickname) || !settings.nickname[0] ||
            !ReadText(L"password", L"", settings.password) ||
            GetPrivateProfileStringW(L"session", L"port", L"9999", portText,
                _countof(portText), settingsPath.c_str()) >= _countof(portText) - 1) return settings;
        wchar_t* end = nullptr;
        const auto port = std::wcstoul(portText, &end, 10);
        if (*end || !port || port > 65535) return settings;
        settings.port = static_cast<unsigned short>(port);
        settings.autoConnect = GetPrivateProfileIntW(L"session", L"auto_connect", 0, settingsPath.c_str()) == 1;
        settings.renderPeers = GetPrivateProfileIntW(L"session", L"render_peers", 0, settingsPath.c_str()) == 1;
        settings.renderVehicles = GetPrivateProfileIntW(L"session", L"render_vehicles", 0, settingsPath.c_str()) == 1;
        settings.serverSpawn = GetPrivateProfileIntW(L"session", L"server_spawn", 0, settingsPath.c_str()) == 1;
        return settings;
    }

    static bool IsGameForeground()
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        return pid == GetCurrentProcessId();
    }

    static void OnPacket(CPacket* packet)
    {
        if (packet) Instance().session.Handle(*packet);
    }

    void ShowNotification(const Engine& engine, bool worldReady)
    {
        if (!worldReady || notification.empty()) return;
        std::uint32_t result = 0;
        NativeCall(engine).Invoke(0x0CA539D6, result, "STRING", notification.c_str(), 5000u, 1u);
        notification.clear();
    }

    void Stop()
    {
        session.Reset();
        if (peer)
        {
            peer->Shutdown(20);
            destroy(peer);
            peer = nullptr;
        }
        if (library)
        {
            FreeLibrary(library);
            library = nullptr;
        }
        destroy = nullptr;
        renderPeers = false;
        renderVehicles = false;
    }

    void Start(const Settings& settings, ULONGLONG now)
    {
        if (!settings.port)
        {
            Report(L"Set a valid host and port in ivmp-ce.ini.");
            return;
        }
        library = LoadLibraryExW(networkPath.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!library)
        {
            Report(L"Could not load Network.Core.dll beside GTAIV.exe.");
            return;
        }
        const auto verify = reinterpret_cast<VerifyVersion_t>(GetProcAddress(library, "VerifyVersion"));
        const auto create = reinterpret_cast<GetNetClientInterface_t>(GetProcAddress(library, "GetNetClientInterface"));
        destroy = reinterpret_cast<DestroyNetClientInterface_t>(GetProcAddress(library, "DestroyNetClientInterface"));
        if (!verify || !verify(NETWORK_MODULE_VERSION) || !create || !destroy)
        {
            Report(L"Incompatible IV:MP network module.");
            Stop();
            return;
        }
        peer = create();
        if (!peer || !peer->Startup())
        {
            Report(L"Could not initialize the IV:MP transport.");
            Stop();
            return;
        }
        peer->SetHost(settings.host);
        peer->SetPort(settings.port);
        peer->SetPassword(settings.password);
        peer->SetPacketHandler(OnPacket);
        session.Begin(*peer, settings.nickname);
        if (peer->Connect() != CONNECTION_ATTEMPT_STARTED)
        {
            Report(L"Could not start the IV:MP connection.");
            Stop();
            return;
        }
        deadline = now + 10000;
        sentPosition = false;
        spawnApplied = false;
        renderPeers = settings.renderPeers && PlayerSlots::Instance().Available();
        renderVehicles = settings.renderVehicles;
        serverSpawn = settings.serverSpawn;
        if (settings.renderPeers && !renderPeers) Report(L"Extra player slots are unavailable for this launch.");
        Report(L"Connecting to the IV:MP server.");
    }

    void SyncWorld(const Engine& engine, ULONGLONG now)
    {
        if (now < nextSync) return;
        nextSync = now + 16;
        const LocalPlayerReader reader(engine);
        LocalPlayer player;
        if (!reader.Read(player) || player.episode != 0)
        {
            ClearWorld(engine);
            return;
        }
        const auto move = session.TakeRelocation(serverSpawn && !spawnApplied);
        if (move.pending)
        {
            const NativeCall native(engine);
            const auto& at = move.position;
            std::uint32_t result = 0;
            native.Invoke(0x12ED0BC9, result, at.fX, at.fY, at.fZ); // REQUEST_COLLISION_AT_POSN
            native.Invoke(0x39F62BFB, result, at.fX, at.fY, at.fZ); // LOAD_SCENE
            native.Invoke(player.vehicle ? 0x6A77506A : 0x57C758F0, result, player.ped, at.fX, at.fY, at.fZ);
            if (move.hasHeading)
            {
                native.Invoke(0x46B5523B, result, player.ped, std::fmod(move.heading, 360.0f));
                spawnApplied = true;
            }
            return;
        }
        if (renderVehicles)
        {
            vehicles.Tick(engine, session.Vehicles(), player, now);
            vehicleControl.Tick(engine, player, session, vehicles, now);
            vehicleControl.ApplyCommand(engine, player, session, vehicles, now);
            const bool down = (GetAsyncKeyState('G') & 0x8000) != 0;
            if (down && !passengerDown && IsGameForeground())
                vehicleControl.UsePassengerSeat(engine, player, session, vehicles);
            passengerDown = down;
        }
        if (renderPeers) actors.Tick(engine, session, vehicles, player, now);
        OnFootMotion motion;
        if (!reader.ReadOnFoot(player, motion)) return;
        OnFootSyncData data{};
        data.vecPos = CVector3(player.x, player.y, player.z);
        data.vecMoveSpeed = CVector3(motion.vx, motion.vy, motion.vz);
        data.fHeading = motion.heading;
        data.uHealthArmour = ((motion.health & 0xffff) << 16) | (motion.armour & 0xffff);
        data.bDuckState = motion.ducking;
        if (session.SendOnFoot(data) && !sentPosition)
        {
            sentPosition = true;
            Report(L"Sent the first on-foot update from GTA IV.");
        }
    }

    void ClearWorld(const Engine& engine)
    {
        LocalPlayer player;
        if (renderVehicles && LocalPlayerReader(engine).Read(player) &&
            vehicles.IdOf(player.vehicle) != INVALID_ENTITY_ID)
        {
            std::uint32_t result = 0;
            NativeCall(engine).Invoke(0x6A77506A, result, player.ped, player.x + 2.0f, player.y, player.z);
        }
        vehicleControl.Clear(engine, session, vehicles);
        actors.Clear(engine);
        vehicles.Clear(engine);
    }

    SessionRuntime()
    {
        wchar_t executable[MAX_PATH]{};
        const auto length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
        if (!length || length == MAX_PATH) return;
        const std::wstring path(executable, length);
        const auto slash = path.find_last_of(L"\\/");
        if (slash == std::wstring::npos) return;
        const auto directory = path.substr(0, slash + 1);
        settingsPath = directory + L"ivmp-ce.ini";
        networkPath = directory + L"Network.Core.dll";
    }

public:
    static void PreparePlayerSlots(const Engine& engine)
    {
        const auto& path = Instance().settingsPath;
        if (!path.empty() && GetPrivateProfileIntW(L"session", L"render_peers", 0, path.c_str()) == 1 &&
            !PlayerSlots::Instance().Install(engine))
            Instance().Report(L"Extra player slots did not match the Complete Edition profile.");
    }

    static SessionRuntime& Instance()
    {
        // The ASI is pinned, and process exit tears down RakNet with the game.
        // Explicit disconnects release the peer outside the Windows loader.
        static auto* runtime = new SessionRuntime();
        return *runtime;
    }

    void Tick(const Engine& engine, ULONGLONG now, bool worldReady = true)
    {
        const bool down = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
        const bool toggle = down && !f9Down && IsGameForeground();
        f9Down = down;

        bool requested = false, disconnect = false;
        if (now >= nextCommand)
        {
            nextCommand = now + 250;
            wchar_t request[80]{};
            GetPrivateProfileStringW(L"session", L"request", L"", request, _countof(request), settingsPath.c_str());
            if (request[0] && lastRequest != request)
            {
                lastRequest = request;
                requested = true;
                disconnect = GetPrivateProfileIntW(L"session", L"auto_connect", 0, settingsPath.c_str()) != 1;
            }
        }
        if (requested && (peer || disconnect))
        {
            Report(L"Disconnected from the IV:MP server.");
            if (worldReady) ClearWorld(engine);
            Stop();
        }
        Settings settings;
        if (!autoAttempted || (requested && !disconnect) || (toggle && !peer)) settings = ReadSettings();
        const bool shouldConnect = !autoAttempted && settings.autoConnect;
        autoAttempted = true;
        if (toggle && peer)
        {
            Report(L"Disconnected from the IV:MP server.");
            if (worldReady) ClearWorld(engine);
            Stop();
            return;
        }
        if (!peer && !disconnect && (toggle || shouldConnect || requested)) Start(settings, now);
        ShowNotification(engine, worldReady);
        if (!peer) return;

        peer->Process();
        if (session.CompleteJoin())
        {
            Report(L"Joined the IV:MP server.");
            ShowNotification(engine, worldReady);
        }
        const auto state = session.GetState();
        if (state == Session::State::Joined && worldReady) SyncWorld(engine, now);
        else if (state == Session::State::Failed || (state != Session::State::Joined && now >= deadline))
        {
            Report(state == Session::State::Failed ? session.Status() : L"The IV:MP connection timed out.");
            if (worldReady) ClearWorld(engine);
            Stop();
        }
        ShowNotification(engine, worldReady);
    }
};
}
