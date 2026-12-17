#pragma once
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <initializer_list>
#include <string>

enum class OverflowMode : uint32_t {
    Disabled    = 0,
    BlockSpawn  = 1,
    AutoCollect = 2,
};

struct HealCapConfig {
    bool enabled = true;
    uint32_t maxHealOnField = 120;
    OverflowMode overflowMode = OverflowMode::BlockSpawn;
};

static inline OverflowMode ParseOverflowMode(const std::wstring& raw) {
    std::wstring s;
    for (wchar_t ch : raw) {
        if (!iswspace(ch)) s.push_back(static_cast<wchar_t>(towlower(ch)));
    }
    if (s == L"0" || s == L"disabled" || s == L"none" || s == L"off") {
        return OverflowMode::Disabled;
    }
    if (s == L"1" || s == L"blockspawn" || s == L"block" || s == L"nospawn") {
        return OverflowMode::BlockSpawn;
    }
    if (s == L"2" || s == L"autocollect" || s == L"collect" || s == L"pickup") {
        return OverflowMode::AutoCollect;
    }
    return OverflowMode::BlockSpawn;
}

static inline const char* OverflowModeName(OverflowMode mode) {
    switch (mode) {
        case OverflowMode::Disabled:    return "Disabled";
        case OverflowMode::BlockSpawn:  return "BlockSpawn";
        case OverflowMode::AutoCollect: return "AutoCollect";
    }
    return "Unknown";
}

// ============================================================================
// Tiny x64 Emitter Helper
// ============================================================================
struct Emitter {
    uint8_t* base = nullptr;
    uint8_t* p = nullptr;
    size_t cap = 0;
    bool ok = true;

    Emitter(uint8_t* buf, size_t capacity) : base(buf), p(buf), cap(capacity) {}

    size_t pos() const { return static_cast<size_t>(p - base); }
    size_t remaining() const { return cap - pos(); }

    void bytes(std::initializer_list<uint8_t> bs) {
        if (!ok || remaining() < bs.size()) { ok = false; return; }
        for (uint8_t b : bs) *p++ = b;
    }

    void u32(uint32_t v) {
        if (!ok || remaining() < 4) { ok = false; return; }
        memcpy(p, &v, 4);
        p += 4;
    }

    void rel32To(uintptr_t dst) {
        if (!ok || remaining() < 4) { ok = false; return; }
        int64_t rel = static_cast<int64_t>(dst) - static_cast<int64_t>(reinterpret_cast<uintptr_t>(p) + 4);
        if (rel < INT32_MIN || rel > INT32_MAX) { ok = false; return; }
        int32_t r32 = static_cast<int32_t>(rel);
        memcpy(p, &r32, 4);
        p += 4;
    }

    size_t emitRel8Placeholder() {
        if (!ok || remaining() < 1) { ok = false; return 0; }
        size_t off = pos();
        *p++ = 0;
        return off;
    }

    void patchRel8(size_t dispOff, size_t targetOff) {
        if (!ok) return;
        int64_t rel = static_cast<int64_t>(targetOff) - static_cast<int64_t>(dispOff + 1);
        if (rel < -128 || rel > 127) { ok = false; return; }
        base[dispOff] = static_cast<uint8_t>(static_cast<int8_t>(rel));
    }
};

// ============================================================================
// Mode 1 Code Cave: BlockSpawn
//   Hook site in ItemManager::SpawnItems (EDF.dll+0x2CAB04):
//     B9 E0 00 00 00   mov ecx, 0xE0          (5 bytes, overwritten with E9 rel32)
//     E8 ?? ?? ?? ??   call operator new      (allowAddr = patchAddr + 5)
//   Skip target (EDF.dll+0x2CAD48):
//     Reloads loop-invariant registers and continues the spawn loop.
//   Live state at patch site:
//     edi = chosen itemType (0=Weapon, 1=Armor, 2=HealSmall, 3=HealBig) [PRESERVED]
//     rsi = ItemManager* ([rsi+0xDE0] = std::list<shared_ptr<Item>>::_Myhead) [PRESERVED]
//     rax, rcx, rdx, r8 = caller-saved & dead at both allowAddr and skipAddr
// ============================================================================
static inline bool BuildBlockSpawnCave(
    uint8_t* cave,
    size_t caveCapacity,
    uintptr_t allowAddr,
    uintptr_t skipAddr,
    uint32_t maxHealOnField,
    size_t* outWritten)
{
    Emitter e(cave, caveCapacity);

    // if (edi != 2 && edi != 3) goto allow_spawn
    e.bytes({ 0x83, 0xFF, 0x02 }); // cmp edi, 2
    e.bytes({ 0x74 });
    size_t jeIsHeal = e.emitRel8Placeholder();
    e.bytes({ 0x83, 0xFF, 0x03 }); // cmp edi, 3
    e.bytes({ 0x75 });
    size_t jneAllow1 = e.emitRel8Placeholder();

    size_t lblIsHeal = e.pos();
    e.patchRel8(jeIsHeal, lblIsHeal);

    // xor ecx, ecx ; cmp ecx, maxHealOnField ; jae skipAddr
    e.bytes({ 0x31, 0xC9 });
    e.bytes({ 0x81, 0xF9 }); e.u32(maxHealOnField);
    e.bytes({ 0x0F, 0x83 }); e.rel32To(skipAddr);

    // rdx = head = [rsi + 0xDE0]; if (!rdx) goto allow_spawn
    e.bytes({ 0x48, 0x8B, 0x96, 0xE0, 0x0D, 0x00, 0x00 });
    e.bytes({ 0x48, 0x85, 0xD2 });
    e.bytes({ 0x74 });
    size_t jzAllowNullHead = e.emitRel8Placeholder();

    // rax = node = head->next ([rdx])
    e.bytes({ 0x48, 0x8B, 0x02 });

    size_t lblLoop = e.pos();
    // if (node == head) goto allow_spawn
    e.bytes({ 0x48, 0x39, 0xD0 });
    e.bytes({ 0x74 });
    size_t jeAllowDone = e.emitRel8Placeholder();

    // r8 = node->item ([rax + 0x18]); if (!r8) goto next_node
    e.bytes({ 0x4C, 0x8B, 0x40, 0x18 });
    e.bytes({ 0x4D, 0x85, 0xC0 });
    e.bytes({ 0x74 });
    size_t jzNextNullItem = e.emitRel8Placeholder();

    // if (item->collected != 0) goto next_node
    e.bytes({ 0x41, 0x80, 0xB8, 0xC4, 0x00, 0x00, 0x00, 0x00 });
    e.bytes({ 0x75 });
    size_t jneNextCollected = e.emitRel8Placeholder();

    // if (item->type == 2 || item->type == 3) ++ecx
    e.bytes({ 0x41, 0x83, 0xB8, 0xC0, 0x00, 0x00, 0x00, 0x02 });
    e.bytes({ 0x74 });
    size_t jeInc = e.emitRel8Placeholder();
    e.bytes({ 0x41, 0x83, 0xB8, 0xC0, 0x00, 0x00, 0x00, 0x03 });
    e.bytes({ 0x75 });
    size_t jneNextOtherType = e.emitRel8Placeholder();

    size_t lblInc = e.pos();
    e.patchRel8(jeInc, lblInc);

    // inc ecx ; cmp ecx, maxHealOnField ; jae skipAddr
    e.bytes({ 0xFF, 0xC1 });
    e.bytes({ 0x81, 0xF9 }); e.u32(maxHealOnField);
    e.bytes({ 0x0F, 0x83 }); e.rel32To(skipAddr);

    size_t lblNext = e.pos();
    e.patchRel8(jzNextNullItem, lblNext);
    e.patchRel8(jneNextCollected, lblNext);
    e.patchRel8(jneNextOtherType, lblNext);

    // node = node->next ([rax]) ; jmp loop
    e.bytes({ 0x48, 0x8B, 0x00 });
    e.bytes({ 0xEB });
    size_t jmpLoop = e.emitRel8Placeholder();
    e.patchRel8(jmpLoop, lblLoop);

    size_t lblAllow = e.pos();
    e.patchRel8(jneAllow1, lblAllow);
    e.patchRel8(jzAllowNullHead, lblAllow);
    e.patchRel8(jeAllowDone, lblAllow);

    // Original instruction: mov ecx, 0xE0 ; jmp allowAddr
    e.bytes({ 0xB9, 0xE0, 0x00, 0x00, 0x00 });
    e.bytes({ 0xE9 }); e.rel32To(allowAddr);

    if (!e.ok) return false;
    if (outWritten) *outWritten = e.pos();
    return true;
}

// ============================================================================
// Mode 2 Code Cave: AutoCollect
//   Hook site in ItemManager::CheckPickup (EDF.dll+0x2C8B81):
//     0F 59 DB   mulps  xmm3, xmm3   (3 bytes)
//     0F 28 CB   movaps xmm1, xmm3   (3 bytes)
//   Overwrites 6 bytes (EDF.dll+0x2C8B81..0x2C8B86) with E9 rel32 + 90.
//   Completely BEFORE EDF6AutoLoot's pattern (EDF.dll+0x2C8B8F..0x2C8BAC).
//   Live state at patch site:
//     rdi = Item* (already verified [rdi+0xC4] == 0) [PRESERVED]
//     rbp = ItemManager* ([rbp+0xDE0] = list head)   [PRESERVED]
//     xmm0 = pickupRadius^2, xmm3 = delta vec
//     rax, rcx, rdx, r8 = caller-saved & dead
// ============================================================================
static inline bool BuildAutoCollectCave(
    uint8_t* cave,
    size_t caveCapacity,
    uintptr_t resumeAddr,
    uint32_t maxHealOnField,
    size_t* outWritten)
{
    Emitter e(cave, caveCapacity);

    // if ([rdi+0xC0] != 2 && [rdi+0xC0] != 3) goto normal_path
    e.bytes({ 0x83, 0xBF, 0xC0, 0x00, 0x00, 0x00, 0x02 });
    e.bytes({ 0x74 });
    size_t jeIsHeal = e.emitRel8Placeholder();
    e.bytes({ 0x83, 0xBF, 0xC0, 0x00, 0x00, 0x00, 0x03 });
    e.bytes({ 0x75 });
    size_t jneNormal1 = e.emitRel8Placeholder();

    size_t lblIsHeal = e.pos();
    e.patchRel8(jeIsHeal, lblIsHeal);

    // rdx = head = [rbp + 0xDE0]; if (!rdx) goto normal_path
    e.bytes({ 0x48, 0x8B, 0x95, 0xE0, 0x0D, 0x00, 0x00 });
    e.bytes({ 0x48, 0x85, 0xD2 });
    e.bytes({ 0x74 });
    size_t jzNormalNullHead = e.emitRel8Placeholder();

    // rax = node = head->next ; ecx = 0
    e.bytes({ 0x48, 0x8B, 0x02 });
    e.bytes({ 0x31, 0xC9 });

    size_t lblLoop = e.pos();
    // if (node == head) goto normal_path
    e.bytes({ 0x48, 0x39, 0xD0 });
    e.bytes({ 0x74 });
    size_t jeNormalDone = e.emitRel8Placeholder();

    // r8 = node->item ([rax + 0x18]); if (!r8) goto next_node
    e.bytes({ 0x4C, 0x8B, 0x40, 0x18 });
    e.bytes({ 0x4D, 0x85, 0xC0 });
    e.bytes({ 0x74 });
    size_t jzNextNullItem = e.emitRel8Placeholder();

    // if (item->collected != 0) goto next_node
    e.bytes({ 0x41, 0x80, 0xB8, 0xC4, 0x00, 0x00, 0x00, 0x00 });
    e.bytes({ 0x75 });
    size_t jneNextCollected = e.emitRel8Placeholder();

    // if (item->type == 2 || item->type == 3) ++ecx
    e.bytes({ 0x41, 0x83, 0xB8, 0xC0, 0x00, 0x00, 0x00, 0x02 });
    e.bytes({ 0x74 });
    size_t jeInc = e.emitRel8Placeholder();
    e.bytes({ 0x41, 0x83, 0xB8, 0xC0, 0x00, 0x00, 0x00, 0x03 });
    e.bytes({ 0x75 });
    size_t jneNextOtherType = e.emitRel8Placeholder();

    size_t lblInc = e.pos();
    e.patchRel8(jeInc, lblInc);

    // inc ecx ; cmp ecx, maxHealOnField ; ja force_collect
    e.bytes({ 0xFF, 0xC1 });
    e.bytes({ 0x81, 0xF9 }); e.u32(maxHealOnField);
    e.bytes({ 0x77 });
    size_t jaForceCollect = e.emitRel8Placeholder();

    size_t lblNext = e.pos();
    e.patchRel8(jzNextNullItem, lblNext);
    e.patchRel8(jneNextCollected, lblNext);
    e.patchRel8(jneNextOtherType, lblNext);

    // node = node->next ; jmp loop
    e.bytes({ 0x48, 0x8B, 0x00 });
    e.bytes({ 0xEB });
    size_t jmpLoop = e.emitRel8Placeholder();
    e.patchRel8(jmpLoop, lblLoop);

    size_t lblForceCollect = e.pos();
    e.patchRel8(jaForceCollect, lblForceCollect);

    // xmm0 = 1.0f, xmm1 = 0.0f, xmm3 = 0.0f -> guarantees radius^2 (1.0) > dist^2 (0.0)
    e.bytes({ 0xB8, 0x00, 0x00, 0x80, 0x3F }); // mov eax, 0x3F800000 (1.0f)
    e.bytes({ 0x66, 0x0F, 0x6E, 0xC0 });       // movd xmm0, eax
    e.bytes({ 0x0F, 0x57, 0xC9 });             // xorps xmm1, xmm1
    e.bytes({ 0x0F, 0x57, 0xDB });             // xorps xmm3, xmm3
    e.bytes({ 0xE9 }); e.rel32To(resumeAddr);

    size_t lblNormal = e.pos();
    e.patchRel8(jneNormal1, lblNormal);
    e.patchRel8(jzNormalNullHead, lblNormal);
    e.patchRel8(jeNormalDone, lblNormal);

    // Original instructions: mulps xmm3, xmm3 ; movaps xmm1, xmm3 ; jmp resumeAddr
    e.bytes({ 0x0F, 0x59, 0xDB });
    e.bytes({ 0x0F, 0x28, 0xCB });
    e.bytes({ 0xE9 }); e.rel32To(resumeAddr);

    if (!e.ok) return false;
    if (outWritten) *outWritten = e.pos();
    return true;
}
