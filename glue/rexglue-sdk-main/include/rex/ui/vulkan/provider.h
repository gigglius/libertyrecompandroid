#pragma once
/**
 *******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project
 * Copyright 2025 Ben Vanik. Released under the BSD license.
 *******************************************************************************
 * @modified Tom Clay, 2026 - ReXGlue runtime
 */

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <rex/ui/graphics_provider.h>
#include <rex/ui/vulkan/device.h>
#include <rex/ui/vulkan/instance.h>
#include <rex/ui/vulkan/ui_samplers.h>

namespace rex::ui::vulkan {

// Runtime-specific requirements are supplied by a platform bootstrap (OpenXR
// on Android). ReXGlue remains the owner of Vulkan object lifetime.
struct VulkanRuntimeRequirements {
  std::vector<std::string> instance_extensions;
  std::vector<std::string> device_extensions;
  uint32_t min_api_version = VK_API_VERSION_1_0;
  uint32_t max_api_version = VK_API_VERSION_1_3;
  // Called after VkInstance creation and physical-device enumeration. Returning
  // VK_NULL_HANDLE means no runtime-compatible physical device was found.
  std::function<VkPhysicalDevice(VkInstance, const std::vector<VkPhysicalDevice>&)>
      select_physical_device;
  // XR_KHR_vulkan_enable2 may own Vulkan object creation; ReXGlue still owns
  // the resulting handles and dispatch tables.
  VulkanInstance::CreateCallback create_instance;
  VulkanDevice::CreateCallback create_device;
};

class VulkanProvider : public GraphicsProvider {
 public:
  static std::unique_ptr<VulkanProvider> Create(bool with_gpu_emulation, bool with_presentation,
                                                bool with_native_shader_support = false,
                                                bool with_dynamic_rendering = false);
  // Android OpenXR publishes requirements before the graphics system creates its provider.
  static void SetRuntimeRequirements(const VulkanRuntimeRequirements& requirements);
  static void ClearRuntimeRequirements();
  static bool GetRuntimeRequirements(VulkanRuntimeRequirements& requirements_out);

  static std::unique_ptr<VulkanProvider> CreateWithRuntimeRequirements(
      bool with_gpu_emulation, bool with_presentation, bool with_native_shader_support,
      bool with_dynamic_rendering, const VulkanRuntimeRequirements& runtime_requirements);

  VulkanInstance* vulkan_instance() const { return vulkan_instance_.get(); }
  VulkanDevice* vulkan_device() const { return vulkan_device_.get(); }
  const UISamplers* ui_samplers() const { return ui_samplers_.get(); }

  std::unique_ptr<Presenter> CreatePresenter(HostGpuLossCallback host_gpu_loss_callback =
                                                 Presenter::FatalErrorHostGpuLossCallback) override;
  std::unique_ptr<ImmediateDrawer> CreateImmediateDrawer() override;

 private:
  explicit VulkanProvider() = default;
  std::unique_ptr<VulkanInstance> vulkan_instance_;
  std::unique_ptr<VulkanDevice> vulkan_device_;
  std::unique_ptr<UISamplers> ui_samplers_;
};

}  // namespace rex::ui::vulkan
