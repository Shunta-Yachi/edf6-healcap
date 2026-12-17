#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>

#include "HealCapCore.h"

// ============================================================================
// EDFModLoader v1.x Plugin API (EDF6)
// ============================================================================
struct PluginInfo {
    uint32_t infoVersion;
    const char* name;
    uint64_t version;

    static constexpr uint32_t MaxInfoVer = 1;
};

static constexpr uint64_t MakePluginVersion(uint16_t major, uint16_t minor, uint16_t patch, uint16_t build) {
    return (static_cast<uint64_t>(major) << 48) |
           (static_cast<uint64_t>(minor) << 32) |
           (static_cast<uint64_t>(patch) << 16) |
           static_cast<uint64_t>(build);
}

static HMODULE g_selfModule = nullptr;
static FILE* g_logFile = nullptr;

static void LogOpen(const wchar_t* logPath) {
    if (g_logFile) return;
    _wfopen_s(&g_logFile, logPath, L"w");
}

static void LogClose() {
    if (g_logFile) {
        fflush(g_logFile);
        fclose(g_logFile);
        g_logFile = nullptr;
    }
}

static void LogMsg(const char* fmt, ...) {
    if (!g_logFile) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    fprintf(g_logFile, "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [EDF6HealCap] ",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    vfprintf(g_logFile, fmt, args);
    va_end(args);
    fprintf(g_logFile, "\n");
    fflush(g_logFile);
}

static std::wstring GetDirectoryOfModule(HMODULE mod) {
    wchar_t path[MAX_PATH] = {};
    if (GetModuleFileNameW(mod, path, MAX_PATH) == 0) {
        return L".";
    }
    wchar_t* slash = wcsrchr(path, L'\\');
    if (slash) *slash = L'\0';
    return std::wstring(path);
}

static HealCapConfig LoadConfig() {
    HealCapConfig cfg{};
    std::wstring pluginDir = GetDirectoryOfModule(g_selfModule);
    std::wstring iniPath = pluginDir + L"\\EDF6HealCap.ini";

    DWORD attrs = GetFileAttributesW(iniPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        std::wstring gameDir = GetDirectoryOfModule(nullptr);
        std::wstring altPath = gameDir + L"\\EDF6HealCap.ini";
        if (GetFileAttributesW(altPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            iniPath = altPath;
            attrs = GetFileAttributesW(iniPath.c_str());
        }
    }

    if (attrs != INVALID_FILE_ATTRIBUTES) {
        cfg.enabled = GetPrivateProfileIntW(L"HealCap", L"Enabled", 1, iniPath.c_str()) != 0;
        int rawMax = static_cast<int>(GetPrivateProfileIntW(L"HealCap", L"MaxHealOnField", 120, iniPath.c_str()));
        cfg.maxHealOnField = (rawMax < 0) ? 0u : static_cast<uint32_t>(rawMax);

        wchar_t modeBuf[64] = {};
        GetPrivateProfileStringW(L"HealCap", L"OverflowMode", L"1", modeBuf, 64, iniPath.c_str());
        cfg.overflowMode = ParseOverflowMode(modeBuf);

        LogMsg("Loaded config from INI (Enabled=%d, MaxHealOnField=%u, OverflowMode=%u/%s)",
               cfg.enabled ? 1 : 0, cfg.maxHealOnField,
               static_cast<uint32_t>(cfg.overflowMode), OverflowModeName(cfg.overflowMode));
    } else {
        LogMsg("No EDF6HealCap.ini found; using defaults (Enabled=1, MaxHealOnField=120, OverflowMode=1/BlockSpawn)");
    }
    return cfg;
}

// ============================================================================
// Pattern Scanner (targets .text section of EDF.dll)
// ============================================================================
static uint8_t* FindPatternInRange(uint8_t* base, size_t size, const int16_t* pattern, size_t patLen, size_t* outMatchCount) {
    uint8_t* firstMatch = nullptr;
    size_t matches = 0;
    if (size < patLen) {
        if (outMatchCount) *outMatchCount = 0;
        return nullptr;
    }
    const size_t limit = size - patLen;
    for (size_t i = 0; i <= limit; ++i) {
        bool ok = true;
        for (size_t j = 0; j < patLen; ++j) {
            if (pattern[j] >= 0 && base[i + j] != static_cast<uint8_t>(pattern[j])) {
                ok = false;
                break;
            }
        }
        if (ok) {
            if (!firstMatch) firstMatch = base + i;
            ++matches;
        }
    }
    if (outMatchCount) *outMatchCount = matches;
    return firstMatch;
}

static bool GetTextSection(HMODULE mod, uint8_t** outBase, size_t* outSize) {
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(mod);
    if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(reinterpret_cast<uint8_t*>(mod) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (memcmp(sec[i].Name, ".text", 5) == 0) {
            *outBase = reinterpret_cast<uint8_t*>(mod) + sec[i].VirtualAddress;
            *outSize = sec[i].Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

// ============================================================================
// Near Memory Allocator (within +/- 1.5GB so 32-bit rel jumps always reach)
// ============================================================================
static void* AllocNear(uintptr_t target, size_t size) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000;
    const uintptr_t maxDelta = 0x60000000ULL;

    uintptr_t minAddr = (target > maxDelta) ? (target - maxDelta) : gran;
    if (minAddr < reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress)) {
        minAddr = reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
    }
    uintptr_t maxAddr = target + maxDelta;
    if (maxAddr > reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress)) {
        maxAddr = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
    }

    uintptr_t cur = (target + gran - 1) & ~(gran - 1);
    while (cur < maxAddr) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<void*>(cur), &mbi, sizeof(mbi))) break;
        if (mbi.State == MEM_FREE && mbi.RegionSize >= size) {
            uintptr_t candidate = (reinterpret_cast<uintptr_t>(mbi.BaseAddress) + gran - 1) & ~(gran - 1);
            if (candidate + size <= reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize &&
                candidate < maxAddr) {
                void* p = VirtualAlloc(reinterpret_cast<void*>(candidate), size,
                                       MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
                if (p) return p;
            }
        }
        cur = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        cur = (cur + gran - 1) & ~(gran - 1);
    }

    cur = target & ~(gran - 1);
    while (cur > minAddr) {
        if (cur < gran) break;
        cur -= gran;
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<void*>(cur), &mbi, sizeof(mbi))) break;
        if (mbi.State == MEM_FREE && mbi.RegionSize >= size) {
            void* p = VirtualAlloc(reinterpret_cast<void*>(cur), size,
                                   MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (p) return p;
        } else {
            uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            if (base <= minAddr) break;
            cur = base & ~(gran - 1);
        }
    }
    return nullptr;
}

// ============================================================================
// Patch Helper
// ============================================================================
static bool WriteJumpDetour(uint8_t* patchSite, size_t patchLen, uint8_t* cave, size_t caveBytes) {
    if (patchLen < 5) return false;

    DWORD dummyProt = 0;
    VirtualProtect(cave, 0x1000, PAGE_EXECUTE_READ, &dummyProt);
    FlushInstructionCache(GetCurrentProcess(), cave, caveBytes);

    uintptr_t patchAddr = reinterpret_cast<uintptr_t>(patchSite);
    int64_t jmpRel64 = static_cast<int64_t>(reinterpret_cast<uintptr_t>(cave)) -
                       static_cast<int64_t>(patchAddr + 5);
    if (jmpRel64 < INT32_MIN || jmpRel64 > INT32_MAX) {
        LogMsg("ERROR: Code cave address out of rel32 jump range.");
        return false;
    }

    std::vector<uint8_t> detour(patchLen, 0x90);
    detour[0] = 0xE9;
    int32_t jmpRel32 = static_cast<int32_t>(jmpRel64);
    memcpy(detour.data() + 1, &jmpRel32, 4);

    DWORD oldProt = 0;
    if (!VirtualProtect(patchSite, patchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
        LogMsg("ERROR: VirtualProtect failed (err=%lu).", GetLastError());
        return false;
    }

    memcpy(patchSite, detour.data(), patchLen);
    VirtualProtect(patchSite, patchLen, oldProt, &dummyProt);
    FlushInstructionCache(GetCurrentProcess(), patchSite, patchLen);
    return true;
}

// ============================================================================
// Hook Installers
// ============================================================================
static bool InstallBlockSpawnHook(HMODULE edfMod, uint8_t* textBase, size_t textSize, uint32_t maxHealOnField) {
    static constexpr int16_t kSpawnPattern[] = {
        0x2B, 0x08, 0x78, 0x10, 0xFF, 0xC7, 0x48, 0x83, 0xC0, 0x04,
        0x83, 0xFF, 0x04, 0x72, 0xF1, 0xBF, 0x03, 0x00, 0x00, 0x00,
        0xB9, 0xE0, 0x00, 0x00, 0x00,
        0xE8,   -1,   -1,   -1,   -1,
        0x48, 0x8B, 0xD8
    };

    static constexpr int16_t kSpawnContPattern[] = {
        0x48, 0xBB, 0x65, 0x89, 0x07, 0x6C, 0x65, 0x8B, 0x58, 0x5D,
        0x4C, 0x8D, 0x3D,   -1,   -1,   -1,   -1,
        0x48, 0x8B, 0x7C, 0x24, 0x50,
        0x8B, 0x85, 0x58, 0x01, 0x00, 0x00
    };

    size_t matchCount = 0;
    uint8_t* match = FindPatternInRange(textBase, textSize, kSpawnPattern,
                                        sizeof(kSpawnPattern) / sizeof(kSpawnPattern[0]), &matchCount);
    if (!match || matchCount != 1) {
        LogMsg("ERROR: BlockSpawn pattern scan failed (matches=%zu).", matchCount);
        return false;
    }

    uint8_t* patchSite = match + 0x14;
    uintptr_t patchAddr = reinterpret_cast<uintptr_t>(patchSite);
    uintptr_t allowAddr = patchAddr + 5;

    size_t searchAvail = static_cast<size_t>((textBase + textSize) - patchSite);
    size_t searchLen = (searchAvail < 0x500) ? searchAvail : 0x500;
    size_t contMatches = 0;
    uint8_t* contSite = FindPatternInRange(patchSite, searchLen, kSpawnContPattern,
                                           sizeof(kSpawnContPattern) / sizeof(kSpawnContPattern[0]), &contMatches);
    if (!contSite || contMatches != 1) {
        LogMsg("ERROR: BlockSpawn continuation pattern scan failed (matches=%zu).", contMatches);
        return false;
    }
    uintptr_t skipAddr = reinterpret_cast<uintptr_t>(contSite);

    uintptr_t base = reinterpret_cast<uintptr_t>(edfMod);
    LogMsg("Found SpawnItems hook site at EDF.dll+0x%llX (allow=+0x%llX, skip=+0x%llX)",
           static_cast<unsigned long long>(patchAddr - base),
           static_cast<unsigned long long>(allowAddr - base),
           static_cast<unsigned long long>(skipAddr - base));

    uint8_t* cave = static_cast<uint8_t*>(AllocNear(patchAddr, 0x1000));
    if (!cave) {
        LogMsg("ERROR: Failed to allocate executable code cave near SpawnItems.");
        return false;
    }

    size_t caveBytes = 0;
    if (!BuildBlockSpawnCave(cave, 0x1000, allowAddr, skipAddr, maxHealOnField, &caveBytes)) {
        LogMsg("ERROR: Failed to build BlockSpawn code cave.");
        VirtualFree(cave, 0, MEM_RELEASE);
        return false;
    }

    if (!WriteJumpDetour(patchSite, 5, cave, caveBytes)) {
        VirtualFree(cave, 0, MEM_RELEASE);
        return false;
    }

    LogMsg("BlockSpawn hook installed successfully! Code cave at 0x%p (%zu bytes, MaxHealOnField=%u).",
           cave, caveBytes, maxHealOnField);
    return true;
}

static bool InstallAutoCollectHook(HMODULE edfMod, uint8_t* textBase, size_t textSize, uint32_t maxHealOnField) {
    // Unique signature inside ItemManager::CheckPickup (EDF.dll+0x2C8B66..0x2C8B8E).
    // Intentionally stops BEFORE EDF.dll+0x2C8B8F where EDF6AutoLoot's pattern starts!
    static constexpr int16_t kPickupPattern[] = {
        0x0F, 0x28, 0xC7,
        0x0F, 0xC6, 0xDB, 0xC6,
        0xF3, 0x0F, 0x10, 0xD9,
        0xF3, 0x0F, 0x59, 0xC7,
        0x0F, 0xC6, 0xDB, 0x27,
        0xF3, 0x0F, 0x10, 0xDA,
        0x0F, 0xC6, 0xDB, 0x39,
        0x0F, 0x59, 0xDB,
        0x0F, 0x28, 0xCB,
        0x0F, 0xC6, 0xCB, 0x55,
        0xF3, 0x0F, 0x58, 0xCB
    };

    size_t matchCount = 0;
    uint8_t* match = FindPatternInRange(textBase, textSize, kPickupPattern,
                                        sizeof(kPickupPattern) / sizeof(kPickupPattern[0]), &matchCount);
    if (!match || matchCount != 1) {
        LogMsg("ERROR: AutoCollect pattern scan failed (matches=%zu).", matchCount);
        return false;
    }

    uint8_t* patchSite = match + 0x1B;
    uintptr_t patchAddr  = reinterpret_cast<uintptr_t>(patchSite);
    uintptr_t resumeAddr = patchAddr + 6;
    uintptr_t base       = reinterpret_cast<uintptr_t>(edfMod);

    LogMsg("Found CheckPickup hook site at EDF.dll+0x%llX (resume=+0x%llX)",
           static_cast<unsigned long long>(patchAddr - base),
           static_cast<unsigned long long>(resumeAddr - base));

    uint8_t* cave = static_cast<uint8_t*>(AllocNear(patchAddr, 0x1000));
    if (!cave) {
        LogMsg("ERROR: Failed to allocate executable code cave near CheckPickup.");
        return false;
    }

    size_t caveBytes = 0;
    if (!BuildAutoCollectCave(cave, 0x1000, resumeAddr, maxHealOnField, &caveBytes)) {
        LogMsg("ERROR: Failed to build AutoCollect code cave.");
        VirtualFree(cave, 0, MEM_RELEASE);
        return false;
    }

    if (!WriteJumpDetour(patchSite, 6, cave, caveBytes)) {
        VirtualFree(cave, 0, MEM_RELEASE);
        return false;
    }

    LogMsg("AutoCollect hook installed successfully! Code cave at 0x%p (%zu bytes, MaxHealOnField=%u).",
           cave, caveBytes, maxHealOnField);
    return true;
}

static bool InstallHealCapHook(const HealCapConfig& cfg) {
    if (!cfg.enabled || cfg.overflowMode == OverflowMode::Disabled) {
        LogMsg("HealCap is disabled in INI; nothing patched.");
        return true;
    }

    HMODULE edfMod = GetModuleHandleW(L"EDF.dll");
    if (!edfMod) {
        LogMsg("ERROR: EDF.dll module not found.");
        return false;
    }

    uint8_t* textBase = nullptr;
    size_t textSize = 0;
    if (!GetTextSection(edfMod, &textBase, &textSize)) {
        LogMsg("ERROR: Failed to locate .text section of EDF.dll.");
        return false;
    }

    if (cfg.overflowMode == OverflowMode::BlockSpawn) {
        return InstallBlockSpawnHook(edfMod, textBase, textSize, cfg.maxHealOnField);
    }
    if (cfg.overflowMode == OverflowMode::AutoCollect) {
        return InstallAutoCollectHook(edfMod, textBase, textSize, cfg.maxHealOnField);
    }
    return true;
}

// ============================================================================
// DLL Entry & EDFModLoader Export
// ============================================================================
extern "C" __declspec(dllexport) bool __fastcall EML6_Load(PluginInfo* pluginInfo) {
    std::wstring gameDir = GetDirectoryOfModule(nullptr);
    std::wstring logPath = gameDir + L"\\EDF6HealCap.log";
    LogOpen(logPath.c_str());
    LogMsg("EDF6HealCap v1.0.0 initializing...");

    if (pluginInfo) {
        pluginInfo->infoVersion = PluginInfo::MaxInfoVer;
        pluginInfo->name = "EDF6HealCap";
        pluginInfo->version = MakePluginVersion(1, 0, 0, 0);
    }

    HealCapConfig cfg = LoadConfig();
    bool ok = InstallHealCapHook(cfg);
    LogMsg("Initialization %s.", ok ? "succeeded" : "failed");
    LogClose();
    return ok;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID /*lpReserved*/) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_selfModule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}
