// eden - VR hooks: end of frame, camera, headset output and reticle (VR fork since stage 1).
// Until 2026-12-04 this was the beginning of eden_hooks.cpp; see eden_common.h for how the files are split.
// Everything stays OFF unless the environment variables are set: without them the binary behaves like the normal one.
//
//   EDEN_VR_CAMLOG=<file>      logs the calls to sub_82FC09A8 (world, view, projection): one full frame every
//                              EDEN_VR_CAMLOG_EVERY frames (600 by default) and the running total per caller.
//   EDEN_VR_FAKEPAD=1          sets m_bFakeNatalPad (obj+80) = 1 on leaving the constructor sub_82D495F0.
//   EDEN_VR_SEP=<units>        eye separation in world units; alternates the eye every EDEN_VR_PERIOD frames (1).
//   EDEN_VR_SBS=1              squeezes each eye into its half of the screen (x' = x/2 ± w/2) to view it side by side.
//   EDEN_VR_LR=<hex,hex,...>   only touches the calls whose lr is in the list (empty = all the perspective ones).
//   EDEN_VR_ORTHO=1            with SBS, also squeezes the orthographic projections (interface).
// Stage 4, only with the OpenXR build (EDEN_VR_OPENXR=1):
//   EDEN_VR_HEAD=1             the scene camera follows the headset's head (rotation, position and projection of each
//                              eye) and that pair is delivered as a projection layer. In menus and tutorials the
//                              floating screen stays. EDEN_VR_HEAD=2: projection always (for tests).
//   EDEN_VR_SCALE=<u>          game units per meter (100 by default) for the position of the head and of the eyes.
//   EDEN_VR_HEAD_POS=0         does not move the camera with the head position (only rotation and eye separation).
//   EDEN_VR_CONTROLLERS=1      the hands of the synthetic skeleton come from the headset's controllers instead of the file.

#include "eden_common.h"

#ifndef _WIN32
#include <dlfcn.h>
#endif

#include <chrono>
#include <cmath>
#include <map>
#include <mutex>

using namespace eden;

namespace eden {

VrOptions& Opt() {
  static VrOptions o;
  return o;
}

std::atomic<u32> g_frame{0};
std::atomic<bool> g_menu{true};  // the previous frame was a menu (or had no moving scene): floating screen

// The SDK's GPU library is loaded with dlopen (local) after startup: a weak symbol of the executable is never
// resolved against it (measured in run 261: in stage 3 the eye mark did not arrive and the eye was assigned
// by parity). Here the functions are looked up in the already loaded library, and only if the headset output was requested.
VrApi& Api() {
  static VrApi a;
  static bool resolved = false, requested = [] { const char* e = std::getenv("EDEN_VR_OPENXR"); return e && *e == '1'; }();
  static u32 attempts = 0;
  if (!requested || resolved || (attempts++ % 30) != 0) return a;
#ifdef _WIN32
  // The headset output (OpenXR) is Linux-only for now: on Windows the functions stay null and VR stays off.
  resolved = true;
  std::fprintf(stderr, "[vr] EDEN_VR_OPENXR is not supported on Windows yet\n");
#else
  if (void* h = dlopen("librexgpu-xenos-vulkan.so", RTLD_LAZY | RTLD_NOLOAD)) {
    a.mark_eye2 = reinterpret_cast<void (*)(int, const RexVrView*)>(dlsym(h, "rex_vr_mark_eye2"));
    a.state = reinterpret_cast<int (*)(RexVrState*)>(dlsym(h, "rex_vr_state"));
    resolved = true;
    std::fprintf(stderr, "[vr] link to the headset output: mark_eye2=%d state=%d%s\n", a.mark_eye2 != nullptr,
                 a.state != nullptr, a.state ? "" : " (this SDK build has no OpenXR: build with tools/build/build_xr.sh)");
  }
#endif
  return a;
}

}  // namespace eden

namespace {

constexpr u32 kPtrRender = 0x83394224;  // *kPtrRender = render object; view at +128, projection at +256

std::mutex g_mutex;
std::map<u32, u32> g_by_lr;       // running total since the last summary
u32 g_call_in_frame = 0;
u32 g_frame_seen = 0;

// 'P' perspective with row vectors (m[11]=±1, m[15]=0), 'p' perspective with column vectors (m[14]=±1),
// 'O' orthographic (m[15]=1 and no perspective term), '?' anything else.
char Classify(const u8* m) {
  const float m11 = ReadF(m, 11), m14 = ReadF(m, 14), m15 = ReadF(m, 15), m3 = ReadF(m, 3), m7 = ReadF(m, 7);
  if (std::fabs(m15) < 1e-4f && std::fabs(std::fabs(m11) - 1.0f) < 1e-3f && std::fabs(m3) < 1e-4f && std::fabs(m7) < 1e-4f)
    return 'P';
  if (std::fabs(m15) < 1e-4f && std::fabs(std::fabs(m14) - 1.0f) < 1e-3f) return 'p';
  if (std::fabs(m15 - 1.0f) < 1e-4f && std::fabs(m11) < 1e-4f && std::fabs(m3) < 1e-4f && std::fabs(m7) < 1e-4f &&
      std::fabs(m14) <= 1.0001f)
    return 'O';
  return '?';
}

void Dump(FILE* f, const char* name, const u8* m) {
  std::fprintf(f, " %s=[", name);
  for (int i = 0; i < 16; ++i) std::fprintf(f, "%s%.5g", i ? " " : "", ReadF(m, i));
  std::fprintf(f, "]");
}

}  // namespace

namespace {  // call chain (EDEN_VR_STACK), further down
u32 StackFrame();
void DumpStack(const char* where, PPCContext& ctx, u8* base);
}  // namespace

namespace {
// State of the frame in progress (touched by the camera hook and the end-of-frame hook, on the game's main thread).
struct VrFrame {
  u32 frame = ~0u;
  bool ready = false;       // there is a session and valid views
  RexVrState st{};
  bool proj = false;        // this pair is drawn with the headset view (projection layer)
  bool used_ok = false;     // this frame's scene camera used `used`
  RexVrView used{};
  bool menu = false;        // a menu or tutorial camera was seen in this frame
  u32 lr_menu = 0;          // why: the interface caller that was seen (1 = scene view not moving)
};
VrFrame g_vf;
bool g_ref_ok = false;
float g_ref[3];                  // head position at the start: origin of the movement
constexpr u32 kLrScene = 0x829EDEBC;

void Rotation(const float q[4], float R[3][3]) {
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  R[0][0] = 1 - 2 * (y * y + z * z), R[0][1] = 2 * (x * y - w * z), R[0][2] = 2 * (x * z + w * y);
  R[1][0] = 2 * (x * y + w * z), R[1][1] = 1 - 2 * (x * x + z * z), R[1][2] = 2 * (y * z - w * x);
  R[2][0] = 2 * (x * z - w * y), R[2][1] = 2 * (y * z + w * x), R[2][2] = 1 - 2 * (x * x + y * y);
}
// Prepares the frame state the first time it is called within the frame.
VrFrame& FrameVr(u32 frame, int eye) {
  VrFrame& c = g_vf;
  if (c.frame == frame) return c;
  const bool proj_before = c.proj;
  c.frame = frame;
  c.used_ok = false;
  c.menu = false;
  c.ready = Api().state && Api().state(&c.st) != 0;
  if (c.ready && !g_ref_ok) {
    for (int k = 0; k < 3; ++k) g_ref[k] = 0.5f * (c.st.eye[0].pos[k] + c.st.eye[1].pos[k]);
    g_ref_ok = true;
  }
  // The mode is decided on the left eye and holds for the whole pair.
  if (eye == 0)
    c.proj = c.ready && Opt().head && (Opt().head >= 2 || !g_menu.load(std::memory_order_relaxed));
  else
    c.proj = proj_before && c.ready;
  return c;
}
}  // namespace

// End of frame: the only function of the game that calls VdSwap.
REX_HOOK_RAW(sub_82E658D0) {  // fn::EndOfFrame
  const auto t_swap = std::chrono::steady_clock::now();
  {
    const u32 c0 = g_frame.load(std::memory_order_relaxed);
    const int eye = static_cast<int>((c0 / Opt().period) & 1);
    const bool mine = (g_vf.frame == c0);
    if (Api().mark_eye2) Api().mark_eye2(eye, (mine && g_vf.proj && g_vf.used_ok) ? &g_vf.used : nullptr);
    // Menu = an interface camera was seen, or the scene camera did not move (title, loading screens).
    if (Opt().camera) g_menu.store(!mine || g_vf.menu, std::memory_order_relaxed);
    if ((Opt().head || Opt().controllers) && std::getenv("EDEN_VR_TRACE") && c0 % 300 == 0)
      std::fprintf(stderr, "[vr-mode] frame=%u camera_seen=%d menu=%d by=%08X ready=%d proj=%d used=%d\n", c0, mine, g_vf.menu,
                   g_vf.lr_menu, g_vf.ready, g_vf.proj, g_vf.used_ok);
  }
  static bool done = false;
  if (StackFrame() && !done && g_frame.load() >= StackFrame()) {
    done = true;
    DumpStack("end_of_frame", ctx, base);
  }
  __imp__sub_82E658D0(ctx, base);
  StutterDiagFrame(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_swap).count());
  const u32 c = g_frame.fetch_add(1, std::memory_order_relaxed) + 1;
  // EDEN_VR_FPS=1: real frames per second every 600 frames (to measure the per-eye rate when alternating).
  static const bool fps = [] { const char* e = std::getenv("EDEN_VR_FPS"); return e && *e == '1'; }();
  if (fps && c % 600 == 0) {
    static auto before = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const double s = std::chrono::duration<double>(now - before).count();
    before = now;
    if (c > 600) std::fprintf(stderr, "[vr-fps] frame=%u %.1f fps\n", c, 600.0 / s);
  }
}

// Camera: sub_82FC09A8(r3 = world, r4 = view, r5 = projection).
REX_HOOK_RAW(sub_82FC09A8) {  // fn::SetCamera
  VrOptions& o = Opt();
  if (!o.camera) {
    __imp__sub_82FC09A8(ctx, base);
    return;
  }
  const u32 lr = static_cast<u32>(ctx.lr);
  const u32 g_view = ctx.r4.u32, g_proj = ctx.r5.u32;
  const u32 frame = g_frame.load(std::memory_order_relaxed);
  const char kind = Classify(reinterpret_cast<const u8*>(REX_RAW_ADDR(g_proj)));

  if (o.log) {
    std::lock_guard<std::mutex> lk(g_mutex);
    if (frame != g_frame_seen) {
      if (frame / o.every != g_frame_seen / o.every) {
        std::fprintf(o.log, "SUMMARY up_to_frame=%u", frame);
        for (auto& [k, v] : g_by_lr) std::fprintf(o.log, " %08X:%u", k, v);
        std::fprintf(o.log, "\n");
        std::fflush(o.log);
        g_by_lr.clear();
      }
      g_frame_seen = frame;
      g_call_in_frame = 0;
    }
    ++g_by_lr[lr];
    if (frame % o.every == 0) {
      const u8* P = reinterpret_cast<const u8*>(REX_RAW_ADDR(g_proj));
      const u8* V = reinterpret_cast<const u8*>(REX_RAW_ADDR(g_view));
      std::fprintf(o.log, "frame=%u n=%u lr=%08X type=%c", frame, g_call_in_frame, lr, kind);
      if (kind == 'P' || kind == 'p') {
        const float fovy = 2.0f * std::atan(1.0f / ReadF(P, 5)) * 57.29578f;
        std::fprintf(o.log, " fovy=%.2f aspect=%.4f", fovy, ReadF(P, 5) / ReadF(P, 0));
      }
      Dump(o.log, "P", P);
      Dump(o.log, "V", V);
      std::fprintf(o.log, "\n");
    }
    ++g_call_in_frame;
  }

  __imp__sub_82FC09A8(ctx, base);

  // Stage 4: headset head. The scene camera (a single caller) receives the rotation and position of the eye and its
  // asymmetric projection; the 3D interface layers mark the frame as "menu" (floating screen).
  if (o.head || o.controllers) {
    const int eye_i = static_cast<int>((frame / o.period) & 1);
    VrFrame& c = FrameVr(frame, eye_i);
    const u32 R0 = REX_LOAD_U32(kPtrRender);
    if (lr != kLrScene) {
      c.menu = true;
      c.lr_menu = lr;
    } else if (R0 && kind == 'P') {
      u8* V = reinterpret_cast<u8*>(REX_RAW_ADDR(R0 + 128));
      u8* P = reinterpret_cast<u8*>(REX_RAW_ADDR(R0 + 256));
      // Title and loading screens: the scene view is the identity; there is no world to look at there.
      bool identity = true;
      for (int i = 0; i < 16 && identity; ++i) identity = std::fabs(ReadF(V, i) - ((i % 5 == 0) ? 1.0f : 0.0f)) < 1e-5f;
      if (identity) c.menu = true, c.lr_menu = 1;
      if (c.proj) {
        const RexVrView& v = c.st.eye[eye_i];
        float Rm[3][3], t[3];
        Rotation(v.quat, Rm);
        for (int k = 0; k < 3; ++k) {
          const float center = 0.5f * (c.st.eye[0].pos[k] + c.st.eye[1].pos[k]);
          t[k] = o.scale * ((v.pos[k] - center) + (o.head_pos ? (center - g_ref[k]) : 0.0f));
        }
        // Row vectors: p_eye = p_view · M, with M = [R ; −Rᵀ·t] (OpenXR and the game: X right, Y up, −Z forward).
        float M[16] = {0}, A[16], N[16];
        for (int i = 0; i < 3; ++i)
          for (int j = 0; j < 3; ++j) M[4 * i + j] = Rm[i][j];
        for (int j = 0; j < 3; ++j) M[12 + j] = -(Rm[0][j] * t[0] + Rm[1][j] * t[1] + Rm[2][j] * t[2]);
        M[15] = 1.0f;
        for (int i = 0; i < 16; ++i) A[i] = ReadF(V, i);
        for (int i = 0; i < 4; ++i)
          for (int j = 0; j < 4; ++j) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += A[4 * i + k] * M[4 * k + j];
            N[4 * i + j] = s;
          }
        for (int i = 0; i < 16; ++i) WriteF(V, i, N[i]);
        const float tl = std::tan(v.fov[0]), tr = std::tan(v.fov[1]), tu = std::tan(v.fov[2]), td = std::tan(v.fov[3]);
        WriteF(P, 0, 2.0f / (tr - tl));
        WriteF(P, 5, 2.0f / (tu - td));
        WriteF(P, 8, (tr + tl) / (tr - tl));
        WriteF(P, 9, (tu + td) / (tu - td));
        c.used = v;
        c.used_ok = true;
        return;
      }
    }
    // No projection (menu): the usual stereo pair; if EDEN_VR_SEP was not given, the real separation of the eyes.
    if (o.sep == 0.0f && !o.sbs && c.ready && o.head && (kind == 'P')) {
      float d2 = 0;
      for (int k = 0; k < 3; ++k) d2 += (c.st.eye[1].pos[k] - c.st.eye[0].pos[k]) * (c.st.eye[1].pos[k] - c.st.eye[0].pos[k]);
      if (R0) {
        u8* V = reinterpret_cast<u8*>(REX_RAW_ADDR(R0 + 128));
        WriteF(V, 12, ReadF(V, 12) - (eye_i ? 0.5f : -0.5f) * std::sqrt(d2) * o.scale);
      }
      return;
    }
  }

  if (o.sep == 0.0f && !o.sbs) return;
  if (!o.lrs.empty()) {
    bool found = false;
    for (u32 v : o.lrs) found |= (v == lr);
    if (!found) return;
  }
  const bool persp = (kind == 'P' || kind == 'p');
  if (!persp && !(o.sbs && o.ortho && kind == 'O')) return;

  const u32 R = REX_LOAD_U32(kPtrRender);
  if (!R) return;
  u8* V = reinterpret_cast<u8*>(REX_RAW_ADDR(R + 128));
  u8* P = reinterpret_cast<u8*>(REX_RAW_ADDR(R + 256));
  const float eye = ((frame / o.period) & 1) ? 1.0f : -1.0f;  // -1 left, +1 right
  const bool row = (kind != 'p');

  if (persp && o.sep != 0.0f) {
    // Moving the eye +d along the camera's X axis = subtracting d from the X of every point in view space.
    const int i = row ? 12 : 3;
    WriteF(V, i, ReadF(V, i) - eye * o.sep * 0.5f);
  }
  if (o.sbs) {
    // x' = x/2 + eye*w/2: each eye in its half of the screen, without touching the viewport.
    for (int k = 0; k < 4; ++k) {
      const int ix = row ? 4 * k : k, iw = row ? 4 * k + 3 : 12 + k;
      WriteF(P, ix, 0.5f * ReadF(P, ix) + eye * 0.5f * ReadF(P, iw));
    }
  }
}

// Constructor of the Natal cursor: m_bFakeNatalPad is the byte obj+80 (0 by default).
REX_HOOK_RAW(sub_82D495F0) {  // fn::NatalCursor_Ctor
  const u32 obj = ctx.r3.u32;
  __imp__sub_82D495F0(ctx, base);
  if (Opt().fakepad && obj) {
    *reinterpret_cast<u8*>(REX_RAW_ADDR(obj + 80)) = 1;
    std::fprintf(stderr, "[vr] FakeNatalPad enabled on obj=%08X\n", obj);
  }
}

// --- Stage 2, part B: where each frame comes from ------------------------------------------------------------------
//   EDEN_VR_STACK=<frame>   on reaching that frame prints the call chain (lr values saved on the game's stack)
//                           at the end of frame (sub_82E658D0) and at the scene camera (sub_829EDDF8).
namespace {
u32 StackFrame() {
  static u32 v = [] {
    const char* e = std::getenv("EDEN_VR_STACK");
    return (e && *e) ? static_cast<u32>(std::atoi(e)) : 0u;
  }();
  return v;
}
void DumpStack(const char* where, PPCContext& ctx, u8* base) {
  std::fprintf(stderr, "[vr-stack] %s frame=%u lr=%08X:", where, g_frame.load(), static_cast<u32>(ctx.lr));
  u32 sp = ctx.r1.u32;
  for (int i = 0; i < 24 && sp >= 0x10000; ++i) {
    u32 prev, lr;
    std::memcpy(&prev, REX_RAW_ADDR(sp), 4);
    prev = __builtin_bswap32(prev);
    if (prev <= sp || prev - sp > 0x100000) break;
    std::memcpy(&lr, REX_RAW_ADDR(prev - 8), 4);
    lr = __builtin_bswap32(lr);
    std::fprintf(stderr, " %08X", lr);
    sp = prev;
  }
  std::fprintf(stderr, "\n");
}
}  // namespace

REX_HOOK_RAW(sub_829EDDF8) {  // fn::SceneCamera
  static bool done = false;
  if (StackFrame() && !done && g_frame.load() >= StackFrame()) {
    done = true;
    DumpStack("camera", ctx, base);
  }
  __imp__sub_829EDDF8(ctx, base);
}

// Stage 4: the reticle is 2D. It is drawn by sub_82D1A488 (method 5 of the sight object, virtual table 0x8237F560) at
// the screen position obj+696/700 (or +712/716), computed for the game's original camera (45° vertical, 16:9).
// When the frame is drawn with the headset view, that point no longer lands on what is being aimed at: here the
// pixel is converted to a direction (with the original projection), rotated with the head and projected again with the eye's.
// It is only changed during the draw; on exit it is restored, so as not to touch the game logic.
REX_HOOK_RAW(sub_82D1A488) {  // fn::Sight_DrawReticle
  const u32 obj = ctx.r3.u32;
  VrOptions& o = Opt();
  if (!o.head || !obj) {
    __imp__sub_82D1A488(ctx, base);
    return;
  }
  const u32 frame = g_frame.load(std::memory_order_relaxed);
  const int eye_i = static_cast<int>((frame / o.period) & 1);
  VrFrame& c = FrameVr(frame, eye_i);
  if (!c.proj) {
    __imp__sub_82D1A488(ctx, base);
    return;
  }
  u8* m = reinterpret_cast<u8*>(REX_RAW_ADDR(obj + 696));  // 6 floats: 696..716
  u8 saved[24];
  std::memcpy(saved, m, 24);
  const RexVrView& v = c.st.eye[eye_i];
  float Rm[3][3];
  Rotation(v.quat, Rm);
  const float tl = std::tan(v.fov[0]), tr = std::tan(v.fov[1]), tu = std::tan(v.fov[2]), td = std::tan(v.fov[3]);
  const float ty0 = 0.41421356f, tx0 = ty0 * 16.0f / 9.0f;
  for (int pair : {0, 4}) {  // (696,700) and (712,716)
    const float px = ReadF(m, pair), py = ReadF(m, pair + 1);
    const float d[3] = {(px - 640.0f) / 640.0f * tx0, (360.0f - py) / 360.0f * ty0, -1.0f};
    float e[3];
    for (int j = 0; j < 3; ++j) e[j] = d[0] * Rm[0][j] + d[1] * Rm[1][j] + d[2] * Rm[2][j];
    float nx = 9.0f, ny = 9.0f;  // off screen if it ends up behind
    if (e[2] < -1e-3f) {
      nx = (2.0f * (e[0] / -e[2]) - (tr + tl)) / (tr - tl);
      ny = (2.0f * (e[1] / -e[2]) - (tu + td)) / (tu - td);
    }
    WriteF(m, pair, 640.0f + nx * 640.0f);
    WriteF(m, pair + 1, 360.0f - ny * 360.0f);
  }
  __imp__sub_82D1A488(ctx, base);
  std::memcpy(m, saved, 24);
}
