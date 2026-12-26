// Run both production shaders and their actual descriptor layout on a local GPU.
#include "gh/fsr_pass.h"
#include <rex/types.h>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
namespace vertex {
using rex::u32;
#include "guest_output_triangle_strip_rect_vs.h"
}
using gh::fsr::Pass;
namespace {
struct Dispatch {
#define FN(name) decltype(&::name) name = &::name
  FN(vkCreateImage); FN(vkCreateImageView); FN(vkCreateRenderPass); FN(vkCreateFramebuffer);
  FN(vkCreateDescriptorPool); FN(vkCreateShaderModule); FN(vkGetImageMemoryRequirements);
  FN(vkAllocateMemory); FN(vkBindImageMemory); FN(vkAllocateDescriptorSets); FN(vkUpdateDescriptorSets);
  FN(vkCmdBeginRenderPass); FN(vkCmdSetViewport); FN(vkCmdSetScissor); FN(vkCmdBindPipeline);
  FN(vkCmdBindDescriptorSets); FN(vkCmdPushConstants); FN(vkCmdDraw); FN(vkCmdEndRenderPass);
  FN(vkDestroyFramebuffer); FN(vkDestroyPipeline); FN(vkDestroyImage); FN(vkDestroyImageView);
  FN(vkDestroyDescriptorPool); FN(vkDestroyRenderPass); FN(vkDestroyShaderModule); FN(vkFreeMemory);
#undef FN
} fn;
void check(VkResult result) {
  if (result != VK_SUCCESS) { std::fprintf(stderr, "Vulkan failed (%d)\n", result); std::abort(); }
}
VkDevice device;
VkQueue queue;
VkPipelineLayout layout;
VkDescriptorSetLayout descriptors;
VkShaderModule vs;
VkCommandPool pool;
uint32_t local, host;

VkPipeline pipeline(VkRenderPass render, VkShaderModule frag) {
  VkPipelineShaderStageCreateInfo stages[2]{};
  for (int i = 0; i < 2; ++i) {
    stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
    stages[i].module = i ? frag : vs;
    stages[i].pName = "main";
  }
  VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.lineWidth = 1;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState attachment{};
  attachment.colorWriteMask = 15;
  VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blend.attachmentCount = 1;
  blend.pAttachments = &attachment;
  VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = 2;
  dynamic.pDynamicStates = states;
  VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  info.stageCount = 2;
  info.pStages = stages;
  info.pVertexInputState = &vertex;
  info.pInputAssemblyState = &ia;
  info.pViewportState = &vp;
  info.pRasterizationState = &raster;
  info.pMultisampleState = &ms;
  info.pColorBlendState = &blend;
  info.pDynamicState = &dynamic;
  info.layout = layout;
  info.renderPass = render;
  VkPipeline result;
  check(vkCreateGraphicsPipelines(device, {}, 1, &info, nullptr, &result));
  return result;
}
VkCommandBuffer begin() {
  VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  a.commandPool = pool;
  a.commandBufferCount = 1;
  VkCommandBuffer cmd;
  check(vkAllocateCommandBuffers(device, &a, &cmd));
  VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  check(vkBeginCommandBuffer(cmd, &info));
  return cmd;
}
void submit(uint32_t count, const VkCommandBuffer* cmds) {
  VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  info.commandBufferCount = count;
  info.pCommandBuffers = cmds;
  check(vkQueueSubmit(queue, 1, &info, {}));
  check(vkQueueWaitIdle(queue));
}
void start_pass(VkCommandBuffer cmd, const Pass& p, uint32_t index) {
  VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  info.renderPass = p.pass;
  info.framebuffer = p.slots[index].framebuffer;
  info.renderArea.extent = p.extent;
  vkCmdBeginRenderPass(cmd, &info, VK_SUBPASS_CONTENTS_INLINE);
}
void fill(const Pass& input) {
  auto cmd = begin();
  start_pass(cmd, input, 0);
  auto paint = [&](int x, int y, float r, float g, float b) {
    VkClearAttachment a{};
    a.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    a.clearValue.color = {{r, g, b, 1}};
    VkClearRect rect{{{x, y}, {640, 360}}, 0, 1};
    vkCmdClearAttachments(cmd, 1, &a, 1, &rect);
  };
  paint(0, 0, 0, 0, 0);
  paint(640, 0, 1, 1, 1);
  paint(0, 360, .8f, .2f, .4f);
  paint(640, 360, .1f, .4f, .7f);
  vkCmdEndRenderPass(cmd);
  check(vkEndCommandBuffer(cmd));
  submit(1, &cmd);
}
void verify(const Pass& output) {
  const auto size = output.extent;
  const auto bytes = size.width * size.height * 4;
  VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  info.size = bytes;
  info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  VkBuffer buffer;
  check(vkCreateBuffer(device, &info, nullptr, &buffer));
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(device, buffer, &req);
  assert(req.memoryTypeBits & host);
  VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocation.memoryTypeIndex = std::countr_zero(req.memoryTypeBits & host);
  allocation.allocationSize = req.size;
  VkDeviceMemory memory;
  check(vkAllocateMemory(device, &allocation, nullptr, &memory));
  check(vkBindBufferMemory(device, buffer, memory, 0));
  for (const auto& slot : output.slots) {
    auto cmd = begin();
    VkImageMemoryBarrier transition{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    transition.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    transition.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    transition.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    transition.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    transition.srcQueueFamilyIndex = transition.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    transition.image = slot.image;
    transition.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &transition);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {size.width, size.height, 1};
    vkCmdCopyImageToBuffer(cmd, slot.image, transition.newLayout, buffer, 1, &copy);
    VkMemoryBarrier visible{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    visible.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    visible.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1, &visible, 0, nullptr, 0, nullptr);
    check(vkEndCommandBuffer(cmd));
    submit(1, &cmd);
    void* data;
    check(vkMapMemory(device, memory, 0, bytes, 0, &data));
    auto* pixels = static_cast<uint8_t*>(data);
    // BGRA like the PS5's swapchain. Check all four flat regions, borders and edge direction.
    const int expected[4][4] = {{0,0,0,255},{255,255,255,255},{102,51,204,255},{179,102,26,255}};
    for (unsigned y = 0; y < size.height; ++y) {
      for (unsigned x = 0; x < size.width; ++x) {
        if (std::abs(int(x) - int(size.width/2)) <= 6 || std::abs(int(y) - int(size.height/2)) <= 6) continue;
        auto* pixel = pixels + (y * size.width + x) * 4;
        auto& colour = expected[2 * (y >= size.height / 2) + (x >= size.width / 2)];
        for (unsigned c = 0; c < 4; ++c) {
          if (std::abs(int(pixel[c]) - colour[c]) > 2) {
            std::fprintf(stderr, "Pixel (%u,%u) channel %u got %d expected %d\n",
                         x, y, c, int(pixel[c]), colour[c]);
            std::abort();
          }
        }
      }
    }
    auto* edge = pixels + (size.width * 10 + size.width / 2) * 4;
    assert(edge[-8] < edge[4] && edge[-4] < edge[0]);
    vkUnmapMemory(device, memory);
  }
  vkDestroyBuffer(device, buffer, nullptr);
  vkFreeMemory(device, memory, nullptr);
}
void exercise(VkExtent2D size) {
  constexpr auto swap = VK_FORMAT_B8G8R8A8_UNORM;
  Pass input, output, fsr;
  input.extent = {1280, 720};
  input.pass = Pass::make_pass(fn, device, Pass::format);
  assert(input.pass && Pass::target(fn, device, input.slots[0], input.extent, input.pass, Pass::format, local));
  assert(input.descriptors(fn, device, descriptors, 1));
  fill(input);
  output.extent = size;
  output.pass = Pass::make_pass(fn, device, swap);
  assert(output.pass);
  for (auto& slot : output.slots)
    assert(Pass::target(fn, device, slot, size, output.pass, swap, local, VK_IMAGE_USAGE_TRANSFER_SRC_BIT));
  // Force failure after an image has been created. No retry or leaked scratch image.
  assert(!fsr.initialize(fn, device, 0, descriptors, output.pass, swap, size, pipeline));
  assert(fsr.attempted && !fsr.slots[0].image && !fsr.pass && !fsr.compatible(size, swap));
  assert(!fsr.initialize(fn, device, local, descriptors, output.pass, swap, size, pipeline));
  fsr.destroy(fn, device);
  assert(fsr.initialize(fn, device, local, descriptors, output.pass, swap, size, pipeline));
  assert(fsr.compatible(size, swap) && !fsr.compatible({0, 0}, swap));
  VkCommandBuffer cmds[Pass::count]{};
  for (unsigned i = 0; i < Pass::count; ++i) {
    auto cmd = cmds[i] = begin();
    auto sampled = fsr.record(fn, cmd, layout, input.slots[0].sampled, i);
    start_pass(cmd, output, i);
    VkViewport viewport{0, 0, float(size.width), float(size.height), 0, 1};
    VkRect2D scissor{{0,0}, size};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, fsr.sharpen);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &sampled, 0, nullptr);
    const float rect[] = {-1, -1, 2, 2}, constants[] = {0, 0, 1/viewport.width, 1/viewport.height};
    vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 16, rect);
    vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 16, 16, constants);
    vkCmdDraw(cmd, 4, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    check(vkEndCommandBuffer(cmd));
  }
  submit(Pass::count, cmds);
  using namespace std::chrono;
  constexpr int batches = 40;
  auto start = steady_clock::now();
  for (int i = 0; i < batches; ++i) submit(Pass::count, cmds);
  double ms = duration<double, std::milli>(steady_clock::now() - start).count() / (batches * Pass::count);
  verify(output);
  std::printf("FSR1 EASU + RCAS 1280x720 -> %ux%u, verified 3 slots, 120 offscreen frames, %.3f ms/frame\n",
              size.width, size.height, ms);
  check(vkResetCommandPool(device, pool, 0));
  fsr.destroy(fn, device);
  output.destroy(fn, device);
  input.destroy(fn, device);
}
}
int main() {
  VkInstanceCreateInfo inst{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  VkInstance instance;
  check(vkCreateInstance(&inst, nullptr, &instance));
  uint32_t n = 0;
  check(vkEnumeratePhysicalDevices(instance, &n, nullptr));
  assert(n);
  std::vector<VkPhysicalDevice> devices(n);
  check(vkEnumeratePhysicalDevices(instance, &n, devices.data()));
  auto gpu = devices.front();
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(gpu, &props);
  std::puts(props.deviceName);
  VkPhysicalDeviceMemoryProperties mem;
  vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
  const uint32_t cpu = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  for (unsigned i = 0; i < mem.memoryTypeCount; ++i) {
    const auto flags = mem.memoryTypes[i].propertyFlags;
    if ((flags & cpu) == cpu) host |= 1u << i;
    if (flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) local |= 1u << i;
  }
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, nullptr);
  std::vector<VkQueueFamilyProperties> families(n);
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, families.data());
  uint32_t family = 0;
  while (family < n && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
  assert(family < n);
  VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  q.queueFamilyIndex = family;
  const float priority = 1;
  q.queueCount = 1;
  q.pQueuePriorities = &priority;
  VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  info.queueCreateInfoCount = 1;
  info.pQueueCreateInfos = &q;
  check(vkCreateDevice(gpu, &info, nullptr, &device));
  vkGetDeviceQueue(device, family, 0, &queue);
  VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  cp.queueFamilyIndex = family;
  check(vkCreateCommandPool(device, &cp, nullptr, &pool));
  VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  si.magFilter = si.minFilter = VK_FILTER_LINEAR;
  si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  VkSampler sampler;
  check(vkCreateSampler(device, &si, nullptr, &sampler));
  VkDescriptorSetLayoutBinding bindings[] = {
    {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, &sampler}};
  VkDescriptorSetLayoutCreateInfo di{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  di.bindingCount = 2;
  di.pBindings = bindings;
  check(vkCreateDescriptorSetLayout(device, &di, nullptr, &descriptors));
  VkPushConstantRange constants[] = {{VK_SHADER_STAGE_VERTEX_BIT, 0, 16}, {VK_SHADER_STAGE_FRAGMENT_BIT, 16, 16}};
  VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pl.setLayoutCount = 1;
  pl.pSetLayouts = &descriptors;
  pl.pushConstantRangeCount = 2;
  pl.pPushConstantRanges = constants;
  check(vkCreatePipelineLayout(device, &pl, nullptr, &layout));
  VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  sm.codeSize = sizeof(vertex::kGuestOutputTriangleStripRectVS);
  sm.pCode = vertex::kGuestOutputTriangleStripRectVS;
  check(vkCreateShaderModule(device, &sm, nullptr, &vs));
  exercise({2560, 1440});
  exercise({1920, 1080});
  vkDestroyShaderModule(device, vs, nullptr);
  vkDestroyPipelineLayout(device, layout, nullptr);
  vkDestroyDescriptorSetLayout(device, descriptors, nullptr);
  vkDestroySampler(device, sampler, nullptr);
  vkDestroyCommandPool(device, pool, nullptr);
  vkDestroyDevice(device, nullptr);
  vkDestroyInstance(instance, nullptr);
}
