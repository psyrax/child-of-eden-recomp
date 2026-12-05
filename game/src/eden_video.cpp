// eden - WMV player: the file read the game took as empty (black video in Journey) and the trace that led to
// the cause. Previously in eden_hooks.cpp; see eden_common.h.

#include "eden_common.h"

#include <chrono>
#include <map>
#include <mutex>

using namespace eden;

// --- Video that stays black and never ends (Journey, area 5; runs 484 to 495). SOLVED in run 502 by the
// hook on sub_8292A118 (further down); what follows is the trace that led to the cause (EDEN_VIDEO_TRACE=1) ---
// The game's WMV player has three threads per video (sub_82EE3A10, sub_82EE3CF0, sub_82EE53B8) that suspend
// themselves (sub_82E7A278) when they have no work; the routine that requests frames (sub_82EE47E0) resumes them
// (sub_82E7A138, lr 82EE49F4 and 82EE49FC) and waits for samples. Measured (runs 492 and 495): in a NEW player of a
// 256x256 video of area 5 (with jny_a5_af_bty.wmv and jny_a5_event.wmv open), the sub_82EE3CF0 thread suspends
// in the same millisecond in which it is resumed (lr 82EE3FBC) with obj+224 = obj+228 = 2 (in the working ones they are 0 and
// it suspends ~10 s later, on finishing), and sub_82EE47E0 never returns: black image with the game alive (pause
// responds). Two fixes tried and discarded: treating the resume as pending (run 490, it never triggered)
// and delaying the just-resumed thread until startup finishes (runs 494 and 495, the black screen remained).
// The trace remains: EDEN_VIDEO_TRACE=1 logs every suspend/resume with the player's state.
namespace {
std::mutex g_vid_mx;
std::map<u32, int> g_vid_inside;  // player -> calls to sub_82EE47E0 in progress
bool VidTrace() {  // EDEN_VIDEO_TRACE=1: logs every suspend/resume of the player and every video start
  static const bool v = [] { const char* e = std::getenv("EDEN_VIDEO_TRACE"); return e && *e == '1'; }();
  return v;
}
long long VidMs() {
  static const auto t0 = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
}
bool VidInside(u32 obj) {
  std::lock_guard lock(g_vid_mx);
  auto it = g_vid_inside.find(obj);
  return it != g_vid_inside.end() && it->second > 0;
}
}  // namespace

// sub_82EE47E0(r3 = player, r4, r5): requests the next frame; on the first call it starts playback.
REX_HOOK_RAW(sub_82EE47E0) {  // fn::Video_RequestFrame
  const u32 obj = ctx.r3.u32;
  const long long t0 = VidMs();
  {
    std::lock_guard lock(g_vid_mx);
    if (g_vid_inside.size() > 512) g_vid_inside.clear();
    ++g_vid_inside[obj];
  }
  __imp__sub_82EE47E0(ctx, base);
  {
    std::lock_guard lock(g_vid_mx);
    auto it = g_vid_inside.find(obj);
    if (it != g_vid_inside.end() && --it->second <= 0) g_vid_inside.erase(it);
  }
  if (VidTrace() && VidMs() - t0 > 100)
    std::fprintf(stderr, "[eden] vtrace %lld ms: 47E0 obj=%08X took %lld ms\n", VidMs(), obj, VidMs() - t0);
}

// sub_82E7A278(r3 = handle): SuspendThread. It only acts when one of the player's three threads is the caller.
REX_HOOK_RAW(sub_82E7A278) {  // fn::SuspendThread
  const u32 lr = static_cast<u32>(ctx.lr), handle = ctx.r3.u32, obj = ctx.r30.u32;
  const bool is_player = lr >= 0x82EE3A10u && lr < 0x82EE5C00u;
  if (VidTrace() && is_player)
    std::fprintf(stderr, "[eden] vtrace %lld ms: SUSPEND handle=%08X lr=%08X obj=%08X\n", VidMs(), handle, lr, obj);
  if (VidTrace() && is_player && AimAddrValid(obj)) {
    std::fprintf(stderr, "[eden] vtrace    state obj=%08X:", obj);
    for (u32 d = 224; d <= 280; d += 4) std::fprintf(stderr, " +%u=%08X", d, AimU32(base, obj + d));
    std::fprintf(stderr, "\n");
  }
  __imp__sub_82E7A278(ctx, base);
}

// sub_82E7A138(r3 = handle): ResumeThread; returns the previous suspend count (or -1).
REX_HOOK_RAW(sub_82E7A138) {  // fn::ResumeThread
  const u32 handle = ctx.r3.u32, lr = static_cast<u32>(ctx.lr), obj = ctx.r25.u32;
  __imp__sub_82E7A138(ctx, base);
  if (VidTrace() && lr >= 0x82EE3000u && lr < 0x82EE6000u)
    std::fprintf(stderr, "[eden] vtrace %lld ms: RESUME handle=%08X lr=%08X obj=%08X prev_count=%d\n", VidMs(), handle, lr,
                 obj, static_cast<int>(ctx.r3.u32));
}

// --- Black video that never ends (Journey, area 5): a file read the game took as empty ---
// sub_8292A118(r3 = handle, r4 = position, r5 = buffer, r6 = length, r7 = &bytes_read, r8 = OVERLAPPED) is the file
// read of the game's video player. It calls ReadFile (sub_82E79550) WITHOUT a bytes-read pointer and only
// fills *bytes_read through GetOverlappedResult when ReadFile answers "pending" (997) or end of file (38). On the
// console an asynchronous read always stays pending; here it finishes instantly, ReadFile answers success and *bytes_read
// stays at 0. The codec's 64 KB reader (sub_82ED8388) takes it as "no data", the audio decoder
// returns 0x80500001 -> 0x8000FFFF, its thread stops the player and sub_82EE47E0 waits for samples forever.
// It only happens when the audio needs data beyond the first 64 KB (which the game has preloaded):
// jny_a5_event.wmv and ubi_logo.wmv, out of 165 videos. Measured in runs 498, 500 and 501.
// Fix: after a successful read, put in *bytes_read what the OVERLAPPED says (InternalHigh), which is the same as
// what GetOverlappedResult would have returned.
REX_HOOK_RAW(sub_8292A118) {  // fn::Video_ReadFile
  const u32 bytes_read = ctx.r7.u32, ov = ctx.r8.u32;
  __imp__sub_8292A118(ctx, base);
  if (ctx.r3.u32 != 0 || !AimAddrValid(bytes_read) || !AimAddrValid(ov)) return;
  const u32 state = AimU32(base, ov), n = AimU32(base, ov + 4);
  if (static_cast<int>(state) < 0 || state == 259) return;  // error or still pending: do not touch
  const u32 before = AimU32(base, bytes_read);
  if (before != n) {
    const u32 be = __builtin_bswap32(n);
    std::memcpy(REX_RAW_ADDR(bytes_read), &be, 4);
    static std::atomic<int> notices{0};
    if (notices.fetch_add(1) < 5)
      std::fprintf(stderr, "[eden] video: read completed instantly, bytes read %u -> %u (OVERLAPPED %08X)\n",
                   before, n, ov);
  }
}

// --- Trace of the WMV player's flags (EDEN_VIDEO_TRACE=1; run 498) ---
// obj+224 and obj+228 are the flags of the two decoder threads (sub_82EE3A10 reads them through vtable+256,
// sub_82EE3CF0 through vtable+260; bit 4 = exit, bit 2 = stop decoding). Only four virtual routines change
// them: sub_82EE3780 (sets in +224), sub_82EE37E8 (sets in +228), sub_82EE38B8 (clears from +224) and
// sub_82EE3920 (clears from +228). Who calls them is logged, with the guest's return chain.
namespace {
void VidFlag(PPCContext& ctx, u8* base, const char* what) {
  if (!VidTrace()) return;
  const u32 obj = ctx.r3.u32, mask = ctx.r4.u32;
  char chain[160];
  int n = 0;
  chain[0] = 0;
  u32 sp = ctx.r1.u32;
  for (int i = 0; i < 8 && AimAddrValid(sp); ++i) {
    const u32 next = AimU32(base, sp);  // caller's frame
    if (!AimAddrValid(next) || next <= sp) break;
    const u32 lr = AimU32(base, next - 8);
    n += std::snprintf(chain + n, sizeof(chain) - n, " %08X", lr);
    if (n >= static_cast<int>(sizeof(chain)) - 10) break;
    sp = next;
  }
  std::fprintf(stderr, "[eden] vtrace %lld ms: FLAG %s obj=%08X mask=%X before +224=%X +228=%X lr=%08X chain:%s\n",
               VidMs(), what, obj, mask, AimAddrValid(obj) ? AimU32(base, obj + 224) : 0,
               AimAddrValid(obj) ? AimU32(base, obj + 228) : 0, static_cast<u32>(ctx.lr), chain);
}
}  // namespace

REX_HOOK_RAW(sub_82EE3780) {  // fn::Video_SetFlag224
  VidFlag(ctx, base, "set224");
  __imp__sub_82EE3780(ctx, base);
}
REX_HOOK_RAW(sub_82EE37E8) {  // fn::Video_SetFlag228
  VidFlag(ctx, base, "set228");
  __imp__sub_82EE37E8(ctx, base);
}
REX_HOOK_RAW(sub_82EE38B8) {  // fn::Video_ClearFlag224
  VidFlag(ctx, base, "clear224");
  __imp__sub_82EE38B8(ctx, base);
}
REX_HOOK_RAW(sub_82EE3920) {  // fn::Video_ClearFlag228
  VidFlag(ctx, base, "clear228");
  __imp__sub_82EE3920(ctx, base);
}

// obj+220: flags watched by the sample wait of sub_82EE47E0 (vtable+252; bit 1 = abandon the wait).
// sub_82EE3718 sets and sub_82EE3850 clears; in addition sub_82EE47E0 overwrites them with its r4 on entry.
REX_HOOK_RAW(sub_82EE3718) {  // fn::Video_SetFlag220
  VidFlag(ctx, base, "set220");
  if (VidTrace() && AimAddrValid(ctx.r3.u32))
    std::fprintf(stderr, "[eden] vtrace    +220=%X\n", AimU32(base, ctx.r3.u32 + 220));
  __imp__sub_82EE3718(ctx, base);
}
REX_HOOK_RAW(sub_82EE3850) {  // fn::Video_ClearFlag220
  VidFlag(ctx, base, "clear220");
  if (VidTrace() && AimAddrValid(ctx.r3.u32))
    std::fprintf(stderr, "[eden] vtrace    +220=%X\n", AimU32(base, ctx.r3.u32 + 220));
  __imp__sub_82EE3850(ctx, base);
}

// The player's codec. Measured in run 498: the black screen of Journey's area 5 starts when sub_82ED7D98
// (vtable+120 of the decoder, obj+44 -> +48) returns an error on the first sample and the sub_82EE3CF0 thread itself
// calls "stop" (sub_82EE2670, chain 82EE3F2C 82EE34A4). These are its internal routines: every
// non-zero return is logged (33 = no more data) to find out which one fails and with what code.
namespace {
std::atomic<int> g_vid_codec_lines{0};
void VidCodec(const char* what, u32 in_r3, u32 in_r4, u32 lr, u32 ret) {
  // Errors only: the positive codes (0x0050xxxx, 33) are normal notices and filled the cap in run 499.
  if (!VidTrace() || (static_cast<int>(ret) >= 0 && (ret < 1 || ret > 64 || ret == 33))) return;
  if (g_vid_codec_lines.fetch_add(1) > 600) return;
  std::fprintf(stderr, "[eden] vtrace %lld ms: CODEC %s r3=%08X r4=%08X lr=%08X returns %d (%08X)\n", VidMs(), what,
               in_r3, in_r4, lr, static_cast<int>(ret), ret);
}
}  // namespace
#define EDEN_VID_CODEC(fn)                                                  \
  REX_HOOK_RAW(fn) {                                                        \
    const u32 a3 = ctx.r3.u32, a4 = ctx.r4.u32, lr = static_cast<u32>(ctx.lr); \
    __imp__##fn(ctx, base);                                                 \
    VidCodec(#fn, a3, a4, lr, ctx.r3.u32);                                  \
  }
EDEN_VID_CODEC(sub_82ED7D98)  // fn::Video_CodecVt120
EDEN_VID_CODEC(sub_82EDF0D0)  // unidentified: internal routine of the WMV codec
EDEN_VID_CODEC(sub_82EDF1E0)  // unidentified: internal routine of the WMV codec
EDEN_VID_CODEC(sub_82EDF598)  // unidentified: internal routine of the WMV codec
EDEN_VID_CODEC(sub_82EDEC08)  // unidentified: internal routine of the WMV codec
EDEN_VID_CODEC(sub_82EDCB48)  // unidentified: internal routine of the WMV codec
EDEN_VID_CODEC(sub_82EDD0C0)  // unidentified: internal routine of the WMV codec
EDEN_VID_CODEC(sub_82EDD2C0)  // unidentified: internal routine of the WMV codec
#undef EDEN_VID_CODEC

// The player's 64 KB cached reader. Measured in run 500: the codec's error 0x80500001 comes from
// sub_82EE88F8 when this routine (via sub_82ED8568) delivers 0 bytes. It returns 0 if more than 64 KB are requested or if
// any of the three calls to the stream at obj+52 fails (vtable+56 open, +52 seek, +60 read).
REX_HOOK_RAW(sub_82ED8388) {  // fn::Video_CachedReader64K
  const u32 obj = ctx.r3.u32, size = ctx.r5.u32, out = ctx.r6.u32, lr = static_cast<u32>(ctx.lr);
  const u64 pos = ctx.r4.u64, r10 = ctx.r10.u64;
  __imp__sub_82ED8388(ctx, base);
  static std::atomic<int> lines{0};
  const bool failed = ctx.r3.u32 == 0 || (AimAddrValid(out) && AimU32(base, out) == 0);
  static std::atomic<bool> first{true};
  if (!VidTrace() || !AimAddrValid(obj)) return;
  if (!(failed || first.exchange(false)) || lines.fetch_add(1) > 60) return;
  const u32 stream = AimU32(base, obj + 52);
  const u32 vt = AimAddrValid(stream) ? AimU32(base, stream) : 0;
  std::fprintf(stderr,
               "[eden] vtrace %lld ms: READER %s obj=%08X pos=%llX size=%X r10=%llX lr=%08X returns %X; +112=%X +524=%08X "
               "+536=%X stream=%08X vt=%08X [52]=%08X [56]=%08X [60]=%08X [12]=%08X [20]=%08X\n",
               VidMs(), failed ? "FAILED" : "first", obj, static_cast<unsigned long long>(pos), size,
               static_cast<unsigned long long>(r10), lr, ctx.r3.u32, AimU32(base, obj + 112), AimU32(base, obj + 524),
               AimU32(base, obj + 536), stream, vt, AimAddrValid(vt) ? AimU32(base, vt + 52) : 0,
               AimAddrValid(vt) ? AimU32(base, vt + 56) : 0, AimAddrValid(vt) ? AimU32(base, vt + 60) : 0,
               AimAddrValid(vt) ? AimU32(base, vt + 12) : 0, AimAddrValid(vt) ? AimU32(base, vt + 20) : 0);
  if (AimAddrValid(stream)) {
    std::fprintf(stderr, "[eden] vtrace    stream:");
    for (u32 d = 0; d < 96; d += 4) std::fprintf(stderr, " %08X", AimU32(base, stream + d));
    std::fprintf(stderr, "\n");
  }
}
