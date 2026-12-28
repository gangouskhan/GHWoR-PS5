// Drive the actual SDK command stream, including the PS5-only bind command.
#include "gpu/xenos/vulkan/command_processor.h"
#include "gpu/xenos/vulkan/deferred_command_buffer.h"
#include <cassert>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace rex::gpu::vulkan;

namespace {
VkPipeline first = reinterpret_cast<VkPipeline>(1);
VkPipeline second = reinterpret_cast<VkPipeline>(2);
VkPipeline current{};
std::vector<VkPipeline> draws;
int dispatches = 0;
}

int main() {
  VulkanCommandProcessor processor;
  auto& fn = processor.device.dispatch;
  fn.vkCmdBindPipeline = [](VkCommandBuffer, VkPipelineBindPoint point, VkPipeline pipe) {
    assert(pipe);
    if (point == VK_PIPELINE_BIND_POINT_GRAPHICS) current = pipe;
  };
  fn.vkCmdDraw = [](VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t) {
    draws.push_back(current);
  };
  fn.vkCmdDrawIndexed = [](VkCommandBuffer, uint32_t, uint32_t, uint32_t, int32_t, uint32_t) {
    draws.push_back(current);
  };
  fn.vkCmdDispatch = [](VkCommandBuffer, uint32_t, uint32_t, uint32_t) { ++dispatches; };
  DeferredCommandBuffer commands(processor, 8);
  std::unordered_map<int, std::atomic<VkPipeline>> entries;
  auto& pending = entries[0];
  auto& failed = entries[1];
  commands.CmdVkBindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, first);
  commands.CmdVkDraw(3, 1, 0, 0);
  for (int i = 0; i < 512; ++i) {
    commands.CmdBindPendingGraphicsPipeline(&pending);
    commands.CmdVkDrawIndexed(3, 1, 0, 0, 0);
  }
  entries.rehash(4096);
  commands.CmdBindPendingGraphicsPipeline(&failed);
  commands.CmdVkDraw(3, 1, 0, 0);
  commands.CmdVkBindPipeline(VK_PIPELINE_BIND_POINT_COMPUTE, second);
  commands.CmdVkDispatch(1, 1, 1);
  commands.CmdVkDrawIndexed(3, 1, 0, 0, 0);
  commands.CmdVkBindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, first);
  commands.CmdVkDraw(3, 1, 0, 0);
  // Complete after recording, before replay, exactly as EndSubmission does.
  std::thread([&] { pending.store(second, std::memory_order_release); }).join();
  commands.Execute({});
  assert(draws.size() == 514 && draws.front() == first && draws.back() == first);
  for (size_t i = 1; i <= 512; ++i) assert(draws[i] == second);
  assert(dispatches == 1);

  commands.Reset();
  commands.CmdBindPendingGraphicsPipeline(&failed);
  commands.CmdVkDraw(3, 1, 0, 0);
  commands.CmdBindPendingGraphicsPipeline(&pending);
  commands.CmdVkDraw(3, 1, 0, 0);
  commands.Execute({});
  assert(draws.size() == 515 && draws.back() == second);
}
