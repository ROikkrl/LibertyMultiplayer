// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <windows.h>
#include <cwchar>

namespace ivmp_ce
{
inline void Log(const wchar_t* message)
{
    OutputDebugStringW(message);
    wchar_t path[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, path, _countof(path));
    if (!length || length >= _countof(path)) return;
    auto* directory = std::wcsrchr(path, L'\\');
    constexpr wchar_t name[] = L"ivmp-ce.log";
    if (!directory || directory - path + _countof(name) >= _countof(path)) return;
    std::wmemcpy(directory + 1, name, _countof(name));

    char line[1024]{};
    const int size = WideCharToMultiByte(CP_UTF8, 0, message, -1, line, sizeof(line), nullptr, nullptr);
    if (size <= 1) return;
    const HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, line, static_cast<DWORD>(size - 1), &written, nullptr);
    CloseHandle(file);
}
}
