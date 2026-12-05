// eden - bot cheats on the player and the sight: invincibility, auto-aim and extra damage to bosses.
// Previously in eden_hooks.cpp; see eden_common.h.

#include "eden_common.h"

#include <chrono>
#include <cmath>
#include <map>

using namespace eden;

// ---------------------------------------------------------------------------------------------------------------------
// Debug cheats. Off without their environment variable.
//   EDEN_INVINCIBLE=1   before each hit restores health to the maximum: the hit is processed in full (reaction, damage
//                       message, invulnerability window, HUD) but health never reaches 0.
//   EDEN_INVINCIBLE=2   does not even process the hit (does not call the original): no reaction and no blinking.
//
// What was measured in the PPC listing (static analysis, without running):
//   - Player class: vtable 0x823776A8, ctor sub_82D02E30, size 2512 (single factory sub_82D0A938).
//   - Health: signed 32-bit integer at obj+1332, from 0 to 10000; one petal = 2000 (sub_82D03AC0 converts it to
//     0..5). Initial value 6000 = 3 petals (sub_82D09418 @ `li r11,6000; stw r11,1332(r31)` and sub_82D05BE0).
//   - sub_82D07F00 (vtable slot 38, vt+152) is the ONLY function of the class that subtracts health:
//       lwz r10,1332(r29); mulli r11,r11,2000; subf. r11,r11,r10; (clamped at 0); stw r11,1332(r29)
//     with r11 = 0, 1 or 2 petals depending on a configuration byte (0 -> 0, 2 -> 2, other -> 1).
//   - Death is decided in the updates sub_82D05FC8 / sub_82D06E70:
//       lwz r11,1332(r31); cmpwi r11,0; bne ...; lwz r11,1344(r31); cmpwi r11,0; beq ...; vt[20]()  -> sub_82D05DE8
//     which sends message 5; CCheckPlayerMission (sub_82D5AF70/sub_82D5AFD0) drops its counter to 0 and sends
//     message 18; sub_82D89E98 sets bit 0 of stage+3548 and sub_82D8A8D8 creates CGameOverMenuTask (sub_82935538).
//   Since the hit subtracts at most 4000 (2 petals), with health at 10000 before the hit it never reaches 0.

namespace {
constexpr u32 kPlayerHealth = 1332;    // s32, 0..10000 (2000 per petal)
constexpr u32 kPlayerHealthMax = 10000;

int Invincible() {
  static const int v = [] {
    const char* e = std::getenv("EDEN_INVINCIBLE");
    return (e && *e) ? std::atoi(e) : 0;
  }();
  return v;
}
}  // namespace

// Player::Damage (sub_82D07F00, r3 = player). No return value the caller cares about (virtual call vt+152).
REX_HOOK_RAW(sub_82D07F00) {  // fn::Player_Damage
  const int mode = Invincible();
  const u32 obj = ctx.r3.u32;
  if (mode == 0 || !obj) {
    __imp__sub_82D07F00(ctx, base);
    return;
  }
  static u32 n = 0;
  if (n++ < 20 || n % 200 == 0)
    std::fprintf(stderr, "[health] hit %u on player=%08X health=%u (invincible=%d)\n", n, obj,
                 REX_LOAD_U32(obj + kPlayerHealth), mode);
  if (mode >= 2) return;  // hit ignored completely
  // Restore BEFORE the original: that way health never passes through 0 and the HUD never gets to see "0 petals".
  u32 v = __builtin_bswap32(kPlayerHealthMax);
  std::memcpy(REX_RAW_ADDR(obj + kPlayerHealth), &v, 4);
  __imp__sub_82D07F00(ctx, base);
}

//   EDEN_AUTOAIM=1      every frame moves the reticle to the LOCKABLE target closest to where the reticle already is.
//   EDEN_AUTOAIM=2      same, but also counts the targets with flag 0x08 (not lockable; [inferred] the rapid-fire ones).
//   Without the variable the hook just calls the original.
//
// What was measured in the PPC listing (static analysis, without running):
//   - Main::Player::Sight (vtable 0x8237F560). Its update (slot 4, sub_82D1D9D8) calls sub_82D1B5A8 once
//     (bl @0x82D1DCBC, single caller), which is the lock-on routine.
//   - sub_82D1B5A8 first sets the frame's reticle position at sight+696/700 (controller: copies sight+1460/1464;
//     Kinect: projects the matrix sight+1216) and right after calls sub_82D19760(sight, &ray, &W/2, &H/2, sight+696,
//     sight+700) (bl @0x82D1B830, single caller; lr = 0x82D1B834) to convert that pixel into a ray. EVERYTHING after that
//     (ray, "reticle on top", lock-on) reads sight+696/700 through a pointer (r19/r18). That is why the hook goes HERE:
//     writing sight+696/700 earlier gets overwritten, and writing later leaves the old ray.
//   - Targets: manager = *(sight+1488) (vtable 0x82376408); its slot 9 is sub_82AD9C90 = `addi r3,r3,264; blr`:
//     std::vector<Target*> with begin at manager+264 and end at manager+268 (4 bytes per element).
//   - Target: +4 health (s32), +8 flags (0x08 = not lockable), +12 current locks (s16), +14 maximum locks (s16),
//     +20 state (0 dead/inactive, 1 lockable, 2 locked to the maximum), +32 world position (4 floats), +56 radius.
//   - Projection (sub_8297C840): clip = (x,y,z,1) · (A·B), with A = cam+144 and B = cam+224 (row vectors);
//     X = (clip.x/clip.w + 1)·W/2, Y = (1 − clip.y/clip.w)·H/2; returns clip.z (> 0 = in front). Same units as
//     sight+696/700 (1280x720 pixels). cam = sub_82D262C0(*0x83377210), replicated below on the host.
//   - The game's lock-on test (0x82D1C530..0x82D1C6B4): state == 1, flags & 8 == 0, z > 0, X > 0, Y > 0, the box
//     [X±r, Y±r] touches the screen and touches the reticle box [mx±s, my±s] (s = sight+688, r = projected radius), and
//     sub_82CFBC10 accepts (locks < maximum and locks·damage < health). At most one lock per pass.
//
// Not verified at run time: that the manager's vtable is always 0x82376408 (that is why it is checked and reported), and
// that in controller mode nothing else depends on the player's own cursor.

namespace {
constexpr u32 kVtSight = 0x8237F560;
constexpr u32 kVtTargetManager = 0x82376408;
constexpr u32 kPtrCameras = 0x83377210;  // sub_8297C840: lis r11,-31945; lwz r3,29200(r11); bl sub_82D262C0

int AutoAim() {
  static const int v = [] {
    const char* e = std::getenv("EDEN_AUTOAIM");
    return (e && *e) ? std::atoi(e) : 0;
  }();
  return v;
}

// AimF, AimWriteF, AimU32 and AimAddrValid: in eden_common.h (video and levels use them too).

// sub_82D262C0 + sub_82D26150: active camera node; the camera data is at node+80.
u32 AimCamera(u8* base) {
  const u32 g = AimU32(base, kPtrCameras);
  if (!AimAddrValid(g)) return 0;
  u32 n = AimU32(base, g + 8);
  if (!AimAddrValid(n)) return 0;
  u32 next = AimU32(base, n + 384);
  if (next && *REX_RAW_ADDR(n + 32) == 0) {
    n = next;
    next = AimU32(base, n + 384);
    for (int i = 0; next && i < 64; ++i) {
      if (*REX_RAW_ADDR(n + 32) != 0) break;
      n = next;
      next = AimU32(base, n + 384);
    }
  }
  return n + 80;
}
}  // namespace

// The player's real cursor in controller mode. The sight update (sub_82D1D9D8) obtains it like this and copies it every frame to
// sight+1460/1464: manager = sub_829202B0(); a = manager->slot7(); dev = a->slot8(0); p = dev->slot19();
// x = *(p+4), y = *(p+8). Writing only sight+1460 does not work: it is overwritten on the next frame (run 478).
// Returns the address of p (0 if something does not match). Preserves the caller's context.
static u32 AimRealCursor(PPCContext& ctx, u8* base) {
  const PPCContext saved = ctx;
  u32 p = 0;
  auto virt = [&](u32 obj, u32 slot_bytes) -> bool {
    if (!AimAddrValid(obj)) return false;
    const u32 vt = AimU32(base, obj);
    if (!AimAddrValid(vt)) return false;
    const u32 f = AimU32(base, vt + slot_bytes);
    if (f < 0x82000000u || f >= 0x84000000u) return false;
    ctx.r3.u64 = obj;
    ctx.ctr.u64 = f;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    return true;
  };
  sub_829202B0(ctx, base);
  if (virt(ctx.r3.u32, 28)) {
    const u32 a = ctx.r3.u32;
    ctx.r4.u64 = 0;
    if (virt(a, 32) && virt(ctx.r3.u32, 76) && AimAddrValid(ctx.r3.u32)) p = ctx.r3.u32;
  }
  ctx = saved;
  return p;
}

// Left stick requested by the auto-aim. Measured in run 481: the camera moves with the cursor only when
// the stick moves it (the device recomputes the cursor every frame from the stick, with return to center), so
// writing the cursor does not turn the view (runs 478 to 480). The XamInputGetState wrapper (sub_8316E210) replaces
// user 0's stick while the request is fresh.
static std::atomic<int> g_aim_lx{0}, g_aim_ly{0};
static std::atomic<long long> g_aim_ms{0};
static long long AimNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static void AimRequestStick(float x, float y) {  // x right, y DOWN (screen), in -1..1
  x = std::min(1.0f, std::max(-1.0f, x));
  y = std::min(1.0f, std::max(-1.0f, y));
  g_aim_lx.store(static_cast<int>(x * 32767.0f));
  g_aim_ly.store(static_cast<int>(-y * 32767.0f));
  g_aim_ms.store(AimNowMs());
}

// sub_8316E210(r3 = user, r4 = XINPUT_STATE*): `mr r5,r4; li r4,1; b XamInputGetState`.
REX_HOOK_RAW(sub_8316E210) {  // fn::XamInputGetState_Wrapper
  const u32 user = ctx.r3.u32, state = ctx.r4.u32;
  __imp__sub_8316E210(ctx, base);
  if (AutoAim() == 0 || user != 0 || ctx.r3.u32 != 0 || !AimAddrValid(state)) return;
  if (AimNowMs() - g_aim_ms.load() > 150) return;  // stale request: the controller rules
  static std::atomic<u32> packet{0x40000000};
  const u32 pk = __builtin_bswap32(packet.fetch_add(1));
  std::memcpy(REX_RAW_ADDR(state), &pk, 4);  // different dwPacketNumber: so the game does not discard the state
  const u16 lx = __builtin_bswap16(static_cast<u16>(static_cast<int16_t>(g_aim_lx.load())));
  const u16 ly = __builtin_bswap16(static_cast<u16>(static_cast<int16_t>(g_aim_ly.load())));
  std::memcpy(REX_RAW_ADDR(state + 8), &lx, 2);   // Gamepad.sThumbLX
  std::memcpy(REX_RAW_ADDR(state + 10), &ly, 2);  // Gamepad.sThumbLY
}

// sub_82D19760(r3 = sight, r4 = &ray, r5 = &W/2, r6 = &H/2, r7 = sight+696, r8 = sight+700).
REX_HOOK_RAW(sub_82D19760) {  // fn::Sight_PixelToRay
  const int mode = AutoAim();
  const u32 sight = ctx.r3.u32;
  if (mode == 0 || static_cast<u32>(ctx.lr) != 0x82D1B834 || !sight || AimU32(base, sight) != kVtSight) {
    __imp__sub_82D19760(ctx, base);
    return;
  }
  static u32 calls = 0;
  ++calls;
  const bool trace = calls <= 30 || calls % 300 == 0;

  const u32 manager = AimU32(base, sight + 1488);
  if (!AimAddrValid(manager) || AimU32(base, manager) != kVtTargetManager) {
    static bool warned = false;
    if (!warned) {
      warned = true;
      std::fprintf(stderr,
                   "[eden] autoaim: the target manager (sight+1488=%08X) does not have the expected vtable %08X (it has "
                   "%08X); the reticle is left untouched.\n",
                   manager, kVtTargetManager, AimAddrValid(manager) ? AimU32(base, manager) : 0);
    }
    __imp__sub_82D19760(ctx, base);
    return;
  }
  const u32 cam = AimCamera(base);
  const u32 begin = AimU32(base, manager + 264), end = AimU32(base, manager + 268);
  const u32 n = (cam && AimAddrValid(begin) && end >= begin) ? (end - begin) / 4 : 0;
  if (n == 0 || n > 4096) {  // no targets, no camera or inconsistent vector: touch nothing
    if (trace) std::fprintf(stderr, "[eden] autoaim: 0 targets (vector %08X..%08X cam=%08X)\n", begin, end, cam);
    __imp__sub_82D19760(ctx, base);
    return;
  }

  // C = A·B (view·projection), row vectors.
  float A[4][4], B[4][4], C[4][4];
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) {
      A[i][j] = AimF(base, cam + 144 + 16 * i + 4 * j);
      B[i][j] = AimF(base, cam + 224 + 16 * i + 4 * j);
    }
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) C[i][j] = A[i][0] * B[0][j] + A[i][1] * B[1][j] + A[i][2] * B[2][j] + A[i][3] * B[3][j];

  const float mw = AimF(base, ctx.r5.u32), mh = AimF(base, ctx.r6.u32);  // W/2 and H/2, the same ones the lock-on uses
  // EDEN_AIM_TEST=1 (diagnostic): alternates the real cursor between the top and the bottom edge every 600 frames and
  // logs the view matrix, to measure whether the camera responds to the cursor.
  static const int test = [] { const char* e = std::getenv("EDEN_AIM_TEST"); return e ? std::atoi(e) : 0; }();  // 2 = log only
  if (test) {
    const u32 phase = (calls / 600) % 2;
    const u32 real = AimRealCursor(ctx, base);
    const float qy = phase ? 2.0f * mh - 24.0f : 24.0f;
    if (test == 1) {
      if (real) { AimWriteF(base, real + 4, mw); AimWriteF(base, real + 8, qy); }
      AimWriteF(base, ctx.r7.u32, mw);
      AimWriteF(base, ctx.r8.u32, qy);
    }
    if (calls % 100 == 0)
      std::fprintf(stderr, "[eden] aim_test: n=%u phase=%u view col2=(%.3f,%.3f,%.3f) col1=(%.3f,%.3f,%.3f) pos=(%.1f,%.1f,%.1f) cursor=(%.0f,%.0f)\n",
                   calls, phase, A[0][2], A[1][2], A[2][2], A[0][1], A[1][1], A[2][1], A[3][0], A[3][1], A[3][2],
                   AimF(base, ctx.r7.u32), AimF(base, ctx.r8.u32));
    __imp__sub_82D19760(ctx, base);
    return;
  }
  const u32 px = ctx.r7.u32, py = ctx.r8.u32;                          // sight+696 and sight+700
  const float mx = AimF(base, px), my = AimF(base, py);

  u32 alive = 0, candidates = 0;
  u32 r_st2 = 0, r_stx = 0, r_nolock = 0, r_behind = 0, r_off = 0;  // why each live target was discarded
  float best = 1e30f, ex = 0, ey = 0;
  u32 chosen = 0;
  // The out-of-view target with the most health (the boss before its projectiles), to turn towards it.
  float fx = 0, fy = 0;  // direction on screen (right, down) towards that target
  int off_health = -1;
  u32 off_chosen = 0;
  auto offscreen = [&](u32 b, float dx, float dy) {
    const int health = static_cast<int>(AimU32(base, b + 4));
    if (health > off_health) {
      off_health = health;
      fx = dx;
      fy = dy;
      off_chosen = b;
    }
  };
  for (u32 k = 0; k < n; ++k) {
    const u32 b = AimU32(base, begin + 4 * k);
    if (!AimAddrValid(b)) continue;
    const u32 state = AimU32(base, b + 20);
    if (state != 0) ++alive;
    {  // EDEN_DAMAGE=N (bot cheat, off without the variable): each hit on a big target (bosses, health > 1000) takes
       // N times what the game took. Measured in run 483: the Journey boss has 10 000 health and each laser
       // takes 1, in batches of ~6 every 165 frames; at the bot's pace that would be hours.
      static const int damage = [] { const char* e = std::getenv("EDEN_DAMAGE"); return e ? std::atoi(e) : 0; }();
      static std::map<u32, int> healths;
      static u32 notices = 0;
      const int health = static_cast<int>(AimU32(base, b + 4));
      auto it = healths.find(b);
      if (health > 1000) {
        if (it == healths.end()) {
          if (healths.size() > 64) healths.clear();
          healths[b] = health;
        } else if (health < it->second) {
          int new_health = health;
          if (damage > 1) {
            new_health = std::max(1, health - (it->second - health) * (damage - 1));
            const u32 be = __builtin_bswap32(static_cast<u32>(new_health));
            std::memcpy(REX_RAW_ADDR(b + 4), &be, 4);
          }
          if (notices++ % 50 == 0)
            std::fprintf(stderr, "[eden] boss %08X health %d -> %d (EDEN_DAMAGE=%d leaves it at %d) frame %u flags=%08X\n", b,
                         it->second, health, damage, new_health, calls, AimU32(base, b + 8));
          it->second = new_health;
        } else {
          it->second = health;
        }
      } else if (it != healths.end()) {
        healths.erase(it);
      }
    }
    if (state != 1) {                                         // 0 dead/inactive, 2 already locked to the maximum
      if (state == 2) ++r_st2; else if (state != 0) ++r_stx;
      continue;
    }
    if (mode < 2 && (AimU32(base, b + 8) & 0x08)) { ++r_nolock; continue; }  // not lockable
    const float p[4] = {AimF(base, b + 32), AimF(base, b + 36), AimF(base, b + 40), 1.0f};
    float c[4];
    for (int j = 0; j < 4; ++j) c[j] = p[0] * C[0][j] + p[1] * C[1][j] + p[2] * C[2][j] + p[3] * C[3][j];
    if (!(c[2] > 0.0f) || !(std::fabs(c[3]) > 1e-6f)) {  // behind the camera
      ++r_behind;
      offscreen(b, c[0], -c[1]);  // clip.x and clip.y keep the side (right/up) even if w is negative
      continue;
    }
    const float x = (c[0] / c[3] + 1.0f) * mw, y = (1.0f - c[1] / c[3]) * mh;
    if (!(x > 0.0f && y > 0.0f && x < 2.0f * mw && y < 2.0f * mh)) {  // off screen
      if (trace && r_off < 3)
        std::fprintf(stderr, "[eden] autoaim: off screen target=%08X (%.0f,%.0f) health=%d flags=%08X\n", b, x, y,
                     static_cast<int>(AimU32(base, b + 4)), AimU32(base, b + 8));
      ++r_off;
      offscreen(b, x - mw, y - mh);
      continue;
    }
    ++candidates;
    const float d = (x - mx) * (x - mx) + (y - my) * (y - my);
    if (d < best) {
      best = d;
      ex = x;
      ey = y;
      chosen = b;
    }
  }
  if (chosen) {
    AimWriteF(base, px, ex);
    AimWriteF(base, py, ey);
    AimRequestStick((ex - mw) / mw, (ey - mh) / mh);  // and the view follows the target
  } else if (off_chosen) {
    // Run 475 (Journey): the boss ends up above the screen and the view only turns if the player's cursor goes
    // to the edge. With no targets on screen the cursor (sight+1460/1464, what the game copies to sight+696/700 in
    // controller mode) is taken to the edge closest to the target that was left out.
    // Point on the screen edge in the direction of the target (also valid if it ended up behind the camera).
    const float margin = 24.0f;
    float ax = std::fabs(fx), ay = std::fabs(fy);
    if (ax < 1e-3f && ay < 1e-3f) { fx = 1.0f; ax = 1.0f; }  // right behind: turn to the right
    const float k = std::min(ax > 1e-3f ? (mw - margin) / ax : 1e30f, ay > 1e-3f ? (mh - margin) / ay : 1e30f);
    const float bx = mw + fx * k, by = mh + fy * k;
    const float len = std::sqrt(fx * fx + fy * fy);
    AimRequestStick(fx / len, fy / len);
    const u32 real = 0;
    AimWriteF(base, px, bx);
    AimWriteF(base, py, by);
    if (trace)
      std::fprintf(stderr, "[eden] autoaim: no targets on screen; cursor to the edge (%.0f,%.0f) towards target=%08X "
                           "health=%d dir=(%.0f,%.0f) real_cursor=%08X\n", bx, by, off_chosen, off_health, fx, fy, real);
  }
  if (trace) {
    if (chosen)
      std::fprintf(stderr, "[eden] autoaim: %u targets, chosen (%.1f,%.1f)  [vector=%u alive=%u target=%08X health=%d "
                           "before=(%.1f,%.1f)]\n",
                   candidates, ex, ey, n, alive, chosen, static_cast<int>(AimU32(base, chosen + 4)), mx, my);
    else
      std::fprintf(stderr, "[eden] autoaim: 0 targets, chosen (none)  [vector=%u alive=%u before=(%.1f,%.1f) "
                           "discarded: locked=%u other_state=%u not_lockable=%u behind=%u off_screen=%u]\n", n,
                   alive, mx, my, r_st2, r_stx, r_nolock, r_behind, r_off);
  }
  __imp__sub_82D19760(ctx, base);  // the ray is computed with the new position already
}
