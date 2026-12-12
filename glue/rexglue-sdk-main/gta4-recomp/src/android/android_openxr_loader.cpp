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
  return true;
}
}  // namespace rex::ui::vulkan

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
