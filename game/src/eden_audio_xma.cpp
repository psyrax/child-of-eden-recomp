// eden - XMA audio: voices without a context that crashed the game (2026-11-20).
// Previously in eden_hooks.cpp; see eden_common.h.

#include "eden_common.h"

using namespace eden;

namespace {
std::atomic<u32> g_xma_phantom{0};
// A context pointer the game should never hold: not 0 (no context), not the phantom, and not a real context. Real ones
// come from XMACreateContext: 64-byte slots in an array aligned to 256 bytes in the physical heap. Issue #1 (crash
// eden_009): a stream's pointer was 0x00000001, so sub_82E84820 read guest address 5 and the process died.
inline bool XmaCtxBad(u32 p) {
  return p != 0 && p != g_xma_phantom.load() && ((p & 63u) != 0 || p < 0x10000u);
}
template <class C>
u32 XmaPhantom(C& ctx, u8* base) {  // call with the critical section 0x83345AC0 held
  u32 f = g_xma_phantom.load();
  if (f) return f;
  const u64 r3 = ctx.r3.u64, lr = ctx.lr;
  ctx.r3.u64 = 64;
  __imp__sub_82FB7CF8(ctx, base);  // the game's operator new
  f = ctx.r3.u32;
  ctx.r3.u64 = r3;
  ctx.lr = lr;
  if (f) {
    std::memset(REX_RAW_ADDR(f), 0, 64);
    g_xma_phantom.store(f);
    std::fprintf(stderr, "[eden] XMA: phantom context at %08X\n", f);
  }
  return f;
}
// to_phantom: the null pointers become the phantom; otherwise the phantom ones go back to 0. Returns how many it changed.
template <class C>
u32 XmaSwap(C& ctx, u8* base, u32 obj, bool to_phantom) {
  auto L = [&](u32 d) { u32 v; std::memcpy(&v, REX_RAW_ADDR(d), 4); return __builtin_bswap32(v); };
  const u32 f = XmaPhantom(ctx, base);
  if (!obj || !f) return 0;
  const u32 n = L(obj), arr = L(obj + 8);
  u32 c = 0;
  for (u32 i = 0; arr && i < n && i < 64; ++i) {
    const u32 d = arr + 96 * i + 64, v = L(d);
    if (!to_phantom && XmaCtxBad(v)) {
      static std::atomic<u32> warnings{0};
      if (warnings.fetch_add(1) < 20)
        std::fprintf(stderr, "[eden] XMA: stream %u of player %08X had an invalid context pointer %08X; cleared\n", i, obj, v);
      const u32 z = 0;
      std::memcpy(REX_RAW_ADDR(d), &z, 4);
      ++c;
      continue;
    }
    if (v != (to_phantom ? 0u : f)) continue;
    const u32 w = to_phantom ? __builtin_bswap32(f) : 0u;
    std::memcpy(REX_RAW_ADDR(d), &w, 4);
    ++c;
  }
  return c;
}
template <class C, class F>
void XmaWithLock(C& ctx, u8* base, F&& original) {
  const u32 obj = ctx.r3.u32;
  const u64 r3 = ctx.r3.u64;
  ctx.r3.u64 = 0x83345AC0;
  __imp__RtlEnterCriticalSection(ctx, base);
  XmaSwap(ctx, base, obj, false);  // phantom -> 0: the original sees the truth
  ctx.r3.u64 = r3;
  original();
  const u64 r3b = ctx.r3.u64;
  const u32 c = XmaSwap(ctx, base, obj, true);  // 0 -> phantom
  static std::atomic<u32> warnings{0};
  if (c && warnings.fetch_add(1) < 20)
    std::fprintf(stderr, "[eden] XMA: player %08X is left with %u voice(s) without a context; they point to the phantom\n", obj, c);
  ctx.r3.u64 = 0x83345AC0;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = r3b;
}
}  // namespace

// --- Crash of 2026-11-20 on the handheld: XMA voice with a null context ----------------------------------------------
// sub_82E84FE8(player) copies the pending state of each stream (96-byte entry; "dirty" flags at
// +48/+52/+56) to its XMA context (pointer at +64). If the context does not exist (XMACreateContext failed or it was
// already released) the game writes to address 0 and the process dies. Here, with the same critical section the function
// uses (0x83345AC0), the pending writes of the streams without a context are discarded and a note is left in the log.
// It does not depend on environment variables: it is a fix, not a test.
REX_HOOK_RAW(sub_82E84FE8) {  // fn::Xma_WritePending
  const u32 obj = ctx.r3.u32;
  auto L = [&](u32 d) { u32 v; std::memcpy(&v, REX_RAW_ADDR(d), 4); return __builtin_bswap32(v); };
  if (obj) {
    const u64 r3 = ctx.r3.u64;
    ctx.r3.u64 = 0x83345AC0;
    __imp__RtlEnterCriticalSection(ctx, base);  // RtlEnterCriticalSection (recursive)
    const u32 n = L(obj), arr = L(obj + 8);
    for (u32 i = 0; arr && i < n && i < 64; ++i) {
      const u32 e = arr + 96 * i;
      if (XmaCtxBad(L(e + 64))) {  // issue #1: garbage pointer; the original would write through it
        static std::atomic<u32> bad{0};
        if (bad.fetch_add(1) < 20)
          std::fprintf(stderr, "[eden] XMA: stream %u of player %08X has an invalid context pointer %08X; it now points "
                               "to the phantom\n", i, obj, L(e + 64));
        const u32 f = __builtin_bswap32(XmaPhantom(ctx, base));
        std::memcpy(REX_RAW_ADDR(e + 64), &f, 4);
        std::memset(REX_RAW_ADDR(e + 48), 0, 12);
        continue;
      }
      if (L(e + 64) != 0) continue;
      if (L(e + 48) | L(e + 52) | L(e + 56)) {
        static std::atomic<u32> warnings{0};
        if (warnings.fetch_add(1) < 40)
          std::fprintf(stderr, "[eden] XMA: stream %u of player %08X has no context (flags %08X, state %08X); "
                               "skipping the write that used to crash the game\n", i, obj, L(e), L(obj + 4));
        std::memset(REX_RAW_ADDR(e + 48), 0, 12);
      }
    }
    ctx.r3.u64 = r3;
    __imp__sub_82E84FE8(ctx, base);
    const u64 r3b = ctx.r3.u64;
    ctx.r3.u64 = 0x83345AC0;
    __imp__RtlLeaveCriticalSection(ctx, base);  // RtlLeaveCriticalSection
    ctx.r3.u64 = r3b;
    return;
  }
  __imp__sub_82E84FE8(ctx, base);
}

// The other half: sub_82E84760 releases a player's contexts (XMAReleaseContext and pointer to 0) WITHOUT taking the
// critical section that sub_82E84FE8 does take. On the console the two threads almost never run at once; here they do.
// With the same lock, releasing and writing can no longer cross. (Measured: exhausting the contexts does not crash the game,
// run 302 with EDEN_XMA_MAX=12; that is why the cause of the crash is this crossing and not the exhaustion.)
// Third crash of the family (run 425, 2026-11-20): sub_82E84E78 also reads the null context, and before it were
// sub_82E84FE8 (writes) and sub_82E84820 (reads). Instead of patching each function, a voice without a context points to a
// "phantom context": 64 zeroed bytes of game memory that nobody decodes. Reading it gives zeros and writing it does nothing.
// The pointer is only 0 inside sub_82E84760 and sub_82E84650, which are the ones that distinguish "no context".

REX_HOOK_RAW(sub_82E84760) {  // fn::Xma_ReleaseContexts: releases the player's contexts
  XmaWithLock(ctx, base, [&] { __imp__sub_82E84760(ctx, base); });
}
REX_HOOK_RAW(sub_82E84650) {  // fn::Xma_CreateContexts: creates the missing contexts (XMACreateContext); on failure leaves 0
  // Issue #1 (crash eden_005): 224 contexts were created within one millisecond until the runtime's limit, then the
  // game called guest address 0. Not explained yet; this leaves the player's stream count in the log when it is
  // above 64, the limit of the loops in this file.
  if (const u32 obj = ctx.r3.u32) {
    u32 n;
    std::memcpy(&n, REX_RAW_ADDR(obj), 4);
    n = __builtin_bswap32(n);
    static std::atomic<u32> warnings{0};
    if (n > 64 && warnings.fetch_add(1) < 20)
      std::fprintf(stderr, "[eden] XMA: player %08X asks for contexts for %u streams\n", obj, n);
  }
  XmaWithLock(ctx, base, [&] { __imp__sub_82E84650(ctx, base); });
}

// --- Crash of 2026-11-20 on the build machine (run 423): the same XMA voice without a context, through another door ----
// sub_82E84820(r3 = player, r4 = stream index) is a leaf function that reads the registers of the stream's XMA
// context (pointer at entry+64, unless bit 0x20000 of player+4 says the entry itself acts as the context)
// to return how much is pending. With the pointer at 0 it reads address 4 and the process dies
// ("unhandled title read of 0x00000004", stack sub_82E84820 <- sub_82E87F28 <- sub_82E88A28 <- … <- sub_82E7D008).
// The guard in sub_82E84FE8 did not cover this read. Here 0 is returned (nothing pending) and a note is left in the log.
REX_HOOK_RAW(sub_82E84820) {  // fn::Xma_ReadPending
  const u32 obj = ctx.r3.u32;
  auto L = [&](u32 d) { u32 v; std::memcpy(&v, REX_RAW_ADDR(d), 4); return __builtin_bswap32(v); };
  if (obj && !(L(obj + 4) & 0x20000)) {
    const u32 arr = L(obj + 8);
    const u32 cp = arr ? L(arr + 96 * ctx.r4.u32 + 64) : 0;
    if (!arr || cp == 0 || XmaCtxBad(cp)) {
      static std::atomic<u32> warnings{0};
      if (warnings.fetch_add(1) < 40)
        std::fprintf(stderr, "[eden] XMA: read of stream %u of player %08X without a valid context (%08X); returning 0 "
                             "instead of crashing the game\n", ctx.r4.u32, obj, cp);
      ctx.r3.u64 = 0;
      return;
    }
  }
  __imp__sub_82E84820(ctx, base);
}
