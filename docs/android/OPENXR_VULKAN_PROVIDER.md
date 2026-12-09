# OpenXR Vulkan provider integration

This change adds the Vulkan-provider seam needed by an Android OpenXR host using
`XR_KHR_vulkan_enable`. It does not create an OpenXR instance/session or claim
that the game is already rendering in stereo.

## Vulkan creation order

1. The Android host creates the OpenXR instance and selects the HMD system.
2. It queries `xrGetVulkanInstanceExtensionsKHR` and
   `xrGetVulkanDeviceExtensionsKHR` for that system.
3. It calls `VulkanProvider::Create` with those extension-name lists and a
   physical-device selector callback.
4. The provider creates its Vulkan instance with every OpenXR-required
   instance extension enabled. Missing required extensions fail initialization
   rather than being silently ignored.
5. After instance creation, the selector callback calls
   `xrGetVulkanGraphicsDeviceKHR` with the same OpenXR instance/system and the
   newly created `VkInstance`. The provider verifies that the returned
   `VkPhysicalDevice` belongs to that instance and creates the logical device
   on that exact device.
6. The host creates the OpenXR session using the provider's Vulkan handles.

The ordinary `VulkanProvider::Create` call remains source-compatible: all new
arguments are optional, and the existing Android window-surface provider path
continues to use normal physical-device selection.

## Provider call shape

The Android XR adapter is expected to pass the extension lists obtained from
the runtime and a selector that wraps `xrGetVulkanGraphicsDeviceKHR`:

```cpp
auto provider = rex::ui::vulkan::VulkanProvider::Create(
    /*with_gpu_emulation=*/false,
    /*with_presentation=*/true,  // Keep Android VulkanPresenter available as fallback.
    /*with_native_shader_support=*/true,
    /*with_dynamic_rendering=*/true,
    openxr_instance_extensions,
    openxr_device_extensions,
    [&](VkInstance vk_instance) {
      VkPhysicalDevice physical_device = VK_NULL_HANDLE;
      const XrResult result = xrGetVulkanGraphicsDeviceKHR(
          xr_instance, xr_system_id, vk_instance, &physical_device);
      return XR_SUCCEEDED(result) ? physical_device : VK_NULL_HANDLE;
    });
```

The callback must use the same `XrInstance` and `XrSystemId` whose extension
lists were queried. The selected physical device is mandatory; there is no
fallback to a different GPU because that would violate the OpenXR runtime's
graphics-device compatibility requirement.

## Stereo renderer boundary

This provider change solves Vulkan instance/device compatibility only. The
current native renderer still has a single-output frame contract:
`Gta4NativeGraphicsSystem::RecordNativeFrame` receives one
`VkImage presenter_image` and one `VkImageView presenter_view`, and
`ClearGuestOutput` calls it once for each submitted frame using the current
presenter image. There is currently no per-eye view/projection parameter or
runtime-owned eye target in that call path.

Therefore, simply invoking the current recorder twice would duplicate the
same camera and would not produce correct stereoscopy. The renderer work must
first add an explicit per-eye scene-pass input and identify the GTA IV camera
view/projection data in the guest render state; eye transforms must be applied
at a verified matrix boundary, not guessed from arbitrary vertex constants.

The next renderer change must use the same `VkDevice` and graphics queue to
render the GTA IV scene into the two OpenXR swapchain image views. It must:

- locate left and right views at the frame's predicted display time;
- preserve each eye's runtime-provided pose and asymmetric FOV projection;
- render the same simulation snapshot once per eye, with a distinct view
  transform and per-eye target;
- perform explicit image-layout and queue synchronization before releasing
  each image to OpenXR;
- submit the two projection layers with `xrEndFrame`.

The current Android `VulkanPresenter` remains the non-XR fallback. It is not
used to present OpenXR swapchain images. A mono image copied into both eyes is
not accepted as stereo rendering.

## Validation status

Source changes only. A fresh Android ARM64 build has not been run because
GitHub Actions is disabled for this repository. No Quest 3 runtime test has
been performed. The XR session and per-eye GTA IV scene-render integration
remain outstanding.
