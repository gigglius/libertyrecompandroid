# GTA IV Quest 3 VR port — GTA4VR source integration

This branch vendors the upstream GTA4VR project as a pinned Git submodule at `thirdparty/GTA4VR`.

- Upstream: https://github.com/bordplate/GTA4VR
- Pinned upstream commit: `6baed009e79949898c7ce753f6c6b93f365289ce`
- Purpose: preserve the full PC mod source, documentation, controller profiles, weapon/vehicle configuration, and implementation history in the Quest port workspace while the Android-native backend is adapted.
- License: upstream project code is GPL-3.0; retain its license and third-party notices when porting or redistributing code.

## Porting boundary

The upstream implementation is not directly Android-buildable as-is. Its OpenXR module currently includes Win32, D3D11/DXGI, Windows COM, and a DXVK Vulkan bridge. Its documented Vulkan path obtains Vulkan objects through DXVK on Windows. The Quest port must replace those platform-specific boundaries with Android OpenXR loader/session handling and the existing native Vulkan device/queue/swapchain provider in this decompilation.

Do not compile the Windows module into the Android target unchanged. Port in layers while preserving the existing non-VR Android path:

1. Android OpenXR bootstrap, instance/system/session, Quest Vulkan binding and lifecycle.
2. Eye view location, per-eye swapchains, frame timing, image acquire/wait/release, queue synchronization and submission.
3. Port camera/view generation and first-person body logic to the decomp's camera and guest-render interfaces.
4. Port controller actions and pose calibration to Quest Touch using the upstream interaction profiles and action map.
5. Port hands/IK, weapon handling/reload, vehicle interactions, and VR HUD after the first stereo scene is validated.

## Initial source map

- `thirdparty/GTA4VR/source/openxrvr.ixx`: OpenXR session, eye views, swapchains, input actions and lifecycle. Windows graphics/loader dependencies need replacement.
- `thirdparty/GTA4VR/source/vrstereo.ixx`: stereo render-target routing and per-eye render logic. D3D9 resources and hooks need adaptation to the decomp's Vulkan renderer.
- `thirdparty/GTA4VR/source/vrcamera.ixx`: camera generation, first-person/room-scale body and head-relative movement. GTA IV addresses and D3D-era hook mechanisms cannot be assumed valid in the static recompilation.
- `thirdparty/GTA4VR/source/vrhands.ixx` and related modules: tracked hands, calibration and gameplay interactions.
- `thirdparty/GTA4VR/docs/openxr-lifecycle.md`, `docs/openxr-graphics-bridge.md`, and `docs/vulkan-openxr-feasibility.md`: useful engineering records, including known synchronization and device-ownership failure modes.

## Validation status

This commit only pins and documents the source integration. It does not claim Android OpenXR, stereo rendering, controller input, or a Quest APK has been implemented or tested.
