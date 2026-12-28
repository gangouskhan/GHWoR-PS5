#pragma once
#include <rex/types.h>
#include "gpu/xenos/host/vulkan/api.h"

// Compile the production replay path with a recording dispatch table.
#undef REX_PLATFORM_PROSPERO
#define REX_PLATFORM_PROSPERO 1
namespace rex::gpu::vulkan {
struct VulkanDevice {
  struct Functions {
#define REX_VK_FUNCTION(name) PFN_##name name = nullptr;
#define REX_VK_FUNCTION_PROMOTED(ext, name) REX_VK_FUNCTION(name)
#include "gpu/xenos/host/vulkan/functions/device_1_0.inc"
#include "gpu/xenos/host/vulkan/functions/device_1_3_khr_dynamic_rendering.inc"
#undef REX_VK_FUNCTION_PROMOTED
#undef REX_VK_FUNCTION
  } dispatch;
  const Functions& GetFunctions() const { return dispatch; }
};
struct VulkanCommandProcessor {
  VulkanDevice device;
  const VulkanDevice* GetVulkanDevice() const { return &device; }
};
}  // namespace rex::gpu::vulkan
