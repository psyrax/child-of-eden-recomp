// eden - name map of the game functions the hooks touch.
//
// The translated code names every function by its address (sub_XXXXXXXX). This header gives a readable name to each
// one we hook, with a line on what it does and where the name comes from. No name is made up: it comes from the
// comment the hook already had (what was measured in the runs or read in the PPC listing), from the name of the XDK
// library function it wraps, or from the name the game itself uses (class or string). Functions without evidence are
// listed at the bottom as "unidentified". Only names and addresses live here: nothing from the game.
//
// Why constants and not aliases: REX_HOOK_RAW(sub_X) pastes the name to form sub_X and __imp__sub_X, so the hook is
// still written with sub_X. The readable name lives here as a constant holding the address (to search for it, or to
// use it in logs or lr comparisons) and as a comment next to each hook: `REX_HOOK_RAW(sub_X) {  // fn::Name`.
// No hook uses these constants: including them does not change the binary.
//
// Sources: [hook] = the hook's comment, measured in runs or in the PPC listing; [XDK] = name of the system library
// function it wraps; [game] = class name or string of the game itself.
#pragma once

#include <cstdint>

namespace eden::fn {

// --- Frame, camera and VR (eden_vr.cpp) ---
inline constexpr std::uint32_t EndOfFrame = 0x82E658D0;     // the only game function that calls VdSwap [hook]
inline constexpr std::uint32_t SetCamera = 0x82FC09A8;      // (r3 = world, r4 = view, r5 = projection) [hook]
inline constexpr std::uint32_t SceneCamera = 0x829EDDF8;    // scene camera; its SetCamera call is lr 0x829EDEBC [hook]
inline constexpr std::uint32_t NatalCursor_Ctor = 0x82D495F0;  // Natal cursor constructor; obj+80 = m_bFakeNatalPad [hook, game]
inline constexpr std::uint32_t Sight_DrawReticle = 0x82D1A488;  // method 5 of the sight (vtable 0x8237F560); draws at obj+696/700 [hook]

// --- Kinect / NUI (eden_kinect.cpp) ---
inline constexpr std::uint32_t CNatal_Init = 0x82D54010;    // startup of the sensor class [hook, game: CNatal]
inline constexpr std::uint32_t CNatal_Thread = 0x82D531E8;  // Kinect thread: leaves the skeletons in the global buffers [hook]
inline constexpr std::uint32_t CNatal_Update = 0x82D546A8;  // per-frame update; copies the sensor state to obj+440 [hook]
inline constexpr std::uint32_t CNatal_IdentifyPlayer = 0x82D4EFD8;  // (obj, &user, index) which profile the skeleton is [hook]
inline constexpr std::uint32_t NuiInitialize = 0x83106DC8;              // [XDK]
inline constexpr std::uint32_t NuiSkeletonTrackingEnable = 0x830FB2E8;  // [XDK]
inline constexpr std::uint32_t NuiSkeletonGetNextFrame = 0x830FB438;    // [XDK]
inline constexpr std::uint32_t NuiImageStreamOpen = 0x830FD820;         // [XDK]
inline constexpr std::uint32_t NuiImageStreamGetNextFrame = 0x830FCC68;  // [XDK]
inline constexpr std::uint32_t NuiImageStreamReleaseFrame = 0x830FCF90;  // [XDK]
inline constexpr std::uint32_t NuiCameraAdjustTilt = 0x830FE6B8;        // [XDK]
inline constexpr std::uint32_t XamShowNuiDeviceSelectorUI = 0x82E7AB78;  // storage selector on the Kinect path [XDK]
inline constexpr std::uint32_t XamShowDeviceSelectorUI = 0x82E7AF08;     // not hooked; the one above is redirected to it [XDK]
inline constexpr std::uint32_t SignInStateMachine = 0x82D70488;  // the title's sign-in state machine [hook]
inline constexpr std::uint32_t DebugTrace = 0x829B1FF0;          // debug "printf", emptied (`blr`) in the retail build [hook]
inline constexpr std::uint32_t KinectCursor_FinalPosition = 0x82D476F0;  // final reticle position of the Kinect cursor [hook]
inline constexpr std::uint32_t KinectCursor_DetectShot = 0x82D47A10;     // gesture shot detector [hook]
inline constexpr std::uint32_t KinectCursor_ShotDone = 0x82D475A8;       // called by the paths that take a shot as done (or cancel it) [hook]

// --- XMA audio (eden_audio_xma.cpp) ---
inline constexpr std::uint32_t Xma_WritePending = 0x82E84FE8;     // copies each stream's pending state to its XMA context [hook]
inline constexpr std::uint32_t Xma_ReleaseContexts = 0x82E84760;  // XMAReleaseContext of a player, without the critical section [hook]
inline constexpr std::uint32_t Xma_CreateContexts = 0x82E84650;   // XMACreateContext for the missing ones; leaves 0 on failure [hook]
inline constexpr std::uint32_t Xma_ReadPending = 0x82E84820;      // (player, stream) how much is pending in the context [hook]
inline constexpr std::uint32_t OperatorNew = 0x82FB7CF8;          // not hooked; used by the ghost context [hook]

// --- Player and bot (eden_player.cpp) ---
inline constexpr std::uint32_t Player_Damage = 0x82D07F00;  // slot 38 of the player vtable; the only one that subtracts health [hook]
inline constexpr std::uint32_t Sight_PixelToRay = 0x82D19760;  // (sight, &ray, &W/2, &H/2, &x, &y) turns the reticle into a ray [hook]
inline constexpr std::uint32_t XamInputGetState_Wrapper = 0x8316E210;  // `mr r5,r4; li r4,1; b XamInputGetState` [hook, XDK]

// --- WMV video (eden_video.cpp) ---
inline constexpr std::uint32_t Video_RequestFrame = 0x82EE47E0;  // asks for the next frame; the first call starts playback [hook]
inline constexpr std::uint32_t SuspendThread = 0x82E7A278;       // [hook, XDK]
inline constexpr std::uint32_t ResumeThread = 0x82E7A138;        // [hook, XDK]
inline constexpr std::uint32_t Video_ReadFile = 0x8292A118;      // the player's file read (ReadFile + OVERLAPPED) [hook]
inline constexpr std::uint32_t Video_SetFlag224 = 0x82EE3780;    // flags of decoder thread 1 [hook]
inline constexpr std::uint32_t Video_SetFlag228 = 0x82EE37E8;    // flags of decoder thread 2 [hook]
inline constexpr std::uint32_t Video_ClearFlag224 = 0x82EE38B8;  // [hook]
inline constexpr std::uint32_t Video_ClearFlag228 = 0x82EE3920;  // [hook]
inline constexpr std::uint32_t Video_SetFlag220 = 0x82EE3718;    // flags of the sample wait (bit 1 = give up) [hook]
inline constexpr std::uint32_t Video_ClearFlag220 = 0x82EE3850;  // [hook]
inline constexpr std::uint32_t Video_CodecVt120 = 0x82ED7D98;    // decoder method vtable+120; fails on the first sample of the black video [hook]
inline constexpr std::uint32_t Video_CachedReader64K = 0x82ED8388;  // the player's 64 KB cached reader [hook]

// --- GPU (eden_gpu.cpp) ---
inline constexpr std::uint32_t GpuWait_Begin = 0x82E5DE48;  // sets up the state of a new wait [hook]
inline constexpr std::uint32_t GpuWait_End = 0x82E5DE78;    // closes the wait [hook]
inline constexpr std::uint32_t GpuWait_Step = 0x82E5DF40;   // one round of the command ring wait (sub_82E58A00) [hook]

// --- Levels and boot (eden_levels.cpp) ---
inline constexpr std::uint32_t StageManager_LoadPendingStage = 0x82D88D60;  // r6 = stage name ("evolution::") [hook, game]
inline constexpr std::uint32_t Advertise_Update = 0x82E01280;  // controller of the warning screens, once per frame [hook, game: "advertise"]

// --- Unidentified ---
// Internal routines of the player's WMV codec. All we know is that the decoder calls them (run 498); the hook logs
// their non-zero return values and nothing else: 0x82EDF0D0, 0x82EDF1E0, 0x82EDF598, 0x82EDEC08, 0x82EDCB48,
// 0x82EDD0C0, 0x82EDD2C0.

}  // namespace eden::fn
