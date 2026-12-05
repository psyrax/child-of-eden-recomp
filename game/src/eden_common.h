// eden - what the hook files share.
//
// Until 2026-12-04 every hook lived in a single eden_hooks.cpp. It was split by topic without changing anything the
// hooks do:
//   eden_vr.cpp         end of frame, camera, headset output (OpenXR), reticle in the headset, call chain
//   eden_kinect.cpp     NUI library, Kinect mode without a Kinect, synthetic skeleton, reticle and shot trace
//   eden_audio_xma.cpp  XMA voices without a context (crashes of 2026-11-20)
//   eden_player.cpp     bot cheats: invincibility, auto-aim, extra damage to bosses
//   eden_video.cpp      WMV player: the file read the game took as empty, and its trace
//   eden_gpu.cpp        the D3D wait that no longer spins, and the stutter diagnosis
//   eden_levels.cpp     memexport readback per level, and skipping the boot warnings
// Readable names of the game functions are in eden_names.h.
//
// Only what two or more files use goes here. What belongs to a single file stays in its anonymous namespace.
#pragma once

#include "generated/default/eden_funcs.h"

#include <rex/ppc/hook.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "eden_names.h"


// Stages 3 and 4: if the SDK was built with the headset output (REXGLUE_VR_OPENXR), it exports rex_vr_mark_eye2 and
// rex_vr_state. The structs are a copy of the ones in vulkan_openxr.cpp: change both.
extern "C" {
struct RexVrView {
  float pos[3];
  float quat[4];  // x y z w
  float fov[4];   // left, right, up, down (radians)
  int valid;
};
struct RexVrController {
  int active;
  float pos[3];
  float quat[4];
  float trigger;
  float grip;
};
struct RexVrState {
  int ready;
  RexVrView eye[2];
  RexVrController controller[2];  // 0 = left, 1 = right
  float quad_dist, quad_width;
};
}

// End of frame (eden_vr.cpp) -> stutter diagnosis (eden_gpu.cpp).
void StutterDiagFrame(double swap_ms);

namespace eden {

// --- VR options (EDEN_VR_*; see the header of eden_vr.cpp). Used by eden_vr.cpp and eden_kinect.cpp. ---
struct VrOptions {
  FILE* log = nullptr;
  u32 every = 600;
  bool fakepad = false;
  float sep = 0.0f;
  u32 period = 1;
  bool sbs = false;
  bool ortho = false;
  std::vector<u32> lrs;
  bool camera = false;  // there is something to do in the camera hook
  int head = 0;
  float scale = 100.0f;
  bool head_pos = true;
  bool controllers = false;

  VrOptions() {
    if (const char* e = std::getenv("EDEN_VR_CAMLOG"); e && *e) log = std::fopen(e, "w");
    if (const char* e = std::getenv("EDEN_VR_CAMLOG_EVERY"); e && *e) every = std::max(1, std::atoi(e));
    if (const char* e = std::getenv("EDEN_VR_FAKEPAD"); e && *e == '1') fakepad = true;
    if (const char* e = std::getenv("EDEN_VR_SEP"); e && *e) sep = std::strtof(e, nullptr);
    if (const char* e = std::getenv("EDEN_VR_PERIOD"); e && *e) period = std::max(1, std::atoi(e));
    if (const char* e = std::getenv("EDEN_VR_SBS"); e && *e == '1') sbs = true;
    if (const char* e = std::getenv("EDEN_VR_ORTHO"); e && *e == '1') ortho = true;
    if (const char* e = std::getenv("EDEN_VR_LR"); e && *e) {
      char* end = nullptr;
      for (const char* p = e; *p;) {
        u32 v = static_cast<u32>(std::strtoul(p, &end, 16));
        if (end == p) break;
        lrs.push_back(v);
        p = (*end == ',') ? end + 1 : end;
      }
    }
    if (const char* e = std::getenv("EDEN_VR_HEAD"); e && *e) head = std::atoi(e);
    if (const char* e = std::getenv("EDEN_VR_SCALE"); e && *e) scale = std::strtof(e, nullptr);
    if (const char* e = std::getenv("EDEN_VR_HEAD_POS"); e && *e == '0') head_pos = false;
    if (const char* e = std::getenv("EDEN_VR_CONTROLLERS"); e && *e == '1') controllers = true;
    camera = log || sep != 0.0f || sbs || head || controllers;
    if (head || controllers)
      std::fprintf(stderr, "[vr] head=%d scale=%g head_pos=%d controllers=%d\n", head, scale, head_pos, controllers);
    if (camera || fakepad)
      std::fprintf(stderr, "[vr] log=%d every=%u fakepad=%d sep=%g period=%u sbs=%d ortho=%d lrs=%zu\n", log != nullptr,
                   every, fakepad, sep, period, sbs, ortho, lrs.size());
  }
};
VrOptions& Opt();  // a single instance, in eden_vr.cpp

// The SDK's GPU library is loaded with dlopen; its headset functions are kept here (eden_vr.cpp, Api()).
struct VrApi {
  void (*mark_eye2)(int, const RexVrView*) = nullptr;
  int (*state)(RexVrState*) = nullptr;
};
VrApi& Api();

extern std::atomic<u32> g_frame;  // finished frames (the end-of-frame hook increments it)
extern std::atomic<bool> g_menu;  // the previous frame was a menu (or had no moving scene): floating screen

// --- Reading and writing game memory (big-endian) ---
inline float ReadF(const u8* p, int i) {
  u32 v;
  std::memcpy(&v, p + 4 * i, 4);
  v = __builtin_bswap32(v);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

inline void WriteF(u8* p, int i, float f) {
  u32 v;
  std::memcpy(&v, &f, 4);
  v = __builtin_bswap32(v);
  std::memcpy(p + 4 * i, &v, 4);
}

inline float AimF(u8* base, u32 addr) {  // big-endian float from game memory
  u32 v;
  std::memcpy(&v, REX_RAW_ADDR(addr), 4);
  v = __builtin_bswap32(v);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
inline void AimWriteF(u8* base, u32 addr, float f) {
  u32 v;
  std::memcpy(&v, &f, 4);
  v = __builtin_bswap32(v);
  std::memcpy(REX_RAW_ADDR(addr), &v, 4);
}
inline u32 AimU32(u8* base, u32 addr) {
  u32 v;
  std::memcpy(&v, REX_RAW_ADDR(addr), 4);
  return __builtin_bswap32(v);
}
inline bool AimAddrValid(u32 d) { return d >= 0x10000 && (d & 3) == 0; }

}  // namespace eden
