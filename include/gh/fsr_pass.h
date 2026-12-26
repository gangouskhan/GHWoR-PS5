#pragma once

// A display-only FSR 1 pass. No new queue submissions, CPU image copies, or
// frame history. Reuse each scratch target only after the presenter's fence.
#include <bit>
#include <cstdint>
#include <vulkan/vulkan.h>
#include "gh_fsr_spirv.h"

namespace gh::fsr {
struct Pass {
  static constexpr uint32_t count = 3;
  static constexpr VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
  struct Slot {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    VkFramebuffer framebuffer{};
    VkDescriptorSet sampled{};
  };
  Slot slots[count]{};
  VkExtent2D extent{};
  VkFormat output_format{};
  VkRenderPass pass{};
  VkDescriptorPool pool{};
  VkPipeline upscale{}, sharpen{};
  bool attempted{};

  bool compatible(VkExtent2D target, VkFormat swap) const {
    return sharpen && output_format == swap && extent.width == target.width &&
           extent.height == target.height;
  }

  template<class F>
  void destroy(const F& fn, VkDevice device) {
    if (sharpen) fn.vkDestroyPipeline(device, sharpen, nullptr);
    if (upscale) fn.vkDestroyPipeline(device, upscale, nullptr);
    if (pool) fn.vkDestroyDescriptorPool(device, pool, nullptr);
    for (auto& s : slots) {
      if (s.framebuffer) fn.vkDestroyFramebuffer(device, s.framebuffer, nullptr);
      if (s.view) fn.vkDestroyImageView(device, s.view, nullptr);
      if (s.image) fn.vkDestroyImage(device, s.image, nullptr);
      if (s.memory) fn.vkFreeMemory(device, s.memory, nullptr);
    }
    if (pass) fn.vkDestroyRenderPass(device, pass, nullptr);
    *this = {};
  }

  template<class F>
  static VkRenderPass make_pass(const F& fn, VkDevice device, VkFormat colour) {
    VkAttachmentDescription attachment{};
    attachment.format = colour;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;
    // RCAS samples neighbouring pixels. The dependency must cover the whole image.
    VkSubpassDependency barrier{};
    barrier.srcSubpass = 0;
    barrier.dstSubpass = VK_SUBPASS_EXTERNAL;
    barrier.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 1;
    info.pAttachments = &attachment;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &barrier;
    VkRenderPass result{};
    if (fn.vkCreateRenderPass(device, &info, nullptr, &result) != VK_SUCCESS) return {};
    return result;
  }

  template<class F>
  static bool target(const F& fn, VkDevice device, Slot& s, VkExtent2D size, VkRenderPass render,
                     VkFormat colour, uint32_t local, VkImageUsageFlags extra = 0) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = colour;
    info.extent = {size.width, size.height, 1};
    info.mipLevels = info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | extra;
    if (fn.vkCreateImage(device, &info, nullptr, &s.image) != VK_SUCCESS) return false;
    VkMemoryRequirements req{};
    fn.vkGetImageMemoryRequirements(device, s.image, &req);
    const uint32_t types = req.memoryTypeBits & local;
    if (!types) return false;
    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = static_cast<uint32_t>(std::countr_zero(types));
    if (fn.vkAllocateMemory(device, &alloc, nullptr, &s.memory) != VK_SUCCESS ||
        fn.vkBindImageMemory(device, s.image, s.memory, 0) != VK_SUCCESS) return false;
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = s.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = colour;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (fn.vkCreateImageView(device, &view, nullptr, &s.view) != VK_SUCCESS) return false;
    VkFramebufferCreateInfo fb{};
    fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fb.renderPass = render;
    fb.attachmentCount = 1;
    fb.pAttachments = &s.view;
    fb.width = size.width;
    fb.height = size.height;
    fb.layers = 1;
    return fn.vkCreateFramebuffer(device, &fb, nullptr, &s.framebuffer) == VK_SUCCESS;
  }

  template<class F>
  bool descriptors(const F& fn, VkDevice device, VkDescriptorSetLayout layout, uint32_t n) {
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, n},
                                          {VK_DESCRIPTOR_TYPE_SAMPLER, n}};
    VkDescriptorPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    info.maxSets = n;
    info.poolSizeCount = 2;
    info.pPoolSizes = sizes;
    if (fn.vkCreateDescriptorPool(device, &info, nullptr, &pool) != VK_SUCCESS) return false;
    VkDescriptorSetAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    alloc.descriptorPool = pool;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &layout;
    for (uint32_t i = 0; i < n; ++i) {
      auto& slot = slots[i];
      if (fn.vkAllocateDescriptorSets(device, &alloc, &slot.sampled) != VK_SUCCESS) return false;
      VkDescriptorImageInfo image{};
      image.imageView = slot.view;
      image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      VkWriteDescriptorSet write{};
      write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      write.dstSet = slot.sampled;
      write.descriptorCount = 1;
      write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
      write.pImageInfo = &image;
      fn.vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }
    return true;
  }

  template<class F, class Create>
  bool initialize(const F& fn, VkDevice device, uint32_t local, VkDescriptorSetLayout layout,
                  VkRenderPass swap_pass, VkFormat swap, VkExtent2D size, Create create) {
    if (attempted) return compatible(size, swap);
    auto fail = [&] {
      destroy(fn, device);
      attempted = true;  // stay on the standard presenter after an allocation failure
      return false;
    };
    attempted = true;
    extent = size;
    output_format = swap;
    pass = make_pass(fn, device, format);
    if (!pass) return fail();
    for (auto& slot : slots)
      if (!target(fn, device, slot, extent, pass, format, local)) return fail();
    if (!descriptors(fn, device, layout, count)) return fail();
    auto pipeline = [&](VkRenderPass render, const auto& shader) -> VkPipeline {
      VkShaderModuleCreateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
      info.codeSize = sizeof(shader);
      info.pCode = shader;
      VkShaderModule module{};
      if (fn.vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) return {};
      VkPipeline result = create(render, module);
      fn.vkDestroyShaderModule(device, module, nullptr);
      return result;
    };
    upscale = pipeline(pass, easu);
    if (!upscale) return fail();
    sharpen = pipeline(swap_pass, rcas);
    if (!sharpen) return fail();
    return true;
  }

  template<class F>
  VkDescriptorSet record(const F& fn, VkCommandBuffer cmd, VkPipelineLayout layout,
                         VkDescriptorSet input, uint32_t index) const {
    const auto& slot = slots[index];
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.renderPass = pass;
    begin.framebuffer = slot.framebuffer;
    begin.renderArea.extent = extent;
    fn.vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport viewport{0, 0, float(extent.width), float(extent.height), 0, 1};
    fn.vkCmdSetViewport(cmd, 0, 1, &viewport);
    fn.vkCmdSetScissor(cmd, 0, 1, &begin.renderArea);
    fn.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, upscale);
    fn.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &input, 0, nullptr);
    const float rect[] = {-1, -1, 2, 2};
    const float output[] = {0, 0, 1 / viewport.width, 1 / viewport.height};
    fn.vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(rect), rect);
    fn.vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, sizeof(rect), sizeof(output), output);
    fn.vkCmdDraw(cmd, 4, 1, 0, 0);
    fn.vkCmdEndRenderPass(cmd);
    return slot.sampled;
  }
};
}  // namespace gh::fsr
