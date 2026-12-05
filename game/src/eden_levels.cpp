// eden - levels and boot: memexport readback only in the levels that need it, and skipping the boot warnings.
// Previously in eden_hooks.cpp; see eden_common.h.

#include "eden_common.h"

#include <chrono>

using namespace eden;

// --- Memexport readback only in the levels that need it ---
// The readback (gpu.xenos.readback_memexport) is needed in Evolution: without it the whale's projectiles spawn at the
// world origin. With it, the late copy of the fast path eventually crashes Beauty, Journey and Hope (usually after
// several minutes), and the synchronous path drops to 30-53 fps. So it is turned on when a level of the list loads
// and off when any other stage loads. sub_82D88D60 loads the pending stage; r6 is its name ("evolution::"), the
// std::string at StageManager+512 that jumpStage sub_82D88F88 reads.
//   EDEN_READBACK_LEVELS=evolution   (default) comma separated list; "all" leaves the setting as given on the command
//                                    line, and so does "none" (use the command line option to turn it off).
#include <rex/settings_registry.h>
namespace {
const char* ReadbackLevels() {
  static const char* v = [] { const char* e = std::getenv("EDEN_READBACK_LEVELS"); return (e && *e) ? e : "evolution"; }();
  return v;
}
bool LevelInList(const char* list, const char* level) {
  const size_t n = std::strlen(level);
  for (const char* p = list; *p;) {
    const char* q = std::strchr(p, ',');
    const size_t len = q ? static_cast<size_t>(q - p) : std::strlen(p);
    if (len == n && std::strncmp(p, level, n) == 0) return true;
    if (!q) break;
    p = q + 1;
  }
  return false;
}
}  // namespace
REX_HOOK_RAW(sub_82D88D60) {  // fn::StageManager_LoadPendingStage
  const u32 name_g = ctx.r6.u32;
  char level[48] = {};
  if (name_g >= 0x10000 && name_g < 0xF0000000u) {
    const char* s = reinterpret_cast<const char*>(REX_RAW_ADDR(name_g));
    for (size_t i = 0; i + 1 < sizeof(level) && s[i] >= 0x20 && s[i] < 0x7F; ++i) level[i] = s[i];
  }
  if (char* sep = std::strstr(level, "::")) *sep = 0;  // arrives as "evolution::" (stage::area)
  if (!level[0]) {  // the other call, with no name: not a stage change
    __imp__sub_82D88D60(ctx, base);
    return;
  }
  const char* list = ReadbackLevels();
  if (std::strcmp(list, "all") != 0 && std::strcmp(list, "none") != 0) {
    const bool on = LevelInList(list, level);
    auto r = ::rex::GetSettingsRegistry().SetText("gpu.xenos.readback_memexport", on ? "true" : "false");
    std::fprintf(stderr, "[eden] stage '%s': memexport readback %s%s\n", level, on ? "ON" : "off",
                 r ? "" : " (could not change the setting)");
  } else {
    std::fprintf(stderr, "[eden] stage '%s' (memexport readback left as given: %s)\n", level, list);
  }
  __imp__sub_82D88D60(ctx, base);
}

// --- Skip the boot warnings ---
// The "advertise" controller (sub_82E01280, once per frame) keeps its state at +232. States 1 to 6 are the three
// warning screens (health x2 and autosave): each one waits 4.0 s on the clock at +124 and fades for 1.0 s (phase at
// +412: 3 in, 1 out, 2 done; progress at +404, duration at +408). No button shortens them.
// With the option, while the state is between 1 and 6 the clock is taken as elapsed and the running fade as finished:
// the machine walks the same states (creates and destroys the same things) in a few frames. State 0 (loading) and
// 7 onwards (logos, opening movie, title) are left alone.
//   EDEN_SKIP_WARNINGS=1      (off by default)
//   EDEN_SKIP_WARNINGS=diag   skips nothing; prints every state change with its time (to measure)
namespace {
bool SkipWarnings() {
  static const bool v = [] { const char* e = std::getenv("EDEN_SKIP_WARNINGS"); return e && *e == 0x31; }();
  return v;
}
}  // namespace
REX_HOOK_RAW(sub_82E01280) {  // fn::Advertise_Update
  const u32 obj = ctx.r3.u32;
  static const bool diag = [] { const char* e = std::getenv("EDEN_SKIP_WARNINGS"); return e && *e; }();
  if (diag && AimAddrValid(obj)) {
    static u32 prev = 0xFFFFFFFFu;
    static const auto origin = std::chrono::steady_clock::now();
    const u32 state = AimU32(base, obj + 232);
    if (state != prev) {
      std::fprintf(stderr, "[eden] advertise: state %u -> %u at %.2f s\n", prev, state,
                   std::chrono::duration<double>(std::chrono::steady_clock::now() - origin).count());
      prev = state;
    }
  }
  if (SkipWarnings() && AimAddrValid(obj)) {
    const u32 state = AimU32(base, obj + 232);
    if (state >= 1 && state <= 6) {
      static bool told = false;
      if (!told) { told = true; std::fprintf(stderr, "[eden] boot warnings: skipping (EDEN_SKIP_WARNINGS)\n"); }
      AimWriteF(base, obj + 124, 1.0e6f);  // screen clock elapsed
      const u32 phase = AimU32(base, obj + 412);
      if (phase == 1 || phase == 3) AimWriteF(base, obj + 404, AimF(base, obj + 408));  // fade finished
    }
  }
  __imp__sub_82E01280(ctx, base);
}
