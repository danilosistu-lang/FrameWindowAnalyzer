#pragma once

// Dynamic Vulkan runtime loader + compute context.
//
// Zero hard link-time dependency on the Vulkan SDK: vulkan-1.dll (Windows) or
// libvulkan.so.1 (Linux, for the headless CLI) is loaded at runtime and every
// entry point is resolved manually. When anything is missing the context
// reports unavailable and the caller silently falls back to the CPU pool.

#include <cstdint>
#include <string>
#include <vector>

#include "vulkan/vk_min.hpp"

namespace fwa::vk {

class Context {
public:
    Context() = default;
    ~Context();

    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    // Load the loader library and fully initialise instance + device + queue.
    bool initialize();
    void shutdown();

    [[nodiscard]] bool available() const noexcept { return available_; }
    [[nodiscard]] const std::string& deviceName() const noexcept { return deviceName_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] int32_t deviceType() const noexcept { return deviceType_; }

    // Workgroup limits queried from the physical device properties.
    [[nodiscard]] uint32_t maxWorkGroupInvocations() const noexcept { return maxWorkgroupSize_; }
    [[nodiscard]] uint32_t maxComputeWorkGroupCountX() const noexcept { return maxWorkgroupCountX_; }
    [[nodiscard]] uint32_t maxStorageBufferRange() const noexcept { return maxStorageRange_; }

    // Raw handles for the compute helper.
    [[nodiscard]] vkabi::VkDevice device() const noexcept { return device_; }
    [[nodiscard]] vkabi::VkPhysicalDevice physicalDevice() const noexcept { return physical_; }
    [[nodiscard]] vkabi::VkQueue computeQueue() const noexcept { return queue_; }
    [[nodiscard]] uint32_t computeQueueFamily() const noexcept { return queueFamily_; }

    // Physical-device memory properties (host-visible type selection).
    void getMemoryProperties(vkabi::VkPhysicalDeviceMemoryProperties& out) const;

    // Entry points resolved from the loader (subset used by vk_turbo_search).
    struct Fns {
        vkabi::VkResult (VKAPI_CALL* vkCreateBuffer)(vkabi::VkDevice, const vkabi::VkBufferCreateInfo*, const void*, vkabi::VkBuffer*) = nullptr;
        void (VKAPI_CALL* vkDestroyBuffer)(vkabi::VkDevice, vkabi::VkBuffer, const void*) = nullptr;
        void (VKAPI_CALL* vkGetBufferMemoryRequirements)(vkabi::VkDevice, vkabi::VkBuffer, vkabi::VkMemoryRequirements*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkAllocateMemory)(vkabi::VkDevice, const vkabi::VkMemoryAllocateInfo*, const void*, vkabi::VkDeviceMemory*) = nullptr;
        void (VKAPI_CALL* vkFreeMemory)(vkabi::VkDevice, vkabi::VkDeviceMemory, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkBindBufferMemory)(vkabi::VkDevice, vkabi::VkBuffer, vkabi::VkDeviceMemory, vkabi::VkDeviceSize) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkMapMemory)(vkabi::VkDevice, vkabi::VkDeviceMemory, vkabi::VkDeviceSize, vkabi::VkDeviceSize, vkabi::VkFlags, void**) = nullptr;
        void (VKAPI_CALL* vkUnmapMemory)(vkabi::VkDevice, vkabi::VkDeviceMemory) = nullptr;

        vkabi::VkResult (VKAPI_CALL* vkCreateShaderModule)(vkabi::VkDevice, const vkabi::VkShaderModuleCreateInfo*, const void*, vkabi::VkShaderModule*) = nullptr;
        void (VKAPI_CALL* vkDestroyShaderModule)(vkabi::VkDevice, vkabi::VkShaderModule, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkCreateDescriptorSetLayout)(vkabi::VkDevice, const vkabi::VkDescriptorSetLayoutCreateInfo*, const void*, vkabi::VkDescriptorSetLayout*) = nullptr;
        void (VKAPI_CALL* vkDestroyDescriptorSetLayout)(vkabi::VkDevice, vkabi::VkDescriptorSetLayout, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkCreatePipelineLayout)(vkabi::VkDevice, const vkabi::VkPipelineLayoutCreateInfo*, const void*, vkabi::VkPipelineLayout*) = nullptr;
        void (VKAPI_CALL* vkDestroyPipelineLayout)(vkabi::VkDevice, vkabi::VkPipelineLayout, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkCreateComputePipelines)(vkabi::VkDevice, vkabi::VkPipeline, uint32_t, const vkabi::VkComputePipelineCreateInfo*, const void*, vkabi::VkPipeline*) = nullptr;
        void (VKAPI_CALL* vkDestroyPipeline)(vkabi::VkDevice, vkabi::VkPipeline, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkCreateDescriptorPool)(vkabi::VkDevice, const vkabi::VkDescriptorPoolCreateInfo*, const void*, vkabi::VkDescriptorPool*) = nullptr;
        void (VKAPI_CALL* vkDestroyDescriptorPool)(vkabi::VkDevice, vkabi::VkDescriptorPool, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkAllocateDescriptorSets)(vkabi::VkDevice, const vkabi::VkDescriptorSetAllocateInfo*, vkabi::VkDescriptorSet*) = nullptr;
        void (VKAPI_CALL* vkUpdateDescriptorSets)(vkabi::VkDevice, uint32_t, const vkabi::VkWriteDescriptorSet*, uint32_t, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkCreateCommandPool)(vkabi::VkDevice, const vkabi::VkCommandPoolCreateInfo*, const void*, vkabi::VkCommandPool*) = nullptr;
        void (VKAPI_CALL* vkDestroyCommandPool)(vkabi::VkDevice, vkabi::VkCommandPool, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkAllocateCommandBuffers)(vkabi::VkDevice, const vkabi::VkCommandBufferAllocateInfo*, vkabi::VkCommandBuffer*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkBeginCommandBuffer)(vkabi::VkCommandBuffer, const vkabi::VkCommandBufferBeginInfo*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkEndCommandBuffer)(vkabi::VkCommandBuffer) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkCmdBindPipeline)(vkabi::VkCommandBuffer, int32_t, vkabi::VkPipeline) = nullptr;
        void (VKAPI_CALL* vkCmdBindDescriptorSets)(vkabi::VkCommandBuffer, int32_t, vkabi::VkPipelineLayout, uint32_t, uint32_t, const vkabi::VkDescriptorSet*, uint32_t, const uint32_t*) = nullptr;
        void (VKAPI_CALL* vkCmdDispatch)(vkabi::VkCommandBuffer, uint32_t, uint32_t, uint32_t) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkQueueSubmit)(vkabi::VkQueue, uint32_t, const vkabi::VkSubmitInfo*, vkabi::VkFence) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkQueueWaitIdle)(vkabi::VkQueue) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkCreateFence)(vkabi::VkDevice, const vkabi::VkFenceCreateInfo*, const void*, vkabi::VkFence*) = nullptr;
        void (VKAPI_CALL* vkDestroyFence)(vkabi::VkDevice, vkabi::VkFence, const void*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkWaitForFences)(vkabi::VkDevice, uint32_t, const vkabi::VkFence*, vkabi::VkBool32, uint64_t) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkResetFences)(vkabi::VkDevice, uint32_t, const vkabi::VkFence*) = nullptr;
        vkabi::VkResult (VKAPI_CALL* vkDeviceWaitIdle)(vkabi::VkDevice) = nullptr;
    };
    // VkPipelineBindPoint is int32 in the ABI.
    static constexpr int32_t kBindPointCompute = 1;

    const Fns& fns() const noexcept { return fns_; }

private:
    bool loadLibrary();
    bool createInstance();
    bool pickPhysicalDevice();
    bool createDevice();
    bool loadDeviceFns();
    void* getInstanceProc(const char* name);
    void* getDeviceProc(const char* name);

    void* module_ = nullptr;
    bool  available_ = false;
    std::string error_;

    vkabi::VkInstance instance_ = nullptr;
    vkabi::VkPhysicalDevice physical_ = nullptr;
    vkabi::VkDevice device_ = nullptr;
    vkabi::VkQueue queue_ = nullptr;
    uint32_t queueFamily_ = 0;

    std::string deviceName_;
    int32_t deviceType_ = 0;
    uint32_t maxWorkgroupSize_ = 256;
    uint32_t maxWorkgroupCountX_ = 65535;
    uint32_t maxStorageRange_ = 128u * 1024u * 1024u;

    // Global + instance entry points
    vkabi::VkResult (VKAPI_CALL* vkCreateInstance)(const vkabi::VkInstanceCreateInfo*, const void*, vkabi::VkInstance*) = nullptr;
    void (VKAPI_CALL* vkDestroyInstance)(vkabi::VkInstance, const void*) = nullptr;
    vkabi::VkResult (VKAPI_CALL* vkEnumeratePhysicalDevices)(vkabi::VkInstance, uint32_t*, vkabi::VkPhysicalDevice*) = nullptr;
    void (VKAPI_CALL* vkGetPhysicalDeviceProperties)(vkabi::VkPhysicalDevice, void*) = nullptr;
    void (VKAPI_CALL* vkGetPhysicalDeviceMemoryProperties)(vkabi::VkPhysicalDevice, vkabi::VkPhysicalDeviceMemoryProperties*) = nullptr;
    void (VKAPI_CALL* vkGetPhysicalDeviceQueueFamilyProperties)(vkabi::VkPhysicalDevice, uint32_t*, vkabi::VkQueueFamilyProperties*) = nullptr;
    vkabi::VkResult (VKAPI_CALL* vkCreateDevice)(vkabi::VkPhysicalDevice, const vkabi::VkDeviceCreateInfo*, const void*, vkabi::VkDevice*) = nullptr;
    void (VKAPI_CALL* vkDestroyDevice)(vkabi::VkDevice, const void*) = nullptr;
    void (VKAPI_CALL* vkGetDeviceQueue)(vkabi::VkDevice, uint32_t, uint32_t, vkabi::VkQueue*) = nullptr;
    void* (VKAPI_CALL* vkGetInstanceProcAddr)(vkabi::VkInstance, const char*) = nullptr;
    void* (VKAPI_CALL* vkGetDeviceProcAddr)(vkabi::VkDevice, const char*) = nullptr;

    Fns fns_;
};

} // namespace fwa::vk
