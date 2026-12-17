#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "../src/HealCapCore.h"

// ============================================================================
// Mock EDF6 Item / List / ItemManager Structures (exact verified offsets)
// ============================================================================
struct FakeItem {
    uint8_t pad0[0xC0] = {};
    uint32_t itemType = 0;   // +0xC0: 0=Weapon, 1=Armor, 2=HealSmall, 3=HealBig
    uint8_t collected = 0;   // +0xC4: 0=active, 1=collected
    uint8_t pad1[0x1B] = {};
};
static_assert(offsetof(FakeItem, itemType) == 0xC0, "itemType offset mismatch");
static_assert(offsetof(FakeItem, collected) == 0xC4, "collected offset mismatch");

struct FakeNode {
    FakeNode* next = nullptr; // +0x00
    FakeNode* prev = nullptr; // +0x08
    void* ctrl = nullptr;     // +0x10
    FakeItem* item = nullptr; // +0x18
};
static_assert(offsetof(FakeNode, item) == 0x18, "node item offset mismatch");

struct FakeItemManager {
    uint8_t pad0[0xDE0] = {};
    FakeNode* head = nullptr; // +0xDE0
    uint64_t size = 0;        // +0xDE8
};
static_assert(offsetof(FakeItemManager, head) == 0xDE0, "head offset mismatch");

class MockWorld {
public:
    FakeItemManager mgr{};
    FakeNode sentinel{};
    std::vector<std::unique_ptr<FakeNode>> nodes;
    std::vector<std::unique_ptr<FakeItem>> items;

    MockWorld() {
        sentinel.next = &sentinel;
        sentinel.prev = &sentinel;
        mgr.head = &sentinel;
        mgr.size = 0;
    }

    FakeItem* AddItem(uint32_t type, uint8_t collected = 0) {
        auto item = std::make_unique<FakeItem>();
        item->itemType = type;
        item->collected = collected;
        FakeItem* itemPtr = item.get();
        items.push_back(std::move(item));

        auto node = std::make_unique<FakeNode>();
        node->item = itemPtr;
        FakeNode* n = node.get();
        nodes.push_back(std::move(node));

        // push_back (same order as EDF6 SpawnItems: oldest first, newest last)
        FakeNode* tail = sentinel.prev;
        n->next = &sentinel;
        n->prev = tail;
        tail->next = n;
        sentinel.prev = n;
        mgr.size++;
        return itemPtr;
    }
};

// ============================================================================
// Test 1: Mode 1 (BlockSpawn) real x64 CPU execution
// Wrapper ABI: int __fastcall RunBlockSpawn(void* itemMgr (rcx), uint32_t itemType (edx))
// Returns:
//   1 if allowed (and verifies ecx == 0xE0, edi preserved, rsi preserved)
//   0 if skipped (and verifies edi preserved, rsi preserved)
//  -1 if register preservation or ecx == 0xE0 check failed
// ============================================================================
static bool TestBlockSpawnForCap(uint32_t maxHeal, const char* label, MockWorld& world, uint32_t spawnType, int expected) {
    uint8_t* page = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) return false;

    uint8_t* wrapper     = page + 0x000;
    uint8_t* allowTarget = page + 0x100;
    uint8_t* skipTarget  = page + 0x140;
    uint8_t* cave        = page + 0x200;

    // allowTarget:
    //   verify ecx == 0xE0, rsi == [rsp+0x10] (saved expected mgr), edi == [rsp+0x18] (saved expected type)
    //   return 1 if ok else -1
    {
        Emitter e(allowTarget, 0x40);
        // cmp ecx, 0xE0 ; jne bad
        e.bytes({ 0x81, 0xF9, 0xE0, 0x00, 0x00, 0x00, 0x75, 0x18 });
        // cmp rsi, [rsp+0x10] ; jne bad
        e.bytes({ 0x48, 0x3B, 0x74, 0x24, 0x10, 0x75, 0x11 });
        // cmp edi, [rsp+0x18] ; jne bad
        e.bytes({ 0x3B, 0x7C, 0x24, 0x18, 0x75, 0x0B });
        // mov eax, 1 ; add rsp, 0x20 ; pop rdi ; pop rsi ; ret
        e.bytes({ 0xB8, 0x01, 0x00, 0x00, 0x00, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0x5E, 0xC3 });
        // bad: mov eax, -1 ; add rsp, 0x20 ; pop rdi ; pop rsi ; ret
        e.bytes({ 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0x5E, 0xC3 });
    }

    // skipTarget:
    //   verify rsi == [rsp+0x10] (saved expected mgr)
    //   return 0 if ok else -1
    {
        Emitter e(skipTarget, 0x40);
        // cmp rsi, [rsp+0x10] ; jne bad
        e.bytes({ 0x48, 0x3B, 0x74, 0x24, 0x10, 0x75, 0x09 });
        // xor eax, eax ; add rsp, 0x20 ; pop rdi ; pop rsi ; ret
        e.bytes({ 0x31, 0xC0, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0x5E, 0xC3 });
        // bad: mov eax, -1 ; add rsp, 0x20 ; pop rdi ; pop rsi ; ret
        e.bytes({ 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0x48, 0x83, 0xC4, 0x20, 0x5F, 0x5E, 0xC3 });
    }

    // wrapper(rcx=mgr, edx=itemType):
    //   push rsi ; push rdi ; sub rsp, 0x20
    //   mov [rsp+0x10], rcx ; mov [rsp+0x18], edx
    //   mov rsi, rcx ; mov edi, edx ; jmp cave
    {
        Emitter e(wrapper, 0x100);
        e.bytes({ 0x56, 0x57, 0x48, 0x83, 0xEC, 0x20 });
        e.bytes({ 0x48, 0x89, 0x4C, 0x24, 0x10 });
        e.bytes({ 0x89, 0x54, 0x24, 0x18 });
        e.bytes({ 0x48, 0x89, 0xCE }); // mov rsi, rcx
        e.bytes({ 0x89, 0xD7 });       // mov edi, edx
        e.bytes({ 0xE9 }); e.rel32To(reinterpret_cast<uintptr_t>(cave));
    }

    size_t caveBytes = 0;
    if (!BuildBlockSpawnCave(cave, 0x200,
                             reinterpret_cast<uintptr_t>(allowTarget),
                             reinterpret_cast<uintptr_t>(skipTarget),
                             maxHeal, &caveBytes)) {
        printf("[FAIL] %s: BuildBlockSpawnCave failed\n", label);
        VirtualFree(page, 0, MEM_RELEASE);
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);

    using Fn = int(__fastcall*)(void*, uint32_t);
    int got = reinterpret_cast<Fn>(wrapper)(&world.mgr, spawnType);
    bool pass = (got == expected);
    printf("[%s] BlockSpawn  %-36s -> got=%d expected=%d (cave=%zuB)\n",
           pass ? "PASS" : "FAIL", label, got, expected, caveBytes);

    VirtualFree(page, 0, MEM_RELEASE);
    return pass;
}

// ============================================================================
// Test 2: Mode 2 (AutoCollect) real x64 CPU execution
// Simulates EDF.dll+0x2C8B81 -> AutoCollectCave -> EDF.dll+0x2C8B87..0x2C8B9F:
//   shufps xmm1, xmm3, 0x55
//   addss  xmm1, xmm3
//   shufps xmm3, xmm3, 0xAA
//   addss  xmm1, xmm3
//   comiss xmm0, xmm1
//   jbe    skip
//   -> collect (returns 1) / skip (returns 0)
// Wrapper ABI: int __fastcall RunAutoCollect(void* mgr (rcx), void* item (rdx), float* radiusAndDelta (r8))
//   radiusAndDelta[0] = radiusSq, [1..3] = (dx, dy, dz)
// ============================================================================
static bool TestAutoCollectForCap(
    uint32_t maxHeal,
    const char* label,
    MockWorld& world,
    FakeItem* targetItem,
    float radiusSq,
    float dx, float dy, float dz,
    int expected)
{
    uint8_t* page = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!page) return false;

    uint8_t* wrapper    = page + 0x000;
    uint8_t* resumeSite = page + 0x100;
    uint8_t* cave       = page + 0x200;

    // resumeSite: exact downstream instructions from EDF.dll+0x2C8B87..0x2C8B9F!
    {
        Emitter e(resumeSite, 0x100);
        e.bytes({ 0x0F, 0xC6, 0xCB, 0x55 }); // shufps xmm1, xmm3, 0x55
        e.bytes({ 0xF3, 0x0F, 0x58, 0xCB }); // addss  xmm1, xmm3
        e.bytes({ 0x0F, 0xC6, 0xDB, 0xAA }); // shufps xmm3, xmm3, 0xAA
        e.bytes({ 0xF3, 0x0F, 0x58, 0xCB }); // addss  xmm1, xmm3
        e.bytes({ 0x0F, 0x2F, 0xC1 });       // comiss xmm0, xmm1
        e.bytes({ 0x76 });
        size_t jbeSkip = e.emitRel8Placeholder();
        // collect: mov eax, 1 ; pop rdi ; pop rbp ; ret
        e.bytes({ 0xB8, 0x01, 0x00, 0x00, 0x00, 0x5F, 0x5D, 0xC3 });
        size_t lblSkip = e.pos();
        e.patchRel8(jbeSkip, lblSkip);
        // skip: xor eax, eax ; pop rdi ; pop rbp ; ret
        e.bytes({ 0x31, 0xC0, 0x5F, 0x5D, 0xC3 });
    }

    // wrapper(rcx=mgr, rdx=item, r8=float[4]{radiusSq, dx, dy, dz}):
    //   push rbp ; push rdi
    //   mov rbp, rcx ; mov rdi, rdx
    //   movss xmm0, [r8]
    //   movups xmm3, [r8+4]   ; (dx, dy, dz, 0)
    //   jmp cave
    {
        Emitter e(wrapper, 0x100);
        e.bytes({ 0x55, 0x57 });
        e.bytes({ 0x48, 0x89, 0xCD });       // mov rbp, rcx
        e.bytes({ 0x48, 0x89, 0xD7 });       // mov rdi, rdx
        e.bytes({ 0xF3, 0x41, 0x0F, 0x10, 0x00 });       // movss xmm0, [r8]
        e.bytes({ 0x41, 0x0F, 0x10, 0x58, 0x04 });       // movups xmm3, [r8+4]
        e.bytes({ 0xE9 }); e.rel32To(reinterpret_cast<uintptr_t>(cave));
    }

    size_t caveBytes = 0;
    if (!BuildAutoCollectCave(cave, 0x200,
                              reinterpret_cast<uintptr_t>(resumeSite),
                              maxHeal, &caveBytes)) {
        printf("[FAIL] %s: BuildAutoCollectCave failed\n", label);
        VirtualFree(page, 0, MEM_RELEASE);
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);

    float params[5] = { radiusSq, dx, dy, dz, 0.0f };
    using Fn = int(__fastcall*)(void*, void*, float*);
    int got = reinterpret_cast<Fn>(wrapper)(&world.mgr, targetItem, params);
    bool pass = (got == expected);
    printf("[%s] AutoCollect %-36s -> got=%d expected=%d (cave=%zuB)\n",
           pass ? "PASS" : "FAIL", label, got, expected, caveBytes);

    VirtualFree(page, 0, MEM_RELEASE);
    return pass;
}

static bool TestParseMode() {
    bool ok = true;
    ok &= (ParseOverflowMode(L"0") == OverflowMode::Disabled);
    ok &= (ParseOverflowMode(L"disabled") == OverflowMode::Disabled);
    ok &= (ParseOverflowMode(L"1") == OverflowMode::BlockSpawn);
    ok &= (ParseOverflowMode(L" BlockSpawn ") == OverflowMode::BlockSpawn);
    ok &= (ParseOverflowMode(L"2") == OverflowMode::AutoCollect);
    ok &= (ParseOverflowMode(L"AutoCollect") == OverflowMode::AutoCollect);
    printf("[%s] ParseOverflowMode unit checks\n", ok ? "PASS" : "FAIL");
    return ok;
}

int main() {
    bool allPass = true;
    printf("=== EDF6HealCap x64 Code Cave Execution Tests ===\n");

    allPass &= TestParseMode();

    // --- BlockSpawn tests (cap = 120) ---
    {
        MockWorld w;
        // 100 HealSmall + 19 HealBig = 119 active heal
        // + 50 Weapons + 50 Armors + 30 collected heals (should NOT count!)
        for (int i = 0; i < 100; ++i) w.AddItem(2, 0);
        for (int i = 0; i < 19; ++i)  w.AddItem(3, 0);
        for (int i = 0; i < 50; ++i)  w.AddItem(0, 0);
        for (int i = 0; i < 50; ++i)  w.AddItem(1, 0);
        for (int i = 0; i < 30; ++i)  w.AddItem(2, 1);

        allPass &= TestBlockSpawnForCap(120, "119 active heals -> HealSmall", w, 2, 1);
        allPass &= TestBlockSpawnForCap(120, "119 active heals -> HealBig",   w, 3, 1);
        allPass &= TestBlockSpawnForCap(120, "119 active heals -> Weapon",    w, 0, 1);

        // Add 1 more active HealBig -> now exactly 120 active heals!
        w.AddItem(3, 0);
        allPass &= TestBlockSpawnForCap(120, "120 active heals -> HealSmall", w, 2, 0);
        allPass &= TestBlockSpawnForCap(120, "120 active heals -> HealBig",   w, 3, 0);
        allPass &= TestBlockSpawnForCap(120, "120 active heals -> Weapon",    w, 0, 1);
        allPass &= TestBlockSpawnForCap(120, "120 active heals -> Armor",     w, 1, 1);

        // Cap = 0 -> blocks all heals, allows weapons/armor
        MockWorld emptyWorld;
        allPass &= TestBlockSpawnForCap(0, "cap=0 empty -> HealSmall", emptyWorld, 2, 0);
        allPass &= TestBlockSpawnForCap(0, "cap=0 empty -> Weapon",    emptyWorld, 0, 1);

        // Null head safety
        MockWorld nullHeadWorld;
        nullHeadWorld.mgr.head = nullptr;
        allPass &= TestBlockSpawnForCap(120, "null head -> HealSmall safe allow", nullHeadWorld, 2, 1);
    }

    // --- AutoCollect tests (cap = 120) ---
    {
        MockWorld w;
        FakeItem* oldestHeal = w.AddItem(2, 0);
        for (int i = 0; i < 99; ++i) w.AddItem(2, 0);
        for (int i = 0; i < 20; ++i) w.AddItem(3, 0); // total = 120 active heals
        FakeItem* weapon = w.AddItem(0, 0);
        w.AddItem(2, 1); // collected heal (must not count!)

        // At exactly 120 active heals: normal distance rules apply
        allPass &= TestAutoCollectForCap(120, "120 heals, far HealSmall -> skip",    w, oldestHeal, 9.0f, 100.0f, 0.0f, 0.0f, 0);
        allPass &= TestAutoCollectForCap(120, "120 heals, edge HealSmall -> skip",   w, oldestHeal, 9.0f, 3.0f,   0.0f, 0.0f, 0);
        allPass &= TestAutoCollectForCap(120, "120 heals, near HealSmall -> collect",w, oldestHeal, 9.0f, 2.0f,   0.0f, 0.0f, 1);

        // Add 121st active heal -> now overflow!
        FakeItem* heal121 = w.AddItem(3, 0);
        allPass &= TestAutoCollectForCap(120, "121 heals, far oldest -> force",      w, oldestHeal, 9.0f, 1000.0f, 500.0f, 200.0f, 1);
        allPass &= TestAutoCollectForCap(120, "121 heals, r=0 far HealBig -> force", w, heal121,    0.0f, 1000.0f, 0.0f,   0.0f,   1);
        // Weapon must remain untouched (normal distance check -> far skips here; AutoLoot handles weapons)
        allPass &= TestAutoCollectForCap(120, "121 heals, far Weapon -> normal",     w, weapon,     9.0f, 1000.0f, 0.0f,   0.0f,   0);

        // Simulate oldestHeal getting marked collected=1 during the same frame!
        // Remaining active count drops back to 120 -> next heal stays on field!
        oldestHeal->collected = 1;
        allPass &= TestAutoCollectForCap(120, "after 1 collected (120 left) -> skip",w, heal121,    9.0f, 1000.0f, 0.0f,   0.0f,   0);

        // Cap = 0 -> even 1 active heal gets force-collected
        MockWorld w0;
        FakeItem* singleHeal = w0.AddItem(2, 0);
        allPass &= TestAutoCollectForCap(0, "cap=0, 1 far heal -> force", w0, singleHeal, 9.0f, 1000.0f, 0.0f, 0.0f, 1);
    }

    if (!allPass) {
        printf("=== SOME TESTS FAILED ===\n");
        return 1;
    }
    printf("=== ALL TESTS PASSED ===\n");
    return 0;
}
