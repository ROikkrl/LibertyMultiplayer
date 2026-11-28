// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "CEProfile.h"
#include <windows.h>
#include <cmath>
#include <cstring>

namespace ivmp_ce
{
inline bool PageIsExecutable(const std::uint8_t* begin, std::size_t size);

struct EntityPools
{
    using LookupHandle = void* (__thiscall*)(void*, std::uint32_t);
    using EncodeHandle = std::uint32_t (__thiscall*)(void*, const void*);

    void** peds = nullptr;
    void** vehicles = nullptr;
    LookupHandle lookup = nullptr;
    EncodeHandle encode = nullptr;

    explicit operator bool() const { return peds && vehicles && lookup && encode; }

    void* ResolvePed(std::uint32_t handle) const { return peds && *peds && lookup && handle ? lookup(*peds, handle) : nullptr; }
    void* ResolveVehicle(std::uint32_t handle) const { return vehicles && *vehicles && lookup && handle ? lookup(*vehicles, handle) : nullptr; }
};

struct Engine
{
    const std::uint8_t* base = nullptr;

    explicit operator bool() const { return base != nullptr; }

    std::uintptr_t Address(Binding id) const
    {
        return base ? reinterpret_cast<std::uintptr_t>(base) + Rva(id) : 0;
    }

    using Lookup = void* (__stdcall*)(std::uint32_t);
    using ActiveThread = void* (__cdecl*)();
    using MotionSetter = void (__thiscall*)(void*, const void*);
    using MotionGetter = void* (__thiscall*)(void*, void*);

    void* NativeHandler(std::uint32_t hash) const
    {
        const auto find = reinterpret_cast<Lookup>(Address(Binding::FindNative));
        return find ? find(hash) : nullptr;
    }

    void* ScriptThread() const
    {
        const auto get = reinterpret_cast<ActiveThread>(Address(Binding::ActiveScriptThread));
        return get ? get() : nullptr;
    }

    EntityPools Pools() const
    {
        if (!base) return {};
        constexpr std::uint32_t pedGlobal = 0x14B6F1C, vehicleGlobal = 0xEE22A4;
        constexpr std::uint32_t atHandle = 0x99D20, handleOf = 0xB7020;
        const auto address = reinterpret_cast<std::uintptr_t>(base);

        // Check the relocated operands in the three native wrappers before
        // trusting either data slot. The helper calls are tied to these wrappers
        // by the exact rel32 bytes in the Steam profile.
        std::uint32_t pedOperand = 0, carOperand = 0, playerOperand = 0;
        std::memcpy(&pedOperand, base + Rva(Binding::PedPoolNativePath) + 6, sizeof(pedOperand));
        std::memcpy(&carOperand, base + Rva(Binding::VehiclePoolNativePath) + 6, sizeof(carOperand));
        std::memcpy(&playerOperand, base + Rva(Binding::PedHandleNativePath) + 11, sizeof(playerOperand));
        if (pedOperand != address + pedGlobal || playerOperand != pedOperand || carOperand != address + vehicleGlobal ||
            !PageIsExecutable(base + atHandle, 1) || !PageIsExecutable(base + handleOf, 1)) return {};
        return { reinterpret_cast<void**>(pedOperand), reinterpret_cast<void**>(carOperand),
            reinterpret_cast<EntityPools::LookupHandle>(address + atHandle),
            reinterpret_cast<EntityPools::EncodeHandle>(address + handleOf) };
    }

    void ReadVehicleControls(const void* vehicle, float& steering, float& gas, float& brake) const
    {
        if (!vehicle || !base) return;
        const auto data = static_cast<const std::uint8_t*>(vehicle);
        std::memcpy(&steering, data + 0x1088, sizeof(float));
        std::memcpy(&gas, data + 0x1078, sizeof(float));
        std::memcpy(&brake, data + 0x107c, sizeof(float));
        if (!std::isfinite(steering)) steering = 0.0f;
        if (!std::isfinite(gas)) gas = 0.0f;
        if (!std::isfinite(brake)) brake = 0.0f;
    }

    void WriteVehicleControls(void* vehicle, float steering, float gas, float brake) const
    {
        if (!vehicle || !base) return;
        const auto data = static_cast<std::uint8_t*>(vehicle);
        std::memcpy(data + 0x1088, &steering, sizeof(float));
        std::memcpy(data + 0x1078, &gas, sizeof(float));
        std::memcpy(data + 0x107c, &brake, sizeof(float));
    }

    void SteerVehicleWheels(const void* vehicle, float steering) const
    {
        if (!vehicle || !base) return;
        const auto data = static_cast<const std::uint8_t*>(vehicle);
        std::uint8_t* wheels = nullptr;
        int count = 0;
        std::memcpy(&wheels, data + 0xf80, sizeof(wheels));
        std::memcpy(&count, data + 0xf84, sizeof(count));
        if (!wheels || count < 1 || count > 12) return;
        using SetSteering = void (__thiscall*)(void*, float);
        const auto set = reinterpret_cast<SetSteering>(Address(Binding::SetWheelSteering));
        for (int wheel = 0; wheel < count; ++wheel) set(wheels + wheel * 0x170, steering);
    }

    bool VehicleHeadlights(const void* vehicle) const
    {
        const auto data = static_cast<const std::uint8_t*>(vehicle);
        const auto mode = data[0x10c2] & 3u;
        return mode == 2u || (mode != 1u && (data[0xf15] & 1u) != 0);
    }

    // The CE collider uses aligned 16-byte vectors. IV:MP's CVector3 occupies
    // 12 bytes, so passing its address directly can read past the packet vector.
    void WriteSpeed(void* physical, Binding id, float x, float y, float z) const
    {
        if (!physical || (id != Binding::SetMoveSpeed && id != Binding::SetTurnSpeed)) return;
        const auto set = reinterpret_cast<MotionSetter>(Address(id));
        alignas(16) const float speed[4] = { x, y, z, 0.0f };
        if (set) set(physical, speed);
    }

    bool ReadSpeed(void* physical, Binding id, float& x, float& y, float& z) const
    {
        if (!physical || (id != Binding::GetMoveSpeed && id != Binding::GetTurnSpeed)) return false;
        const auto get = reinterpret_cast<MotionGetter>(Address(id));
        alignas(16) float speed[4] = {};
        if (!get || get(physical, speed) != speed) return false;
        x = speed[0]; y = speed[1]; z = speed[2];
        return true;
    }
};

inline const IMAGE_NT_HEADERS32* PeHeader(const std::uint8_t* base)
{
    if (!base) return nullptr;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) || dos->e_lfanew > 0xd00)
        return nullptr;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        nt->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER32)) return nullptr;
    return nt;
}

inline bool IsCompleteEditionBuild(const IMAGE_NT_HEADERS32* header)
{
    return header && header->FileHeader.TimeDateStamp == Timestamp &&
        header->OptionalHeader.SizeOfImage == ImageSize && header->OptionalHeader.AddressOfEntryPoint == EntryPoint;
}

inline bool PageIsExecutable(const std::uint8_t* begin, std::size_t size)
{
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(begin, &info, sizeof(info)) || info.State != MEM_COMMIT || (info.Protect & PAGE_GUARD)) return false;
    const auto access = info.Protect & 0xff;
    if (access != PAGE_EXECUTE_READ && access != PAGE_EXECUTE_READWRITE && access != PAGE_EXECUTE_WRITECOPY) return false;
    return begin - static_cast<const std::uint8_t*>(info.BaseAddress) + size <= info.RegionSize;
}

inline bool IsLegacyHookLayout(const std::uint8_t* base, const IMAGE_NT_HEADERS32* header)
{
    constexpr std::uint32_t legacySignature = 0x208C34;
    if (!base || !header || header->OptionalHeader.SizeOfImage < legacySignature + 4) return false;
    const auto location = base + legacySignature;
    return PageIsExecutable(location, 4) && Matches(location, 4, "57 E8 06 10");
}

inline Engine ResolveLoadedModule(HMODULE module)
{
    static_assert(sizeof(void*) == 4, "IV:MP runs in a 32-bit process");
    const auto base = reinterpret_cast<const std::uint8_t*>(module);
    if (!IsCompleteEditionBuild(PeHeader(base))) return {};
    for (const auto& signature : Signatures)
    {
        const auto length = (std::strlen(signature.bytes) + 1) / 3;
        if (signature.rva >= ImageSize || length > ImageSize - signature.rva ||
            !PageIsExecutable(base + signature.rva, length) ||
            !Matches(base + signature.rva, length, signature.bytes)) return {};
    }
    return { base };
}
}
