/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <rex/graphics/vulkan/command_processor.h>
#include <rex/graphics/vulkan/graphics_system.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/vulkan/provider.h>

#if defined(__ANDROID__)
namespace rex::ui::vulkan {
bool CreateAndroidOpenXRSession(VulkanProvider* provider);
}  // namespace rex::ui::vulkan
#endif

namespace rex::graphics::vulkan {

VulkanGraphicsSystem::VulkanGraphicsSystem() {}

VulkanGraphicsSystem::~VulkanGraphicsSystem() {}

std::string VulkanGraphicsSystem::name() const {
  return "Vulkan";
}

void VulkanGraphicsSystem::CreateProvider(bool with_presentation) {
  rex::ui::vulkan::VulkanRuntimeRequirements runtime_requirements;
  if (rex::ui::vulkan::VulkanProvider::GetRuntimeRequirements(runtime_requirements)) {
    provider_ = rex::ui::vulkan::VulkanProvider::CreateWithRuntimeRequirements(
        true, with_presentation, false, false, runtime_requirements);
#if defined(__ANDROID__)
    if (provider_) {
      // Bind the exact instance/device/queue created through enable2.
      if (!rex::ui::vulkan::CreateAndroidOpenXRSession(provider_.get())) {
        REXLOG_WARN("OpenXR session creation failed; Vulkan provider remains available for fallback presentation");
      }
    } else {
      REXLOG_WARN("OpenXR Vulkan provider creation failed; retrying ordinary Android Vulkan provider");
      provider_ = rex::ui::vulkan::VulkanProvider::Create(true, with_presentation);
    }
#endif
  } else {
    // No OpenXR runtime is active: preserve the ordinary Android window path.
    provider_ = rex::ui::vulkan::VulkanProvider::Create(true, with_presentation);
  }
}

std::unique_ptr<CommandProcessor> VulkanGraphicsSystem::CreateCommandProcessor() {
  return std::make_unique<VulkanCommandProcessor>(this, kernel_state_);
}

}  // namespace rex::graphics::vulkan
