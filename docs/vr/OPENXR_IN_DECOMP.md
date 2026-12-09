# OpenXR integration inside the GTA IV decomp

This branch makes the decomp/game layer the owner of the VR-facing camera and
stereo-frame contract. The Android host remains responsible for OpenXR runtime
and Vulkan object ownership.

## Code added

- `gta4-recomp/src/vr/first_person_camera.*` remains the platform-neutral
  body-anchor/tracking-pose composition layer.
- `gta4-recomp/src/vr/openxr_frame.h` defines the renderer-facing stereo frame:
  predicted display time, independent left/right world poses, independent
  projection matrices, and per-eye dimensions/layers.
- `IsUsableStereoFrame` rejects incomplete or non-finite frame data before
  it reaches game rendering.

The header deliberately has no OpenXR or Vulkan dependency. This keeps the
decomp buildable on non-Android platforms and prevents the game layer from
creating a second Vulkan device or owning the headset session.

## Required next integration steps

1. Android host: create the OpenXR instance/system/session and coordinate
   Android pause/resume with SDL. Prefer runtime-compatible Vulkan creation
   through `XR_KHR_vulkan_enable2`.
2. Runtime frame: call wait/begin, locate both views at predicted display
   time, acquire/wait the runtime swapchain images, then populate
   `StereoFrame` without replacing the per-eye FOV/projection.
3. Renderer: add a scene-render entry point that accepts one `EyeView` and
   renders the same simulation state for both eyes. Submit the acquired images
   through the OpenXR end-frame path; do not send them to the SDL window
   swapchain.
4. Camera: use the existing `first_person_camera` composition with the
   game's measured world-units-per-metre and Niko body anchor.
5. Input: add an OpenXR action-set adapter for Quest Touch controls and route
   supported actions through the existing game input path.
6. Device validation: verify tracking, per-eye images, frame pacing, lifecycle,
   and color on a physical Quest 3.

## Status boundary

This is an in-decomp integration seam, not a completed OpenXR runtime. It does
not create an OpenXR session, acquire swapchain images, render stereo, or
enable playable VR by itself. The existing flat Android presenter remains the
fallback until the runtime and renderer steps above are implemented and tested.
