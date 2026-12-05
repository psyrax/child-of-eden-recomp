// eden - Kinect hooks: NUI library, Kinect mode without a Kinect (stage 2), synthetic skeleton, and reticle and
// shot trace (stage 3). Previously in eden_hooks.cpp; see eden_common.h.

#include "eden_common.h"

#include <cmath>
#include <map>
#include <mutex>

using namespace eden;

// --- NUI library (Kinect): logging and simulated startup ---------------------------------------------------------
//   EDEN_VR_NUILOG=1    logs to stderr the first calls to each NUI function, with its caller and result.
//   EDEN_VR_FAKENUI=1   NuiInitialize, NuiSkeletonTrackingEnable and NuiImageStreamOpen return success without touching
//                       the hardware; the "next frame" calls return failure (no data). Only to see what the game does.
namespace {
struct NuiOpt {
  bool log = false, fake = false;
  NuiOpt() {
    if (const char* e = std::getenv("EDEN_VR_NUILOG"); e && *e == '1') log = true;
    if (const char* e = std::getenv("EDEN_VR_FAKENUI"); e && *e == '1') fake = log = true;
  }
};
NuiOpt& Nui() {
  static NuiOpt o;
  return o;
}
void NuiLog(const char* name, std::atomic<u32>& n, u32 lr, u32 a0, u32 a1, u32 res) {
  const u32 k = n.fetch_add(1);
  if (k < 6 || (k % 2000) == 0)
    std::fprintf(stderr, "[vr-nui] %s #%u lr=%08X r3=%08X r4=%08X -> %08X\n", name, k, lr, a0, a1, res);
}
}  // namespace

#define VR_NUI_HOOK(sub, name, fake_expr)                                       \
  REX_HOOK_RAW(sub) {                                                           \
    NuiOpt& o = Nui();                                                          \
    if (!o.log) {                                                               \
      __imp__##sub(ctx, base);                                                  \
      return;                                                                   \
    }                                                                           \
    static std::atomic<u32> n{0};                                               \
    const u32 lr = static_cast<u32>(ctx.lr), a0 = ctx.r3.u32, a1 = ctx.r4.u32;  \
    if (o.fake && (fake_expr) != 1u)                                            \
      ctx.r3.u64 = static_cast<u32>(fake_expr);                                 \
    else                                                                        \
      __imp__##sub(ctx, base);                                                  \
    NuiLog(name, n, lr, a0, a1, ctx.r3.u32);                                    \
  }

// fake_expr: value to return in simulated mode; 1 = do not simulate (call the original).
VR_NUI_HOOK(sub_82D54010, "CNatal::Init", 1u)  // fn::CNatal_Init
VR_NUI_HOOK(sub_82D531E8, "CNatal::thread", 1u)  // fn::CNatal_Thread
VR_NUI_HOOK(sub_83106DC8, "NuiInitialize", 0u)  // fn::NuiInitialize
VR_NUI_HOOK(sub_830FB2E8, "NuiSkeletonTrackingEnable", 0u)  // fn::NuiSkeletonTrackingEnable
VR_NUI_HOOK(sub_830FB438, "NuiSkeletonGetNextFrame", 0x80004005u)  // fn::NuiSkeletonGetNextFrame
VR_NUI_HOOK(sub_830FD820, "NuiImageStreamOpen", 0u)  // fn::NuiImageStreamOpen
VR_NUI_HOOK(sub_830FCC68, "NuiImageStreamGetNextFrame", 0x80004005u)  // fn::NuiImageStreamGetNextFrame
VR_NUI_HOOK(sub_830FCF90, "NuiImageStreamReleaseFrame", 0u)  // fn::NuiImageStreamReleaseFrame
// Stage 2: the title adjusts the sensor tilt ("Your sensor is starting up") and retries while it fails.
VR_NUI_HOOK(sub_830FE6B8, "NuiCameraAdjustTilt", 0u)  // fn::NuiCameraAdjustTilt

// --- Stage 2: Kinect mode without a Kinect -----------------------------------------------------------------------
//   EDEN_VR_NATALACTIVE=<n>  before each CNatal::Update (sub_82D546A8) writes n to the sensor's global state
//                            (0x8337CCB0; 1 = "all good", what sub_82D52388 leaves when the frame arrives without error).
//                            Update copies it to obj+440 and sub_82D4E920 ("Kinect active?") answers yes with 1..3 or 10.
//                            Requires EDEN_VR_FAKENUI=1 (so that Init leaves obj+96 = 1).
namespace {
constexpr u32 kNatalState = 0x8337CCB0;
int NatalActive() {
  static int v = [] {
    const char* e = std::getenv("EDEN_VR_NATALACTIVE");
    return (e && *e) ? std::atoi(e) : 0;
  }();
  return v;
}
void WriteU32(u8* base, u32 addr, u32 v) {
  v = __builtin_bswap32(v);
  std::memcpy(REX_RAW_ADDR(addr), &v, 4);
}
}  // namespace

// --- Stage 2: synthetic skeleton ----------------------------------------------------------------------------------
//   EDEN_VR_SKELETON=1         before each CNatal::Update publishes a NUI_SKELETON_FRAME (2736 bytes) with one
//                              "tracked" player in the same global buffers where the Kinect thread (sub_82D531E8) leaves it:
//                              refined at 0x8337A120 + i*2736, raw at 0x8337B6D0 + i*2736 (i = *0x8337CC7C),
//                              frame number at 0x8333CA40, and sensor state = 1. Implies NATALACTIVE=1.
//   EDEN_VR_HANDS=<file>       position of the hands in meters, Kinect space (x to the player's right, y up,
//                              z = distance to the sensor): "rx ry rz lx ly lz" (right, left). Re-read every frame;
//                              this is the point where the VR controllers come in later. No file: right hand forward.
//                              Alternate format (stage 3): "a <right°> <up°> <trigger_n> <mode>", see PublishSkeleton.
namespace {
constexpr u32 kSkelRefined = 0x8337A120, kSkelRaw = 0x8337B6D0, kSkelIndex = 0x8337CC7C, kSkelFrame = 0x8333CA40;
constexpr u32 kSkelArrived = 0x8337CCAC, kSkelNoPlayer = 0x8333CA3C;
struct SkelOpt {
  bool active = false;
  const char* hands = nullptr;
  SkelOpt() {
    if (const char* e = std::getenv("EDEN_VR_SKELETON"); e && *e == '1') active = true;
    if (const char* e = std::getenv("EDEN_VR_HANDS"); e && *e) hands = e;
  }
};
SkelOpt& Skel() {
  static SkelOpt o;
  return o;
}
void WriteBE32(u8* p, u32 v) {
  v = __builtin_bswap32(v);
  std::memcpy(p, &v, 4);
}
void WriteVec(u8* p, float x, float y, float z, float w) {
  WriteF(p, 0, x), WriteF(p, 1, y), WriteF(p, 2, z), WriteF(p, 3, w);
}
// Joints in XDK order: hip, spine, shoulders, head, left arm (shoulder, elbow, wrist, hand),
// right arm, left leg (hip, knee, ankle, foot), right leg.
void BuildSkeleton(u8* f, u32 number, const float rh[3], const float lh[3]) {
  std::memset(f, 0, 2736);
  WriteBE32(f + 4, number * 33);     // liTimeStamp (low part), ms
  WriteBE32(f + 8, number);          // dwFrameNumber
  WriteVec(f + 16, 0, 1, 0, 1);      // vFloorClipPlane
  WriteVec(f + 32, 0, 1, 0, 0);      // vNormalToGravity
  u8* s = f + 48;                    // SkeletonData[0], 448 bytes each
  WriteBE32(s + 0, 2);               // eTrackingState = tracked
  WriteBE32(s + 4, 1);               // dwTrackingID
  const float z = 2.2f;
  float j[20][3] = {
      {0, 0, z},          {0, 0.2f, z},        {0, 0.45f, z},       {0, 0.65f, z},
      {-0.2f, 0.4f, z},   {0, 0, 0},           {0, 0, 0},           {lh[0], lh[1], lh[2]},
      {0.2f, 0.4f, z},    {0, 0, 0},           {0, 0, 0},           {rh[0], rh[1], rh[2]},
      {-0.1f, -0.05f, z}, {-0.1f, -0.5f, z},   {-0.1f, -0.9f, z},   {-0.1f, -0.95f, z - 0.1f},
      {0.1f, -0.05f, z},  {0.1f, -0.5f, z},    {0.1f, -0.9f, z},    {0.1f, -0.95f, z - 0.1f}};
  for (int side = 0; side < 2; ++side) {  // elbow and wrist interpolated between shoulder and hand
    const int h = side ? 8 : 4;
    for (int k = 0; k < 3; ++k) {
      j[h + 1][k] = j[h][k] + 0.5f * (j[h + 3][k] - j[h][k]);
      j[h + 2][k] = j[h][k] + 0.9f * (j[h + 3][k] - j[h][k]);
    }
    j[h + 1][1] -= 0.08f;
  }
  WriteVec(s + 16, j[0][0], j[0][1], j[0][2], 1);
  for (int i = 0; i < 20; ++i) {
    WriteVec(s + 32 + 16 * i, j[i][0], j[i][1], j[i][2], 1);
    WriteBE32(s + 352 + 4 * i, 2);   // joint tracked
  }
}
float g_rh[3], g_lh[3];  // last published hands (for the stage 3 trace)
// Stage 4: hands from the headset's controllers. Returns false if there is no session or no active controllers.
//  - In the level: the controller's direction (relative to the forward of LOCAL space) is the aim angle (stage 3
//    law). Right trigger = shot (one pulse per press). Left trigger held = rapid fire, aiming with
//    the left controller. Both grips = Euphoria.
//  - In menus and tutorials (floating screen): the right controller is a laser pointer on the screen; the point where
//    it hits is converted into the hand position that takes the cursor there (menu cursor law, stage 2).
bool HandsFromControllers(float rh[3], float lh[3]) {
  if (!Opt().controllers || !Api().state) return false;
  RexVrState st;
  if (!Api().state(&st)) return false;
  const RexVrController& R = st.controller[1];
  const RexVrController& L = st.controller[0];
  if (!R.active && !L.active) return false;
  auto fwd = [](const RexVrController& m, float d[3]) {  // −Z of the controller in LOCAL space
    const float x = m.quat[0], y = m.quat[1], z = m.quat[2], w = m.quat[3];
    d[0] = -2 * (x * z + w * y), d[1] = -2 * (y * z - w * x), d[2] = -(1 - 2 * (x * x + y * y));
  };
  auto angles = [&](const RexVrController& m, float* yaw, float* pitch) {
    float d[3];
    fwd(m, d);
    *yaw = std::atan2(d[0], -d[2]) * 57.29578f;
    *pitch = std::asin(std::fmax(-1.0f, std::fmin(1.0f, d[1]))) * 57.29578f;
    *yaw = std::fmax(-60.0f, std::fmin(60.0f, *yaw));
    *pitch = std::fmax(-45.0f, std::fmin(45.0f, *pitch));
  };
  static bool pressed = false;
  static int pulse = 0;
  const bool now = pressed ? (R.trigger > 0.3f) : (R.trigger > 0.6f);
  if (now && !pressed) pulse = 10;  // Update calls = 5 skeleton frames (like the file input)
  pressed = now;
  const float z = (pulse > 0) ? 1.55f : 1.75f;
  if (pulse > 0) --pulse;
  const float kDegrees = 133.33f, kRefX = 0.135f, kRefY = 0.2383f;
  static u32 n = 0;
  const bool trace = (std::getenv("EDEN_VR_TRACE") != nullptr) && (n++ % 60) == 0;
  if (g_menu.load(std::memory_order_relaxed)) {
    if (!R.active) return false;
    float d[3];
    fwd(R, d);
    if (d[2] > -0.05f) return false;  // pointing sideways or backwards: does not hit the screen
    const float s = (-st.quad_dist - R.pos[2]) / d[2];
    const float hx = R.pos[0] + s * d[0], hy = R.pos[1] + s * d[1];
    const float height = st.quad_width * 720.0f / 1280.0f;
    const float px = std::fmax(-60.0f, std::fmin(1340.0f, (hx / st.quad_width + 0.5f) * 1280.0f));
    const float py = std::fmax(-60.0f, std::fmin(780.0f, (0.5f - hy / height) * 720.0f));
    rh[0] = 0.20f + (px - 860.0f) / 3450.0f, rh[1] = 0.20f + (435.0f - py) / 1933.0f, rh[2] = 1.75f;
    if (trace)
      std::fprintf(stderr, "[vr-ctrl] menu px=%.0f py=%.0f hand=%.3f,%.3f ctrl=%.2f,%.2f,%.2f dir=%.2f,%.2f,%.2f\n", px, py, rh[0],
                   rh[1], R.pos[0], R.pos[1], R.pos[2], d[0], d[1], d[2]);
    return true;
  }
  float yaw = 0, pitch = 0;
  int mode = 0;
  if (R.grip > 0.7f && L.grip > 0.7f) {
    mode = 2;
    rh[0] = 0.3f, rh[1] = 0.9f, rh[2] = 2.0f;
    lh[0] = -0.3f, lh[1] = 0.9f, lh[2] = 2.0f;
  } else if (L.active && L.trigger > 0.5f) {
    mode = 1;
    angles(L, &yaw, &pitch);
    rh[0] = 0.3f, rh[1] = -0.15f, rh[2] = 2.15f;
    lh[0] = -kRefX + yaw / kDegrees, lh[1] = kRefY + pitch / kDegrees, lh[2] = 1.75f;
  } else if (R.active) {
    angles(R, &yaw, &pitch);
    rh[0] = kRefX + yaw / kDegrees, rh[1] = kRefY + pitch / kDegrees, rh[2] = z;
  } else {
    return false;
  }
  if (trace) std::fprintf(stderr, "[vr-ctrl] level mode=%d ang=%.1f,%.1f trig=%.2f/%.2f pulse=%d\n", mode, yaw, pitch, R.trigger, L.trigger, pulse);
  return true;
}
void PublishSkeleton(u8* base) {
  static u32 calls = 0, number = 100;
  float rh[3] = {0.30f, 0.35f, 1.75f}, lh[3] = {-0.30f, -0.15f, 2.15f};
  if (HandsFromControllers(rh, lh)) {
    // done: the hands come from the controllers
  } else if (Skel().hands) {
    if (FILE* a = std::fopen(Skel().hands, "r")) {
      char line[160] = {0};
      if (std::fgets(line, sizeof line, a)) {
        float v[6];
        float yaw, pitch;
        int shots = 0, mode = 0;
        if (line[0] == 'a' && std::sscanf(line + 1, "%f %f %d %d", &yaw, &pitch, &shots, &mode) >= 2) {
          // Stage 3: "VR controller" input: aim angle in degrees (right and up positive), trigger
          // counter and mode (0 = right hand, lock-on laser; 1 = left hand, rapid fire; 2 = both hands up,
          // Euphoria). It is translated to the hand the game expects with the law measured in run 240:
          //   angle = 133.33 °/m · (hand − reference), reference = (±0.135, 0.2383) for this skeleton.
          // Each time the counter changes, the hand advances 20 cm towards the sensor for 5 skeleton frames
          // (the game fires when the hand advances ≥ 11 cm in 120 ms; run 241).
          static int seen = 0, pulse = 0;
          if (shots != seen) {
            seen = shots;
            pulse = 10;  // Update calls (60/s) = 5 skeleton frames
          }
          const float z = (pulse > 0) ? 1.55f : 1.75f;
          if (pulse > 0) --pulse;
          const float kDegrees = 133.33f, kRefX = 0.135f, kRefY = 0.2383f;
          if (mode == 2) {
            rh[0] = 0.3f, rh[1] = 0.9f, rh[2] = 2.0f;
            lh[0] = -0.3f, lh[1] = 0.9f, lh[2] = 2.0f;
          } else if (mode == 1) {
            rh[0] = 0.3f, rh[1] = -0.15f, rh[2] = 2.15f;
            lh[0] = -kRefX + yaw / kDegrees, lh[1] = kRefY + pitch / kDegrees, lh[2] = z;
          } else {
            rh[0] = kRefX + yaw / kDegrees, rh[1] = kRefY + pitch / kDegrees, rh[2] = z;
          }
        } else if (std::sscanf(line, "%f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
          std::memcpy(rh, v, sizeof rh);
          std::memcpy(lh, v + 3, sizeof lh);
        }
      }
      std::fclose(a);
    }
  }
  std::memcpy(g_rh, rh, sizeof rh);
  std::memcpy(g_lh, lh, sizeof lh);
  WriteU32(base, kNatalState, 1);
  *reinterpret_cast<u8*>(REX_RAW_ADDR(kSkelNoPlayer)) = 0;  // Update copies it to obj+9832 ("No player detected")
  if ((calls++ & 1) != 0) return;  // 30 skeleton frames per second, like the sensor
  ++number;
  u32 i;
  std::memcpy(&i, REX_RAW_ADDR(kSkelIndex), 4);
  i = __builtin_bswap32(i) & 1;
  u8 f[2736];
  BuildSkeleton(f, number, rh, lh);
  std::memcpy(REX_RAW_ADDR(kSkelRefined + i * 2736), f, 2736);
  std::memcpy(REX_RAW_ADDR(kSkelRaw + i * 2736), f, 2736);
  *reinterpret_cast<u8*>(REX_RAW_ADDR(kSkelArrived)) = 1;
  WriteU32(base, kSkelFrame, number);
  if (number == 101) std::fprintf(stderr, "[vr] synthetic skeleton active (hands=%s)\n", Skel().hands ? Skel().hands : "fixed");
}
}  // namespace

REX_HOOK_RAW(sub_82D546A8) {  // fn::CNatal_Update
  const u32 obj = ctx.r3.u32;
  if (const int n = NatalActive()) {
    WriteU32(base, kNatalState, static_cast<u32>(n));
    static bool said = false;
    if (!said) {
      said = true;
      std::fprintf(stderr, "[vr] NatalActive=%d obj=%08X obj+96=%u\n", n, obj, *reinterpret_cast<u8*>(REX_RAW_ADDR(obj + 96)));
    }
  }
  if (Skel().active) PublishSkeleton(base);
  __imp__sub_82D546A8(ctx, base);
  // EDEN_VR_NATALDIAG=1: every 120 calls dumps the CNatal fields that decide "there is a player".
  static const bool diag = [] { const char* e = std::getenv("EDEN_VR_NATALDIAG"); return e && *e == '1'; }();
  static u32 n = 0;
  if (diag && (n++ % 120) == 0) {
    auto L = [&](u32 d) { u32 v; std::memcpy(&v, REX_RAW_ADDR(obj + d), 4); return __builtin_bswap32(v); };
    auto B = [&](u32 d) { return static_cast<u32>(*reinterpret_cast<u8*>(REX_RAW_ADDR(obj + d))); };
    std::fprintf(stderr,
                 "[vr-diag] n=%u hist=%08X no_frame=%u new=%u state=%u sel=%u/%u b9832=%u notices=%03X idx=%u frame=%u "
                 "skel0=%u id=%u ident=%u/%u\n",
                 n, L(104), L(432), B(436), L(440), B(9816), L(9820), B(9832), L(10348), L(10268), L(10272), L(576 + 48),
                 L(576 + 52), L(9924), L(9928));
  }
}

// Player identification: sub_82D4EFD8(obj, &user, enrollment_index) asks the NUI library which
// profile matches the skeleton. With the synthetic skeleton we answer "it is user 0" without touching the library.
REX_HOOK_RAW(sub_82D4EFD8) {  // fn::CNatal_IdentifyPlayer
  if (!Skel().active) {
    __imp__sub_82D4EFD8(ctx, base);
    return;
  }
  WriteU32(base, ctx.r4.u32, 0);
  ctx.r3.u64 = 1;
}

// The title's sign-in state machine (sub_82D70488): with EDEN_VR_NATALDIAG=1 logs every state change.
REX_HOOK_RAW(sub_82D70488) {  // fn::SignInStateMachine
  static const bool diag = [] { const char* e = std::getenv("EDEN_VR_NATALDIAG"); return e && *e == '1'; }();
  const u32 obj = ctx.r3.u32;
  __imp__sub_82D70488(ctx, base);
  if (!diag) return;
  auto L = [&](u32 d) { u32 v; std::memcpy(&v, REX_RAW_ADDR(obj + d), 4); return __builtin_bswap32(v); };
  auto B = [&](u32 d) { return static_cast<u32>(*reinterpret_cast<u8*>(REX_RAW_ADDR(obj + d))); };
  static u32 before[3] = {~0u, ~0u, ~0u};
  const u32 now[3] = {L(16), L(76), B(88)};
  if (std::memcmp(before, now, sizeof before) != 0) {
    std::memcpy(before, now, sizeof before);
    std::fprintf(stderr, "[vr-session] frame=%u state=%u sub=%u kinect=%u user=%d/%d end=%u b20-22=%u%u%u\n",
                 g_frame.load(), now[0], now[1], now[2], static_cast<int>(L(80)), static_cast<int>(L(84)), L(100),
                 B(20), B(21), B(22));
  }
}

// Storage selector: on the Kinect path the game calls XamShowNuiDeviceSelectorUI (sub_82E7AB78), which
// the runtime does not implement (stub); the game takes it as "no storage" and starts without a save.
// Its arguments are those of XamShowDeviceSelectorUI (sub_82E7AF08) preceded by the tracking id: it is redirected.
REX_HOOK_RAW(sub_82E7AB78) {  // fn::XamShowNuiDeviceSelectorUI
  if (!Skel().active) {
    __imp__sub_82E7AB78(ctx, base);
    return;
  }
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r6.u64;
  ctx.r6.u64 = ctx.r7.u64;
  ctx.r7.u64 = ctx.r8.u64;
  ctx.r8.u64 = ctx.r9.u64;
  sub_82E7AF08(ctx, base);
  std::fprintf(stderr, "[vr] XamShowNuiDeviceSelectorUI redirected -> %08X\n", ctx.r3.u32);
}

// --- Stage 3: reticle and gesture shot ------------------------------------------------------------------------------
//   EDEN_VR_TRACE=1   (a) revives the game's own debug trace: sub_829B1FF0 is a "printf" emptied in the
//                     retail build (just `blr`); here the format and its first two arguments are printed for the
//                     messages of the Kinect cursor class (formats at 0x823A4000..0x823A6000);
//                     (b) logs the final position of the reticle (sub_82D476F0) together with the published hands;
//                     (c) logs every change in the result of the shot detector (sub_82D47A10).
namespace {
bool Trace() {
  static const bool v = [] { const char* e = std::getenv("EDEN_VR_TRACE"); return e && *e == '1'; }();
  return v;
}
u32 TraceEvery() {
  static const u32 v = [] { const char* e = std::getenv("EDEN_VR_TRACE_EVERY"); return (e && *e) ? std::max(1, std::atoi(e)) : 30; }();
  return static_cast<u32>(v);
}
}  // namespace

REX_HOOK_RAW(sub_829B1FF0) {  // fn::DebugTrace
  if (!Trace()) return;
  const u32 f = ctx.r4.u32;
  if (f < 0x823A4000 || f >= 0x823A6000) return;
  static std::mutex m;
  static std::map<u32, u32> counts;
  std::lock_guard<std::mutex> lk(m);
  const u32 k = counts[f]++;
  if (k >= 3 && (k % TraceEvery()) != 0) return;
  char fmt[48];
  std::snprintf(fmt, sizeof fmt, "%s", reinterpret_cast<const char*>(REX_RAW_ADDR(f)));
  for (char* c = fmt; *c; ++c)
    if (*c == '\n') *c = ' ';
  double a, b;
  std::memcpy(&a, &ctx.r5.u64, 8);
  std::memcpy(&b, &ctx.r6.u64, 8);
  std::fprintf(stderr, "[vr-trace] frame=%u #%u '%s' r5=%d/%g r6=%d/%g f1=%g f2=%g lr=%08X\n", g_frame.load(), k, fmt,
               static_cast<int>(ctx.r5.u32), a, static_cast<int>(ctx.r6.u32), b, ctx.f1.f64, ctx.f2.f64,
               static_cast<u32>(ctx.lr));
}

REX_HOOK_RAW(sub_82D476F0) {  // fn::KinectCursor_FinalPosition
  if (Trace()) {
    static u32 n = 0;
    if ((n++ % TraceEvery()) == 0)
      std::fprintf(stderr, "[vr-sight] frame=%u x=%.2f y=%.2f r6=%u lr=%08X hands=%.3f,%.3f,%.3f|%.3f,%.3f,%.3f\n",
                   g_frame.load(), ctx.f1.f64, ctx.f2.f64, ctx.r6.u32, static_cast<u32>(ctx.lr), g_rh[0], g_rh[1],
                   g_rh[2], g_lh[0], g_lh[1], g_lh[2]);
  }
  __imp__sub_82D476F0(ctx, base);
}

REX_HOOK_RAW(sub_82D47A10) {  // fn::KinectCursor_DetectShot
  const u32 obj = ctx.r3.u32, a4 = ctx.r4.u32, a5 = ctx.r5.u32;
  __imp__sub_82D47A10(ctx, base);
  if (!Trace()) return;
  auto L = [&](u32 d) { u32 v; std::memcpy(&v, REX_RAW_ADDR(obj + d), 4); return __builtin_bswap32(v); };
  static u32 before[4] = {~0u, ~0u, ~0u, ~0u};
  const u32 now[4] = {ctx.r3.u32, L(2372), L(2376), L(488)};
  if (std::memcmp(before, now, sizeof before) != 0) {
    std::memcpy(before, now, sizeof before);
    std::fprintf(stderr, "[vr-shot] frame=%u res=%u b2372=%u joint=%u e488=%u args=%u,%u hands=%.3f,%.3f,%.3f|%.3f,%.3f,%.3f\n",
                 g_frame.load(), now[0], now[1], now[2], now[3], a4 & 255, a5 & 255, g_rh[0], g_rh[1], g_rh[2],
                 g_lh[0], g_lh[1], g_lh[2]);
  }
}

// sub_82D475A8(obj, r4): called by the paths that take a shot for granted (or cancel it). With the trace on, each
// call is logged (the first 400) to count shots without depending on the image.
REX_HOOK_RAW(sub_82D475A8) {  // fn::KinectCursor_ShotDone
  if (Trace()) {
    static u32 n = 0;
    if (n++ < 400)
      std::fprintf(stderr, "[vr-trigger] frame=%u #%u r4=%u lr=%08X hands=%.3f,%.3f,%.3f|%.3f,%.3f,%.3f\n", g_frame.load(), n,
                   ctx.r4.u32 & 255, static_cast<u32>(ctx.lr), g_rh[0], g_rh[1], g_rh[2], g_lh[0], g_lh[1], g_lh[2]);
  }
  __imp__sub_82D475A8(ctx, base);
}
