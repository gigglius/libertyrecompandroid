# Quest 3 OpenXR integration plan

This document records the first integration pass for bringing the Android GTA IV renderer to
Meta Quest 3. The existing Android APK is a conventional landscape SDL application; building it
for ARM64 does not make it an OpenXR application.

## Current architecture found in this fork

- `os/android/app/src/main/AndroidManifest.xml` launches `LauncherActivity` and then
  `LibertyActivity` in the `:game` process. The game activity is an SDL3 Android activity.
- `LibertyRecomp/main.cpp` is the native game entry point. Android reaches it through SDL's
  `SDL_main` entry point.
- `glue/rexglue-sdk-main/src/ui/window_sdl.cpp` creates the SDL window and, on Android, obtains
  its `ANativeWindow` to create an Android Vulkan surface.
- `glue/rexglue-sdk-main/include/rex/ui/vulkan/presenter.h` contains a surface-backed Vulkan
  presenter and a Vulkan swapchain. The current presentation path is tied to the SDL/Android
  window surface.
- `WindowSDL::HandleGamepadEvent` in `window_sdl.cpp` translates SDL gamepad buttons and
  left-stick directions into the existing XInput-style virtual-key events. This gives a
  potential compatibility path for controller buttons and thumbsticks after OpenXR action input
  has been read.

## Test gate: prove the Quest runtime independently

The separate `Quest 3 OpenXR Tracking Test` workflow builds Khronos' `hello_xr` Vulkan sample.
It is intentionally independent of the GTA app. On a Quest headset, it should be used to confirm:

1. The app is launched as an immersive OpenXR activity and the Quest OpenXR runtime is found.
2. The headset's six-degree-of-freedom view poses update while the user moves their head.
3. The left and right controller spaces update when the controllers move.
4. The sample's controller-attached objects follow their respective controllers and controller
   action input is received.

A successful CI build only proves that the sample APK compiles. Runtime tracking still needs to be
checked on a physical Quest 3.

## Renderer integration sequence

### 1. OpenXR session and Android lifecycle

Add OpenXR loader initialization to the Android game process, request the Android and Vulkan
OpenXR extensions, create an OpenXR instance/system/session, and handle session state changes.
Pause/resume and Android surface lifecycle must be coordinated with the existing SDL lifecycle.
Do not start the normal window presenter and an XR presenter as competing owners of the same frame.

### 2. Vulkan ownership and swapchain

The XR runtime must validate and use the exact Vulkan instance/device associated with the
OpenXR session. The Android app now packages Khronos' `openxr_loader_for_android` AAR (loader
1.0.34), and the matching Khronos OpenXR SDK headers are pinned as
`thirdparty/OpenXR-SDK-Source` at `040046ba7934bf01265b6e95b8a2bd674a2f20f9`.

Use `XR_KHR_vulkan_enable2`: its `xrCreateVulkanInstanceKHR` and
`xrCreateVulkanDeviceKHR` callbacks must create the objects ReXGlue owns. The provider's current
extension-list/physical-device-selector seam is insufficient by itself because it calls
`vkCreateInstance` and `vkCreateDevice` directly. Extend the provider with creation callbacks that
wrap the OpenXR enable2 functions, then select the runtime-compatible physical device using
`xrGetVulkanGraphicsDevice2KHR`. Do not silently fall back to a separately created Vulkan device.

Create OpenXR eye swapchains from the runtime's recommended view configuration. Each frame must
follow the OpenXR wait/begin/acquire/wait/render/release/end sequence, using the predicted display
time and per-eye `XrView` pose/FOV. The current `VkSurfaceKHR`/window swapchain cannot simply be
passed to OpenXR; OpenXR swapchain images are acquired from the XR runtime.

### 3. First visible renderer milestone

Start with a low-risk compositor milestone: render the existing GTA frame to an off-screen Vulkan
image, then submit that image to both OpenXR eye views as a correctly positioned virtual screen.
This proves the GTA renderer can feed the headset compositor without pretending that the game
camera is already stereoscopic.

After that is stable, move the GTA camera/projection path to render separately for each eye using
the OpenXR view pose and FOV. This is the step that produces world-locked stereo rather than a
flat duplicated image. Keep the game's existing render resolution and GPU budget in mind; Quest
needs a stable frame cadence.

### 4. Controller input bridge

Use OpenXR action sets and the Touch controller interaction profile. Read the left/right stick,
buttons, trigger/grip state, and controller poses once per predicted XR frame. Feed the supported
gameplay controls into SDL's virtual gamepad/input path so the existing XInput mapping can be
reused where appropriate. Keep tracked controller poses as a separate XR data stream for VR hands
and interaction rays; a button press alone is not a tracked hand pose.

Initial controller testing should cover menu navigation, movement, camera direction, and ordinary
context interactions. Do not map every gamepad input to an in-world action until the renderer and
tracking path are stable.

## Port code added

The game target now compiles a platform-neutral VR frame bridge:
- `src/gta4_vr_port_bridge.h/.cpp` defines the per-frame contract for two independent
  OpenXR eye poses/FOVs, left/right aim and grip poses, Touch-style analog/button state,
  predicted display time, focus/session state, and optional floor-space height.
- The producer publishes a complete snapshot under a mutex; consumers receive a consistent
  copy. Invalid poses, non-finite values, out-of-range controls, and non-monotonic frame
  sequence numbers are rejected.
- Session shutdown/loss can invalidate the snapshot so gameplay cannot reuse stale tracking.

This is the first portable portion of the PC mod integrated into the actual GTA IV title
build. It is deliberately independent of OpenXR headers and Windows/D3D types, so the Android
target can compile it. It does not create an OpenXR session, populate snapshots, alter the
camera, or render stereo yet.

## Android loader package and provider factory call site

The Android app module now declares
`org.khronos.openxr:openxr_loader_for_android:1.0.34`, so the Khronos loader AAR is included
in APK native-library packaging. The Khronos SDK headers are pinned as a source submodule and
added to the Android GTA target's include path; Android native code also links `dl` for runtime
loader resolution.

The actual provider factory call site is
`rex::graphics::vulkan::VulkanGraphicsSystem::CreateProvider` in
`src/graphics/vulkan/graphics_system.cpp`. It currently calls
`VulkanProvider::Create(true, with_presentation)`. This is the integration point that must be
changed to consume Android XR bootstrap state and call
`VulkanProvider::CreateWithRuntimeRequirements(...)`; the Android loader package alone does
not initialize OpenXR and this call site has not been switched yet.

## ReXGlue Vulkan runtime hand-off seam

The Vulkan provider now exposes `VulkanRuntimeRequirements` and
`VulkanProvider::CreateWithRuntimeRequirements(...)`. A platform XR bootstrap can supply:
- the runtime-required Vulkan instance extension names;
- the runtime-required Vulkan device extension names; and
- a physical-device selector callback, invoked after ReXGlue creates its Vulkan instance and
  enumerates devices. The callback must return the exact physical device selected by OpenXR,
  or `VK_NULL_HANDLE`; ReXGlue rejects a different or unavailable device.

The required extension lists are checked against the implementation's advertised extensions
and enabled during ReXGlue's normal instance/device creation. The runtime's minimum/maximum
Vulkan API version is also passed through; the instance create info uses the negotiated version,
and physical-device capabilities are clamped to it. The old `Create(...)` entry point delegates
with an empty requirements object, preserving non-XR startup. The OpenXR callback path is
strict: it will not silently fall back to a different GPU.

This is an integration seam, not an OpenXR implementation. No Android code currently calls
`CreateWithRuntimeRequirements`. The next XR bootstrap must initialize the Khronos Android
loader, create the OpenXR instance/system, query Vulkan requirements and required extension
strings, then invoke the provider with the extension lists and a selector that calls
`xrGetVulkanGraphicsDeviceKHR` for the already-created Vulkan instance. It must also ensure
the chosen Vulkan API version is within the runtime's reported min/max range before device
creation. The XR session binding must use ReXGlue's exact instance/device/graphics queue. The selected
graphics queue is exposed through `queue_family_graphics_compute()` and `AcquireQueue(family, 0)`;
the returned acquisition holds ReXGlue's queue mutex. OpenXR calls that may touch that queue
must use the same external synchronization discipline.

## Current status

- Android ARM64 APK workflow: added; build result pending.
- Khronos OpenXR Vulkan test APK workflow: added; build result pending.
- Quest 3 runtime/head/controller tracking: not yet verified on hardware.
- Platform-neutral GTA4VR frame/action bridge: added to the GTA IV title target; Android build not yet run.
- ReXGlue runtime Vulkan extension/device-selection seam: added; not yet called by Android XR bootstrap.
- `XR_KHR_vulkan_enable2` runtime-owned Vulkan instance/device creation callbacks: not implemented.
- Khronos Android OpenXR loader AAR and pinned SDK headers: added to the Android package/source setup.
- Native Android loader initialization, OpenXR instance/system and Vulkan requirements negotiation: not implemented.
- OpenXR session inside the GTA app: not implemented.
- OpenXR eye swapchains connected to the GTA renderer: not implemented.
- Stereo GTA camera rendering: not implemented.

The separate OpenXR test app is a diagnostic gate, not the GTA IV VR port itself.

## Android OpenXR loader bootstrap (2026-12-12)

The Khronos Android loader AAR and pinned OpenXR headers are now included in the Android build. `LibertyActivity.loadLibraries()` calls the native bootstrap only after SDL has loaded `libmain.so`. The bootstrap loads `libopenxr_loader.so`, resolves `xrInitializeLoaderKHR` through `xrGetInstanceProcAddr(XR_NULL_HANDLE, ...)`, and initializes it with the JavaVM and a retained Activity context. Loader failure is logged and leaves the existing flat Android Vulkan path available.

This is only loader initialization. It does not create `XrInstance`/`XrSystemId`, enable `XR_KHR_vulkan_enable2`, create Vulkan objects through the OpenXR runtime, or create a session. The next provider change must add runtime-owned `xrCreateVulkanInstanceKHR` and `xrCreateVulkanDeviceKHR` callbacks; extension-name validation plus a physical-device selector alone is insufficient for the enable2 creation path. The native bootstrap has not yet been built with the Android NDK or run on Quest 3.

## OpenXR-owned Vulkan creation hand-off (2026-12-12)

The ReXGlue Vulkan provider now accepts runtime creation callbacks for both `VkInstance` and `VkDevice`. These callbacks are passed through the Vulkan instance/device builders and invoked in place of direct `vkCreateInstance` / `vkCreateDevice`, allowing an Android OpenXR bootstrap to call `xrCreateVulkanInstanceKHR` and `xrCreateVulkanDeviceKHR` from `XR_KHR_vulkan_enable2`. Existing loader dispatch and ReXGlue Vulkan object ownership remain in place.

The runtime requirements can be published and retrieved through a mutex-protected provider hand-off. `VulkanGraphicsSystem::CreateProvider` now selects `CreateWithRuntimeRequirements` when those requirements have been published; otherwise it retains the existing ordinary Vulkan presenter path.

**Not yet complete:** the current Android bootstrap still only calls `xrInitializeLoaderKHR`. It does not yet create an `XrInstance`/`XrSystemId`, resolve the enable2 functions, query runtime extension strings/API bounds, construct the callbacks, or publish runtime requirements. Thus the graphics factory's XR branch is wired but not yet activated at runtime. No Android build or Quest 3 test has validated these changes.


## Android runtime-requirements publication (2026-12-12)

The Android bootstrap now attempts the complete pre-provider OpenXR setup after loader initialization:

- Enumerates runtime instance extensions and requires both `XR_KHR_android_create_instance` and `XR_KHR_vulkan_enable2`.
- Creates the OpenXR instance with the retained JavaVM/Activity Android create-info chain, then requests the HMD system.
- Resolves the enable2 Vulkan commands through `xrGetInstanceProcAddr` and queries the runtime's Vulkan API version bounds.
- Converts the OpenXR version encoding into Vulkan's API-version encoding; the two encodings are not interchangeable.
- Publishes Vulkan instance/device creation callbacks that call `xrCreateVulkanInstanceKHR` and `xrCreateVulkanDeviceKHR`, plus a strict physical-device selector using `xrGetVulkanGraphicsDevice2KHR`.
- Uses the enable2 creation wrappers to merge runtime-required Vulkan extensions. It deliberately does not call the legacy `xrGetVulkanInstanceExtensionsKHR` / `xrGetVulkanDeviceExtensionsKHR` commands, which belong to `XR_KHR_vulkan_enable`, not the enable2-only path.
- If any XR bootstrap step fails, it clears the provider hand-off and leaves ordinary Android Vulkan presentation selected.

The graphics factory now has a real publication source for its conditional XR branch. This is still only the instance/system and Vulkan-provider negotiation stage: it does **not** create the OpenXR session, swapchains, frame loop, or per-eye GTA IV rendering. The new native source has not yet passed an Android NDK build or a Quest 3 runtime test, so compile/runtime correctness remains unverified.

## Vulkan2 graphics binding and initial OpenXR session (2026-12-12)

After the XR-aware provider successfully creates the Vulkan instance and device through the runtime callbacks, `VulkanGraphicsSystem::CreateProvider` now calls the Android session hook. The hook validates the provider's handles and selected graphics queue, then chains an `XrGraphicsBindingVulkan2KHR` into `XrSessionCreateInfo` and calls the resolved `xrCreateSession` for the HMD system. It uses the same instance, physical device, device, graphics queue-family index, and queue index 0 created/selected by ReXGlue. The session handle is retained with the OpenXR runtime state.

If the runtime-owned Vulkan provider cannot be created, the graphics factory retries the ordinary Vulkan provider. If session creation fails, the created Vulkan provider remains available for the existing Android presentation fallback. The hook is Android-only.

**Still not implemented:** Android activity/session READY/FOCUSED event handling, `xrBeginSession`, view configuration, swapchains, wait/begin/locate/acquire/render/release/end frame loop, and GTA IV per-eye rendering. Queue external synchronization for frame/swapchain calls must be implemented before those calls are introduced. No Android NDK build or Quest 3 runtime validation has been run for this change.

## Android lifecycle, READY session start, and stereo swapchains (2026-12-12)

The Android activity now forwards `onResume` / `onPause` to the native OpenXR runtime. A dedicated OpenXR event worker polls `xrPollEvent`, tracks `XrSessionState`, and calls `xrBeginSession` only when the runtime has reported `XR_SESSION_STATE_READY` and Android is resumed. On Android pause it requests session exit once; on `STOPPING` it calls `xrEndSession`. EXITING and LOSS_PENDING terminate the event worker.

When the runtime reports READY, before calling begin, the worker queries the primary stereo view configuration and creates **two independent swapchains**, one per eye, using each eye's recommended width, height, and sample count. Partial creation is retained safely so a failed second-eye setup can retry without replacing the first eye's live handle. It chooses a supported RGBA/BGRA sRGB format where available, with UNORM fallbacks, and enumerates the runtime-owned Vulkan images for each swapchain. No mono image is copied between eyes.

Queue synchronization: the OpenXR lifecycle worker does not submit Vulkan work. ReXGlue already provides `VulkanDevice::AcquireQueue(queue_family, queue_index)`, whose RAII acquisition locks the exact per-queue recursive mutex used by the renderer. The future XR frame renderer must hold that guard around every host `vkQueue*` call on the shared graphics queue; no separate XR-only mutex is introduced.

**Still outstanding:** `xrWaitFrame` / `xrBeginFrame` / `xrLocateViews`, per-eye image acquire/wait/release, Vulkan command recording/submission under the shared queue guard, `xrEndFrame`, and GTA IV camera/projection injection plus independent scene rendering. Android NDK compilation and Quest 3 runtime behavior remain unverified.
