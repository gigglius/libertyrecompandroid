# Quest 3 VR Prototype Plan

## Goal

Investigate a standalone Meta Quest 3 VR mode for LibertyRecompAndroid. The first milestone is a small, independently testable OpenXR scene on Quest 3; this is not yet a playable GTA IV VR build.

## Current baseline

- Android ARM64 application with SDL3 activity and Vulkan renderer.
- Existing game presentation is a conventional flat Android surface.
- Existing input is SDL touch/gamepad input.
- No OpenXR integration was found in the repository search or current platform notes.
- The Android build instructions currently describe a Windows/Git Bash build environment and require platform-specific setup.

## Milestones

### 0. Verify the baseline

- Confirm the exact branch/revision and Android Gradle project layout.
- Identify the SDL3 version and Android activity lifecycle hooks.
- Record Quest 3 GPU/runtime capabilities and current Vulkan requirements.
- Build and launch the unmodified APK before changing rendering or input.

### 1. OpenXR proof of concept

- Add an isolated Android OpenXR bootstrap behind a build option.
- Request the Android OpenXR loader/runtime and create an OpenXR instance and session.
- Enumerate stereo view configuration and swapchain formats.
- Render a simple test scene to both eye views.
- Handle pause/resume, session loss, and headset focus changes cleanly.

Acceptance: a stable stereo test scene runs on Quest 3 and exits/re-enters without leaving the app in a broken state.

### 2. VR input and player rig

- Map Quest Touch controller poses and buttons to a dedicated VR input abstraction.
- Add controller-ray interaction for simple menus.
- Add a first-person camera driven by the headset's 6DOF pose.
- Prototype tracked upper-body/arm pose from controller positions.
- Use animation/inference for legs; do not assume leg tracking hardware.

Acceptance: headset movement updates the stereo camera and both controllers are tracked in the test scene.

### 3. Game integration investigation

- Keep the existing flat renderer path available as a fallback.
- Determine whether the current Vulkan presenter can expose per-eye render targets without disrupting the renderer's assumptions.
- Prototype a VR composition path separately before attempting to adapt GTA IV's full render pipeline.
- Measure CPU/GPU frame time and thermal behavior on Quest 3 before adding game content.

### 4. GTA IV integration

- Investigate camera, UI, cutscene, vehicle, and post-processing assumptions.
- Prototype first-person camera placement and comfort options.
- Add VR-specific UI placement and controller bindings only after the test scene is stable.

## Architecture principles

- Keep OpenXR code isolated from the game recompilation/runtime.
- Keep the existing non-VR Android mode working.
- Avoid changing the game's core simulation until the OpenXR test scene is validated.
- Treat Vulkan/OpenXR interoperability and Quest runtime behavior as items to verify on-device, not assumptions.
- Do not include copyrighted game assets in the repository; use assets from a user's legitimate copy where legally permitted.

## Current status

Planning and repository reconnaissance only. No OpenXR code or APK has been built or tested yet.
