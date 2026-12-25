// eden - GPU: the D3D wait that no longer spins, and the per-frame stutter diagnosis.
// Previously in eden_hooks.cpp; see eden_common.h.

#include "eden_common.h"

#include <atomic>
#include <chrono>
#include <thread>

using namespace eden;

// ---- Performance round: the D3D wait no longer spins ----
// sub_82E58A00 waits for the GPU to advance the read pointer of the command ring by calling
// sub_82E5DF40 in a loop (32 db16cyc and a 5 s hang detector), without ever yielding: the main thread burned a whole
// core. Here the original iteration is kept, but after a short stretch of spinning (EDEN_WAIT_SPIN_US, 50 by
// default) each iteration sleeps EDEN_WAIT_SLEEP_US microseconds (200 by default). EDEN_WAIT_SLEEP_US=0 keeps the original spin.
namespace {
struct WaitOpt {
  int sleep_us = 200, spin_us = 50;
  WaitOpt() {
    if (const char* e = std::getenv("EDEN_WAIT_SLEEP_US"); e && *e) sleep_us = std::max(0, std::atoi(e));
    if (const char* e = std::getenv("EDEN_WAIT_SPIN_US"); e && *e) spin_us = std::max(0, std::atoi(e));
    std::fprintf(stderr, "[eden] D3D wait: spin %d us, sleep %d us\n", spin_us, sleep_us);
  }
};
const WaitOpt& WaitCfg() { static const WaitOpt o; return o; }
thread_local std::chrono::steady_clock::time_point wait_start;
// EDEN_STUTTER_DIAG=<ms>: for each frame longer than <ms>, says how much was game work (between one Swap and the
// next), how long the Swap took and how much of all that was waiting for the GPU. Only counts the thread that calls Swap.
thread_local double wait_ms_frame = 0;
thread_local int waits_frame = 0;
}  // namespace

void StutterDiagFrame(double swap_ms) {
  static const double threshold = [] { const char* e = std::getenv("EDEN_STUTTER_DIAG"); return (e && *e) ? std::atof(e) : 0.0; }();
  if (threshold <= 0) return;
  static auto before = std::chrono::steady_clock::now();
  static auto origin = before;
  static u32 n = 0;
  const auto now = std::chrono::steady_clock::now();
  const double frame = std::chrono::duration<double, std::milli>(now - before).count();
  before = now;
  ++n;
  if (frame > threshold && n > 1)
    std::fprintf(stderr, "[eden] stutter %.1f s (mono=%.4f) frame=%u: %.1f ms = game %.1f + swap %.1f; waiting for the GPU %.1f ms in %d waits\n",
                 std::chrono::duration<double>(now - origin).count(),
                 std::chrono::duration<double>(now.time_since_epoch()).count(), n, frame, frame - swap_ms, swap_ms,
                 wait_ms_frame, waits_frame);
  wait_ms_frame = 0;
  waits_frame = 0;
}

REX_HOOK_RAW(sub_82E5DE48) {  // fn::GpuWait_Begin: sets up the state of a new wait
  wait_start = std::chrono::steady_clock::now();
  __imp__sub_82E5DE48(ctx, base);
}

REX_HOOK_RAW(sub_82E5DE78) {  // fn::GpuWait_End: closes the wait
  wait_ms_frame += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wait_start).count();
  ++waits_frame;
  __imp__sub_82E5DE78(ctx, base);
}

REX_HOOK_RAW(sub_82E5DF40) {  // fn::GpuWait_Step
  __imp__sub_82E5DF40(ctx, base);
  // On exit the runtime asks the thread to stop and, after 2 s, interrupts it only if it is in recompiled code. This loop
  // calls no kernel import and spends its time asleep here, so without this check the exit hung for many seconds (issue #2).
  if (ctx.stop_requested && ctx.stop_requested->load(std::memory_order_acquire)) throw rex::ThreadStop{};
  const WaitOpt& o = WaitCfg();
  if (o.sleep_us == 0 || ctx.r3.u32 == 0) return;  // 0 = stop waiting (device lost)
  if (std::chrono::steady_clock::now() - wait_start < std::chrono::microseconds(o.spin_us)) return;
  std::this_thread::sleep_for(std::chrono::microseconds(o.sleep_us));
}
