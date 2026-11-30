# GTA IV Quest 3 first-person camera implementation

## Scope of this change

This change adds a small, platform-independent camera-pose composition layer for the
first-person VR path. It is intentionally isolated from the Android APK build and
does not yet claim to provide a working OpenXR camera or a playable VR mode.

The active Android baseline build remains on `fix/android-timer-thread`; this work
is on a separate feature branch so it cannot change or restart that build.

## Camera contract

- Niko's game-world body anchor is the parent pose.
- The body orientation supplied to this layer must contain yaw only. Head pitch,
  yaw, and roll come from the tracked headset pose and remain independent of body
  orientation.
- The tracking-origin pose represents calibration/recenter offset and eye height
  relative to Niko's body anchor.
- OpenXR's located headset or eye pose is supplied in metres.
- `worldUnitsPerMeter` converts physical tracking-space metres into game-world
  units. This value must be measured/validated against the game's actual world
  scale; it is not guessed here.
- Each eye uses its own OpenXR located pose. The layer does not invent IPD or
  replace the OpenXR projection matrices.

## Implemented in this branch

`gta4-recomp/src/vr/first_person_camera.h` provides:
- normalized quaternion composition and vector rotation;
- local-pose composition;
- body-anchor + tracking-origin + tracked-pose conversion into game world space;
- stereo eye-pose conversion using the two poses supplied by OpenXR;
- safe fallback to the body anchor for invalid world-scale input.

Unit tests cover body/head orientation separation, physical-to-game scale,
stereo eye separation, invalid scale, and degenerate quaternion handling.

## Remaining integration work

This is the camera math foundation, not the full VR camera integration. The
following must be implemented and tested before this can be called a working
first-person VR camera:

1. Add Android OpenXR loader/instance/session lifecycle to the existing
   `LibertyActivity`/SDL host without starting a competing Vulkan device or
   frame loop.
2. Obtain predicted headset and per-eye poses from `xrLocateViews` each frame.
3. Establish Niko's body-world anchor and calibrate eye height and game-units-per-metre.
4. Feed the two world-space eye poses and OpenXR per-eye projections into the
   existing Vulkan renderer. This requires a renderer integration point that
   can draw the game scene once per eye.
5. Verify Vulkan/OpenXR swapchain synchronization, Android pause/resume, and
   headset session loss/re-entry on a physical Quest 3.
6. Add first-person character visibility rules (hide the head from the camera,
   preserve shadows/body interactions), arms/weapons, vehicle seat anchors, and
   comfort settings.
7. Keep flat Android presentation as a fallback until stereo rendering passes
   on-device acceptance tests.

No game guest camera addresses or guessed structure offsets are introduced by
this module. No copyrighted game assets are added.
