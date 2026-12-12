// Android OpenXR bootstrap and XR_KHR_vulkan_enable2 hand-off.
// The SDL/Vulkan window path remains the fallback when any XR step fails.
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <jni.h>
#include <dlfcn.h>
#include <android/log.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstdio>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include <rex/ui/vulkan/provider.h>

namespace {
constexpr const char* kTag = "LibertyOpenXR";
constexpr const char* kAndroidExtension = XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME;
constexpr const char* kVulkanExtension = XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME;

struct OpenXRRuntime {
  XrInstance instance = XR_NULL_HANDLE;
  XrSystemId system_id = XR_NULL_SYSTEM_ID;
  XrSession session = XR_NULL_HANDLE;
  PFN_xrCreateSession create_session = nullptr;
  PFN_xrPollEvent poll_event = nullptr;
  PFN_xrBeginSession begin_session = nullptr;
  PFN_xrEndSession end_session = nullptr;
  PFN_xrRequestExitSession request_exit_session = nullptr;
  PFN_xrEnumerateViewConfigurationViews enumerate_views = nullptr;
  PFN_xrEnumerateSwapchainFormats enumerate_swapchain_formats = nullptr;
  PFN_xrCreateSwapchain create_swapchain = nullptr;
  PFN_xrEnumerateSwapchainImages enumerate_swapchain_images = nullptr;
  std::atomic<bool> android_resumed{false};
  std::atomic<bool> session_running{false};
  std::atomic<bool> session_ready{false};
  std::atomic<bool> exit_requested{false};
  struct EyeSwapchain {
    XrSwapchain handle = XR_NULL_HANDLE;
    int64_t format = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<XrSwapchainImageVulkan2KHR> images;
  };
  std::array<EyeSwapchain, 2> eyes;
  PFN_xrGetVulkanGraphicsRequirements2KHR get_graphics_requirements = nullptr;
  PFN_xrGetVulkanGraphicsDevice2KHR get_graphics_device = nullptr;
  PFN_xrCreateVulkanInstanceKHR create_vulkan_instance = nullptr;
  PFN_xrCreateVulkanDeviceKHR create_vulkan_device = nullptr;
  PFN_vkGetInstanceProcAddr vk_get_instance_proc_addr = nullptr;
};

std::mutex g_mutex;
void* g_loader_library = nullptr;
void* g_vulkan_library = nullptr;
JavaVM* g_vm = nullptr;
jobject g_android_context = nullptr;
bool g_initialized = false;
std::shared_ptr<OpenXRRuntime> g_runtime;

void LogXrError(const char* operation, XrResult result) {
  __android_log_print(ANDROID_LOG_ERROR, kTag, "%s failed (OpenXR result %d)", operation, result);
}

bool HasExtension(const std::vector<XrExtensionProperties>& extensions, const char* name) {
  return std::any_of(extensions.begin(), extensions.end(), [name](const auto& extension) {
    return std::string(extension.extensionName) == name;
  });
}

std::vector<std::string> SplitExtensions(const std::string& text) {
  std::istringstream stream(text);
  std::vector<std::string> result;
  std::string item;
  while (stream >> item) result.push_back(item);
  return result;
}

uint32_t ToVulkanApiVersion(XrVersion version) {
  return VK_MAKE_API_VERSION(0, XR_VERSION_MAJOR(version), XR_VERSION_MINOR(version),
                             XR_VERSION_PATCH(version));
}

bool PublishRuntimeRequirements(const std::shared_ptr<OpenXRRuntime>& runtime) {
  XrGraphicsRequirementsVulkan2KHR graphics_requirements{
      XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
  XrResult xr_result = runtime->get_graphics_requirements(runtime->instance, runtime->system_id,
                                                           &graphics_requirements);
  if (XR_FAILED(xr_result)) {
    LogXrError("xrGetVulkanGraphicsRequirements2KHR", xr_result);
    return false;
  }

  auto requirements = rex::ui::vulkan::VulkanRuntimeRequirements{};
  // XR_KHR_vulkan_enable2's creation wrappers merge runtime-required extensions
  // into these application create infos; the legacy enable extension's string
  // query commands are intentionally not used here.
  requirements.min_api_version = ToVulkanApiVersion(graphics_requirements.minApiVersionSupported);
  requirements.max_api_version = ToVulkanApiVersion(graphics_requirements.maxApiVersionSupported);
  requirements.select_physical_device = [runtime](VkInstance vk_instance,
      const std::vector<VkPhysicalDevice>&) -> VkPhysicalDevice {
    XrVulkanGraphicsDeviceGetInfoKHR info{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
    info.systemId = runtime->system_id;
    info.vulkanInstance = vk_instance;
    VkPhysicalDevice selected = VK_NULL_HANDLE;
    const XrResult result = runtime->get_graphics_device(runtime->instance, &info, &selected);
    if (XR_FAILED(result)) {
      LogXrError("xrGetVulkanGraphicsDevice2KHR", result);
      return VK_NULL_HANDLE;
    }
    return selected;
  };
  requirements.create_instance = [runtime](const VkInstanceCreateInfo& create_info,
      VkInstance* instance_out) -> VkResult {
    XrVulkanInstanceCreateInfoKHR info{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
    info.systemId = runtime->system_id;
    info.pfnGetInstanceProcAddr = runtime->vk_get_instance_proc_addr;
    info.vulkanCreateInfo = &create_info;
    VkResult vk_result = VK_ERROR_INITIALIZATION_FAILED;
    const XrResult result = runtime->create_vulkan_instance(runtime->instance, &info,
                                                            instance_out, &vk_result);
    return XR_SUCCEEDED(result) ? vk_result : VK_ERROR_INITIALIZATION_FAILED;
  };
  requirements.create_device = [runtime](VkPhysicalDevice physical_device,
      const VkDeviceCreateInfo& create_info, VkDevice* device_out) -> VkResult {
    XrVulkanDeviceCreateInfoKHR info{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
    info.systemId = runtime->system_id;
    info.pfnGetInstanceProcAddr = runtime->vk_get_instance_proc_addr;
    info.vulkanPhysicalDevice = physical_device;
    info.vulkanCreateInfo = &create_info;
    VkResult vk_result = VK_ERROR_INITIALIZATION_FAILED;
    const XrResult result = runtime->create_vulkan_device(runtime->instance, &info,
                                                          device_out, &vk_result);
    return XR_SUCCEEDED(result) ? vk_result : VK_ERROR_INITIALIZATION_FAILED;
  };

  rex::ui::vulkan::VulkanProvider::SetRuntimeRequirements(requirements);
  __android_log_print(ANDROID_LOG_INFO, kTag,
      "Published OpenXR Vulkan requirements (API %u.%u through %u.%u; enable2 callbacks active)",
      XR_VERSION_MAJOR(graphics_requirements.minApiVersionSupported),
      XR_VERSION_MINOR(graphics_requirements.minApiVersionSupported),
      XR_VERSION_MAJOR(graphics_requirements.maxApiVersionSupported),
      XR_VERSION_MINOR(graphics_requirements.maxApiVersionSupported));
  return true;
}

bool CreateOpenXRRuntime() {
  auto get_instance_proc_addr = reinterpret_cast<PFN_xrGetInstanceProcAddr>(
      dlsym(g_loader_library, "xrGetInstanceProcAddr"));
  if (!get_instance_proc_addr) return false;

  PFN_xrEnumerateInstanceExtensionProperties enumerate_extensions = nullptr;
  PFN_xrCreateInstance create_instance = nullptr;
  XrResult result = get_instance_proc_addr(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties",
      reinterpret_cast<PFN_xrVoidFunction*>(&enumerate_extensions));
  if (XR_FAILED(result) || !enumerate_extensions) return false;
  result = get_instance_proc_addr(XR_NULL_HANDLE, "xrCreateInstance",
      reinterpret_cast<PFN_xrVoidFunction*>(&create_instance));
  if (XR_FAILED(result) || !create_instance) return false;

  uint32_t extension_count = 0;
  result = enumerate_extensions(nullptr, 0, &extension_count, nullptr);
  if (XR_FAILED(result) || extension_count == 0) return false;
  std::vector<XrExtensionProperties> extensions(extension_count);
  for (auto& extension : extensions) extension.type = XR_TYPE_EXTENSION_PROPERTIES;
  result = enumerate_extensions(nullptr, extension_count, &extension_count, extensions.data());
  if (XR_FAILED(result) || !HasExtension(extensions, kAndroidExtension) ||
      !HasExtension(extensions, kVulkanExtension)) {
    __android_log_print(ANDROID_LOG_WARN, kTag,
        "OpenXR runtime lacks XR_KHR_android_create_instance or XR_KHR_vulkan_enable2");
    return false;
  }

  auto runtime = std::make_shared<OpenXRRuntime>();
  XrInstanceCreateInfoAndroidKHR android_info{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
  android_info.applicationVM = g_vm;
  android_info.applicationActivity = g_android_context;
  const char* enabled_extensions[] = {kAndroidExtension, kVulkanExtension};
  XrInstanceCreateInfo instance_info{XR_TYPE_INSTANCE_CREATE_INFO};
  instance_info.next = &android_info;
  instance_info.applicationInfo.applicationName[0] = 'L';
  std::snprintf(instance_info.applicationInfo.applicationName,
      XR_MAX_APPLICATION_NAME_SIZE, "%s", "Liberty GTA IV");
  instance_info.applicationInfo.applicationVersion = 1;
  std::snprintf(instance_info.applicationInfo.engineName,
      XR_MAX_ENGINE_NAME_SIZE, "%s", "ReXGlue");
  instance_info.applicationInfo.engineVersion = 1;
  instance_info.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;
  instance_info.enabledExtensionCount = 2;
  instance_info.enabledExtensionNames = enabled_extensions;
  result = create_instance(&instance_info, &runtime->instance);
  if (XR_FAILED(result)) {
    LogXrError("xrCreateInstance", result);
    return false;
  }

  PFN_xrGetInstanceProcAddr get_proc = get_instance_proc_addr;
  PFN_xrGetSystem get_system = nullptr;
  result = get_proc(runtime->instance, "xrCreateSession",
      reinterpret_cast<PFN_xrVoidFunction*>(&runtime->create_session));
  if (XR_FAILED(result) || !runtime->create_session) { LogXrError("resolve xrCreateSession", result); return false; }
  result = get_proc(runtime->instance, "xrPollEvent", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->poll_event));
  if (XR_FAILED(result) || !runtime->poll_event) { LogXrError("resolve xrPollEvent", result); return false; }
  result = get_proc(runtime->instance, "xrBeginSession", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->begin_session));
  if (XR_FAILED(result) || !runtime->begin_session) { LogXrError("resolve xrBeginSession", result); return false; }
  result = get_proc(runtime->instance, "xrEndSession", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->end_session));
  if (XR_FAILED(result) || !runtime->end_session) { LogXrError("resolve xrEndSession", result); return false; }
  result = get_proc(runtime->instance, "xrRequestExitSession", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->request_exit_session));
  if (XR_FAILED(result) || !runtime->request_exit_session) { LogXrError("resolve xrRequestExitSession", result); return false; }
  result = get_proc(runtime->instance, "xrEnumerateViewConfigurationViews", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->enumerate_views));
  if (XR_FAILED(result) || !runtime->enumerate_views) { LogXrError("resolve xrEnumerateViewConfigurationViews", result); return false; }
  result = get_proc(runtime->instance, "xrEnumerateSwapchainFormats", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->enumerate_swapchain_formats));
  if (XR_FAILED(result) || !runtime->enumerate_swapchain_formats) { LogXrError("resolve xrEnumerateSwapchainFormats", result); return false; }
  result = get_proc(runtime->instance, "xrCreateSwapchain", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->create_swapchain));
  if (XR_FAILED(result) || !runtime->create_swapchain) { LogXrError("resolve xrCreateSwapchain", result); return false; }
  result = get_proc(runtime->instance, "xrEnumerateSwapchainImages", reinterpret_cast<PFN_xrVoidFunction*>(&runtime->enumerate_swapchain_images));
  if (XR_FAILED(result) || !runtime->enumerate_swapchain_images) { LogXrError("resolve xrEnumerateSwapchainImages", result); return false; }
  result = get_proc(runtime->instance, "xrGetSystem",
      reinterpret_cast<PFN_xrVoidFunction*>(&get_system));
  if (XR_FAILED(result) || !get_system) { LogXrError("resolve xrGetSystem", result); return false; }
  result = get_proc(runtime->instance, "xrGetVulkanGraphicsRequirements2KHR",
      reinterpret_cast<PFN_xrVoidFunction*>(&runtime->get_graphics_requirements));
  if (XR_FAILED(result) || !runtime->get_graphics_requirements) {
    LogXrError("resolve xrGetVulkanGraphicsRequirements2KHR", result);
    return false;
  }
  result = get_proc(runtime->instance, "xrGetVulkanGraphicsDevice2KHR",
      reinterpret_cast<PFN_xrVoidFunction*>(&runtime->get_graphics_device));
  if (XR_FAILED(result) || !runtime->get_graphics_device) {
    LogXrError("resolve xrGetVulkanGraphicsDevice2KHR", result);
    return false;
  }
  result = get_proc(runtime->instance, "xrCreateVulkanInstanceKHR",
      reinterpret_cast<PFN_xrVoidFunction*>(&runtime->create_vulkan_instance));
  if (XR_FAILED(result) || !runtime->create_vulkan_instance) {
    LogXrError("resolve xrCreateVulkanInstanceKHR", result);
    return false;
  }
  result = get_proc(runtime->instance, "xrCreateVulkanDeviceKHR",
      reinterpret_cast<PFN_xrVoidFunction*>(&runtime->create_vulkan_device));
  if (XR_FAILED(result) || !runtime->create_vulkan_device) {
    LogXrError("resolve xrCreateVulkanDeviceKHR", result);
    return false;
  }


  XrSystemGetInfo system_info{XR_TYPE_SYSTEM_GET_INFO};
  system_info.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
  result = get_system(runtime->instance, &system_info, &runtime->system_id);
  if (XR_FAILED(result)) {
    LogXrError("xrGetSystem(HMD)", result);
    return false;
  }

  g_vulkan_library = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
  if (!g_vulkan_library) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "Vulkan loader unavailable: %s", dlerror());
    return false;
  }
  runtime->vk_get_instance_proc_addr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
      dlsym(g_vulkan_library, "vkGetInstanceProcAddr"));
  if (!runtime->vk_get_instance_proc_addr) return false;

  if (!PublishRuntimeRequirements(runtime)) return false;
  g_runtime = std::move(runtime);
  __android_log_print(ANDROID_LOG_INFO, kTag,
      "OpenXR HMD system initialized; XR-aware Vulkan provider path is now enabled");
  return true;
}
}  // namespace

namespace rex::ui::vulkan {
bool CreateAndroidOpenXRSession(VulkanProvider* provider) {
  if (!provider || !g_runtime || g_runtime->session != XR_NULL_HANDLE) return false;
  VulkanDevice* device = provider->vulkan_device();
  VulkanInstance* instance = provider->vulkan_instance();
  if (!device || !instance || device->device() == VK_NULL_HANDLE ||
      device->physical_device() == VK_NULL_HANDLE || instance->instance() == VK_NULL_HANDLE) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "Cannot create OpenXR session: Vulkan provider handles are incomplete");
    return false;
  }
  const uint32_t queue_family = device->queue_family_graphics_compute();
  if (queue_family == UINT32_MAX || queue_family >= device->queue_families().size() ||
      !(device->queue_families()[queue_family].queue_flags & VK_QUEUE_GRAPHICS_BIT) ||
      device->queue_families()[queue_family].queues.empty() ||
      !device->queue_families()[queue_family].queues[0] ||
      device->queue_families()[queue_family].queues[0]->queue == VK_NULL_HANDLE) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "Cannot create OpenXR session: no graphics queue is available");
    return false;
  }

  XrGraphicsBindingVulkan2KHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
  binding.instance = instance->instance();
  binding.physicalDevice = device->physical_device();
  binding.device = device->device();
  binding.queueFamilyIndex = queue_family;
  binding.queueIndex = 0;

  XrSessionCreateInfo create_info{XR_TYPE_SESSION_CREATE_INFO};
  create_info.next = &binding;
  create_info.systemId = g_runtime->system_id;
  const XrResult result = g_runtime->create_session(g_runtime->instance, &create_info,
                                                     &g_runtime->session);
  if (XR_FAILED(result)) {
    LogXrError("xrCreateSession(Vulkan2)", result);
    g_runtime->session = XR_NULL_HANDLE;
    return false;
  }
  __android_log_print(ANDROID_LOG_INFO, kTag,
      "OpenXR session created with ReXGlue Vulkan device and graphics queue family %u index 0",
      queue_family);

  // OpenXR event processing is independent of SDL's render thread. READY is
  // not sufficient by itself: Android must also have resumed before begin.
  // This worker never submits Vulkan work. The GTA/ReXGlue renderer must hold
  // VulkanDevice::AcquireQueue(queue_family, 0) across every vkQueue* call;
  // that guard owns the same recursive mutex used by the normal renderer.
  auto runtime = g_runtime;
  std::thread([runtime]() {
    auto create_eye_swapchains = [runtime]() -> bool {
      uint32_t view_count = 0;
      XrResult xr = runtime->enumerate_views(runtime->instance, runtime->system_id,
          XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &view_count, nullptr);
      if (XR_FAILED(xr) || view_count != 2) {
        LogXrError("enumerate stereo view count", xr);
        return false;
      }
      std::array<XrViewConfigurationView, 2> views{};
      for (auto& view : views) view.type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
      xr = runtime->enumerate_views(runtime->instance, runtime->system_id,
          XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &view_count, views.data());
      if (XR_FAILED(xr)) { LogXrError("enumerate stereo views", xr); return false; }

      uint32_t format_count = 0;
      xr = runtime->enumerate_swapchain_formats(runtime->session, 0, &format_count, nullptr);
      if (XR_FAILED(xr) || format_count == 0) { LogXrError("enumerate swapchain formats", xr); return false; }
      std::vector<int64_t> formats(format_count);
      xr = runtime->enumerate_swapchain_formats(runtime->session, format_count, &format_count, formats.data());
      if (XR_FAILED(xr)) { LogXrError("read swapchain formats", xr); return false; }
      const int64_t preferred[] = {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB,
                                   VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM};
      int64_t selected = 0;
      for (int64_t candidate : preferred) {
        if (std::find(formats.begin(), formats.end(), candidate) != formats.end()) {
          selected = candidate; break;
        }
      }
      if (!selected) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Runtime exposes no supported RGBA/BGRA swapchain format");
        return false;
      }

      for (uint32_t eye = 0; eye < 2; ++eye) {
        auto& target = runtime->eyes[eye];
        if (target.handle != XR_NULL_HANDLE) continue;
        target.format = selected;
        target.width = views[eye].recommendedImageRectWidth;
        target.height = views[eye].recommendedImageRectHeight;
        XrSwapchainCreateInfo swapchain_info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        swapchain_info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT |
                                    XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        swapchain_info.format = selected;
        swapchain_info.sampleCount = views[eye].recommendedSwapchainSampleCount;
        swapchain_info.width = target.width;
        swapchain_info.height = target.height;
        swapchain_info.faceCount = 1;
        swapchain_info.arraySize = 1;
        swapchain_info.mipCount = 1;
        xr = runtime->create_swapchain(runtime->session, &swapchain_info, &target.handle);
        if (XR_FAILED(xr)) { LogXrError("create per-eye swapchain", xr); return false; }
        uint32_t image_count = 0;
        xr = runtime->enumerate_swapchain_images(target.handle, 0, &image_count, nullptr);
        if (XR_FAILED(xr) || image_count == 0) { LogXrError("enumerate swapchain image count", xr); return false; }
        target.images.resize(image_count);
        for (auto& image : target.images) image.type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR;
        xr = runtime->enumerate_swapchain_images(target.handle, image_count, &image_count,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(target.images.data()));
        if (XR_FAILED(xr)) { LogXrError("enumerate Vulkan swapchain images", xr); return false; }
      }
      __android_log_print(ANDROID_LOG_INFO, kTag,
          "Created independent left/right OpenXR swapchains (%ux%u, format %lld)",
          runtime->eyes[0].width, runtime->eyes[0].height, (long long)selected);
      return true;
    };

    XrSessionState state = XR_SESSION_STATE_UNKNOWN;
    bool swapchains_ready = runtime->eyes[0].handle != XR_NULL_HANDLE &&
                            runtime->eyes[1].handle != XR_NULL_HANDLE;
    while (runtime->session != XR_NULL_HANDLE) {
      XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
      XrResult poll = runtime->poll_event(runtime->instance, &event);
      while (poll == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
          const auto& changed = reinterpret_cast<const XrEventDataSessionStateChanged&>(event);
          state = changed.state;
          runtime->session_ready.store(state == XR_SESSION_STATE_READY);
          if (state == XR_SESSION_STATE_STOPPING && runtime->session_running.exchange(false)) {
            runtime->exit_requested.store(false);
            const XrResult ended = runtime->end_session(runtime->session);
            if (XR_FAILED(ended)) LogXrError("xrEndSession", ended);
          }
          if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
            runtime->session_ready.store(false);
            runtime->session_running.store(false);
            return;
          }
        }
        event = XrEventDataBuffer{XR_TYPE_EVENT_DATA_BUFFER};
        poll = runtime->poll_event(runtime->instance, &event);
      }
      if (poll != XR_EVENT_UNAVAILABLE && XR_FAILED(poll)) LogXrError("xrPollEvent", poll);

      if (state == XR_SESSION_STATE_READY && !swapchains_ready) {
        swapchains_ready = create_eye_swapchains();
      }
      if (state == XR_SESSION_STATE_READY && runtime->android_resumed.load() &&
          swapchains_ready && !runtime->session_running.load()) {
        XrSessionBeginInfo begin_info{XR_TYPE_SESSION_BEGIN_INFO};
        begin_info.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        XrResult begun = runtime->begin_session(runtime->session, &begin_info);
        if (XR_SUCCEEDED(begun)) {
          runtime->session_running.store(true);
          runtime->exit_requested.store(false);
        } else LogXrError("xrBeginSession", begun);
      }
      if (!runtime->android_resumed.load() && runtime->session_running.load() &&
          !runtime->exit_requested.exchange(true)) {
        const XrResult requested = runtime->request_exit_session(runtime->session);
        if (XR_FAILED(requested) && requested != XR_ERROR_SESSION_NOT_RUNNING) {
          runtime->exit_requested.store(false);
          LogXrError("xrRequestExitSession", requested);
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }).detach();
  return true;
}
}  // namespace rex::ui::vulkan

extern "C" JNIEXPORT void JNICALL
Java_com_libertyrecomp_LibertyActivity_nativeSetAndroidResumed(
    JNIEnv*, jclass, jboolean resumed) {
  std::shared_ptr<OpenXRRuntime> runtime;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    runtime = g_runtime;
  }
  if (runtime) runtime->android_resumed.store(resumed == JNI_TRUE);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_libertyrecomp_LibertyActivity_nativeInitializeOpenXRLoader(
    JNIEnv* env, jclass, jobject activity) {
  if (env == nullptr || activity == nullptr) return JNI_FALSE;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_initialized) return g_runtime ? JNI_TRUE : JNI_FALSE;

  if (env->GetJavaVM(&g_vm) != JNI_OK || g_vm == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "GetJavaVM failed");
    g_vm = nullptr;
    return JNI_FALSE;
  }
  g_android_context = env->NewGlobalRef(activity);
  if (!g_android_context) {
    g_vm = nullptr;
    return JNI_FALSE;
  }

  g_loader_library = dlopen("libopenxr_loader.so", RTLD_NOW | RTLD_LOCAL);
  if (!g_loader_library) {
    __android_log_print(ANDROID_LOG_WARN, kTag, "OpenXR loader unavailable: %s", dlerror());
    env->DeleteGlobalRef(g_android_context);
    g_android_context = nullptr;
    g_vm = nullptr;
    return JNI_FALSE;
  }
  auto get_instance_proc_addr = reinterpret_cast<PFN_xrGetInstanceProcAddr>(
      dlsym(g_loader_library, "xrGetInstanceProcAddr"));
  if (!get_instance_proc_addr) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "xrGetInstanceProcAddr export missing");
    dlclose(g_loader_library);
    g_loader_library = nullptr;
    env->DeleteGlobalRef(g_android_context);
    g_android_context = nullptr;
    g_vm = nullptr;
    return JNI_FALSE;
  }

  PFN_xrInitializeLoaderKHR initialize_loader = nullptr;
  XrResult result = get_instance_proc_addr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
      reinterpret_cast<PFN_xrVoidFunction*>(&initialize_loader));
  if (XR_FAILED(result) || !initialize_loader) {
    LogXrError("resolve xrInitializeLoaderKHR", result);
    return JNI_FALSE;
  }
  XrLoaderInitInfoAndroidKHR init_info{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
  init_info.applicationVM = g_vm;
  init_info.applicationContext = g_android_context;
  result = initialize_loader(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&init_info));
  if (XR_FAILED(result)) {
    LogXrError("xrInitializeLoaderKHR", result);
    return JNI_FALSE;
  }

  g_initialized = true;
  const bool runtime_ready = CreateOpenXRRuntime();
  if (!runtime_ready) {
    rex::ui::vulkan::VulkanProvider::ClearRuntimeRequirements();
    __android_log_print(ANDROID_LOG_WARN, kTag,
        "OpenXR runtime setup unavailable; retaining ordinary Android Vulkan presentation");
  }
  return runtime_ready ? JNI_TRUE : JNI_FALSE;
}
