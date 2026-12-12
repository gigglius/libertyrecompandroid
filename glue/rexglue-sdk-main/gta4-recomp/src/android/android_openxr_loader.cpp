// Android OpenXR loader bootstrap. The loader is packaged by the Khronos
// Android AAR; loading it here keeps the normal SDL/Vulkan path independent
// from OpenXR availability.
#define XR_USE_PLATFORM_ANDROID
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <jni.h>
#include <dlfcn.h>
#include <android/log.h>

#include <mutex>

namespace {
constexpr const char* kTag = "LibertyOpenXR";
std::mutex g_mutex;
void* g_loader_library = nullptr;
JavaVM* g_vm = nullptr;
jobject g_android_context = nullptr;
bool g_initialized = false;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_libertyrecomp_LibertyActivity_nativeInitializeOpenXRLoader(
    JNIEnv* env, jclass, jobject activity) {
  if (env == nullptr || activity == nullptr) return JNI_FALSE;

  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_initialized) return JNI_TRUE;

  if (env->GetJavaVM(&g_vm) != JNI_OK || g_vm == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "GetJavaVM failed");
    g_vm = nullptr;
    return JNI_FALSE;
  }

  jobject context = env->NewGlobalRef(activity);
  if (context == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "Could not retain Android Activity context");
    g_vm = nullptr;
    return JNI_FALSE;
  }

  g_loader_library = dlopen("libopenxr_loader.so", RTLD_NOW | RTLD_LOCAL);
  if (g_loader_library == nullptr) {
    __android_log_print(ANDROID_LOG_WARN, kTag, "OpenXR loader unavailable: %s", dlerror());
    env->DeleteGlobalRef(context);
    g_vm = nullptr;
    return JNI_FALSE;
  }

  auto get_instance_proc_addr = reinterpret_cast<PFN_xrGetInstanceProcAddr>(
      dlsym(g_loader_library, "xrGetInstanceProcAddr"));
  if (get_instance_proc_addr == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "xrGetInstanceProcAddr export missing");
    dlclose(g_loader_library);
    g_loader_library = nullptr;
    env->DeleteGlobalRef(context);
    g_vm = nullptr;
    return JNI_FALSE;
  }

  PFN_xrInitializeLoaderKHR initialize_loader = nullptr;
  XrResult result = get_instance_proc_addr(
      XR_NULL_HANDLE, "xrInitializeLoaderKHR",
      reinterpret_cast<PFN_xrVoidFunction*>(&initialize_loader));
  if (XR_FAILED(result) || initialize_loader == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kTag,
                        "Could not resolve xrInitializeLoaderKHR (result %d)", result);
    dlclose(g_loader_library);
    g_loader_library = nullptr;
    env->DeleteGlobalRef(context);
    g_vm = nullptr;
    return JNI_FALSE;
  }

  XrLoaderInitInfoAndroidKHR init_info{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
  init_info.applicationVM = g_vm;
  init_info.applicationContext = context;
  result = initialize_loader(
      reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&init_info));
  if (XR_FAILED(result)) {
    __android_log_print(ANDROID_LOG_ERROR, kTag,
                        "xrInitializeLoaderKHR failed (result %d)", result);
    dlclose(g_loader_library);
    g_loader_library = nullptr;
    env->DeleteGlobalRef(context);
    g_vm = nullptr;
    return JNI_FALSE;
  }

  g_android_context = context;
  g_initialized = true;
  __android_log_print(ANDROID_LOG_INFO, kTag,
                      "Android OpenXR loader initialized; instance/session creation remains pending");
  return JNI_TRUE;
}
