# Quest 3 OpenXR test APK and GTA IV integration

## What this build does

The `Quest 3 OpenXR test APK` workflow builds the MIT-licensed [Quest-OpenXR-Vulkan](https://github.com/danwillm/Quest-OpenXR-Vulkan) community sample in GitHub Actions. It is a small native Android OpenXR + Vulkan scene (a rotating tutorial cube), separate from LibertyRecomp's existing Android application. The workflow adds Quest 3/3S to the sample's legacy device metadata before building.

This is deliberately isolated: it does not replace the existing `:app` module or alter GTA IV's renderer.

## Build it from GitHub (no local PC required)

1. Open the repository's **Actions** tab.
2. Select **Quest 3 OpenXR test APK**.
3. Choose **Run workflow** on branch `quest3-vr-prototype`.
4. Wait for the workflow to finish. A successful run publishes an artifact named `quest3-openxr-vulkan-test`.
5. Download the artifact ZIP and install its APK on the Quest 3 using a trusted sideloading method.

The workflow has not yet been run from this commit. A green Actions result is required before calling the APK build verified.

## On-headset test checklist

- App appears as a VR app and launches in the headset.
- The cube is visible in both eyes with correct stereo depth.
- Moving/rotating the headset updates the view without drift or a frozen frame.
- The sample's OpenXR session resumes after returning from the system menu.
- Check logcat for OpenXR session and Vulkan errors if the app exits or shows a blank view.

The upstream sample is a graphics proof-of-concept. Its README/source must be checked for the exact input actions it exposes; do not assume controller button/pose tests pass merely because the cube renders. Controller tracking/input is a separate acceptance item.

## How this relates to LibertyRecompAndroid

Current Android game path:

- `os/android/app` is the existing Android launcher/game APK module.
- `LibertyActivity` hosts SDL3 and the game's native runtime.
- `os/android/native` builds the Vulkan driver proxy; it is not the game renderer.
- The actual game renderer and SDL/Vulkan presentation live in the native RexGlue/LibertyRecomp code and its dependencies.

The standalone cube sample must pass on a physical Quest 3 before integration begins. Then implement a separate XR presentation layer that owns:

1. Android activity/loader initialization and OpenXR instance/session events.
2. XR frame timing, stereo view location, swapchain acquisition/release, and Vulkan synchronization.
3. A renderer interface that can draw the game scene once per eye using the OpenXR view/projection data.
4. Action-based Touch controller input mapped into a new SDL/game input abstraction.

Do not run a second competing Vulkan device or independent frame loop inside the game process. The long-term integration should share the game's Vulkan device/queue where supported by the selected OpenXR Vulkan extension path, and keep the existing flat-screen mode as a fallback.

## What is not complete yet

- No OpenXR code has been merged into the GTA IV renderer.
- The test workflow has not yet produced an APK.
- Headset/controller tracking has not been verified on physical hardware.
- The current sample workflow builds an upstream sample, not the GTA IV app.
- First-person camera, body/arm rig, VR UI, comfort settings, and performance tuning remain future work.

## License

The referenced sample is MIT-licensed. Its source is fetched at workflow time rather than copied into this repository. Review its license and current upstream state before redistributing a built APK.
