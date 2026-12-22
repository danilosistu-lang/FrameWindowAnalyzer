#pragma once

// Minimal Vulkan ABI declarations used by the dynamic loader.
//
// This header intentionally re-declares ONLY the subset of the Vulkan 1.1 ABI
// that the runtime loader needs, so neither the Geode mod nor fwacli has any
// build- or link-time dependency on the Vulkan SDK headers or import library.
// All structures match the Khronos ABI layout byte-for-byte.

#include <cstdint>
#include <cstddef>

#if defined(_WIN32)
#  define VKAPI_CALL __stdcall
#else
#  define VKAPI_CALL
#endif

namespace fwa::vkabi {

using VkFlags      = uint32_t;
using VkBool32     = uint32_t;
using VkResult     = int32_t;
using VkDeviceSize = uint64_t;
using VkStructureType = int32_t;

// Dispatchable handles are pointers, non-dispatchable are 64-bit on x64.
using VkInstance        = void*;
using VkPhysicalDevice  = void*;
using VkDevice          = void*;
using VkQueue           = void*;
using VkCommandBuffer   = void*;
using VkDeviceMemory    = uint64_t;
using VkBuffer          = uint64_t;
using VkShaderModule    = uint64_t;
using VkDescriptorSetLayout = uint64_t;
using VkPipelineLayout  = uint64_t;
using VkPipeline        = uint64_t;
using VkDescriptorPool  = uint64_t;
using VkDescriptorSet   = uint64_t;
using VkFence           = uint64_t;
using VkCommandPool     = uint64_t;

inline constexpr VkResult VK_SUCCESS = 0;
inline constexpr VkResult VK_ERROR_INITIALIZATION_FAILED = -3;
inline constexpr VkResult VK_ERROR_DEVICE_LOST = -4;
inline constexpr VkResult VK_TIMEOUT = 2;

// Structure types
inline constexpr VkStructureType VK_STRUCTURE_TYPE_APPLICATION_INFO = 0;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO = 1;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO = 2;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_SUBMIT_INFO = 4;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO = 5;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_FENCE_CREATE_INFO = 8;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO = 12;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO = 16;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO = 18;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO = 29;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO = 30;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO = 32;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO = 33;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO = 34;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET = 35;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO = 39;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO = 40;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO = 42;
inline constexpr VkStructureType VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO = 3;

// Flags
inline constexpr VkFlags VK_BUFFER_USAGE_STORAGE_BUFFER_BIT = 0x00000020;
inline constexpr VkFlags VK_BUFFER_USAGE_TRANSFER_DST_BIT   = 0x00000002;
inline constexpr VkFlags VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT = 0x00000002;
inline constexpr VkFlags VK_MEMORY_PROPERTY_HOST_COHERENT_BIT = 0x00000004;
inline constexpr VkFlags VK_SHADER_STAGE_COMPUTE_BIT = 0x00000020;
inline constexpr VkFlags VK_DESCRIPTOR_TYPE_STORAGE_BUFFER = 7;
inline constexpr VkFlags VK_QUEUE_COMPUTE_BIT = 0x00000002;
inline constexpr VkFlags VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT = 0x00000002;
inline constexpr VkFlags VK_COMMAND_BUFFER_LEVEL_PRIMARY = 0;
inline constexpr VkFlags VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT = 0x00000800;
inline constexpr VkFlags VK_PIPELINE_STAGE_HOST_BIT = 0x00004000;
inline constexpr VkFlags VK_FENCE_CREATE_SIGNALED_BIT = 0x00000001;
inline constexpr VkFlags VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT = 0x00000001;

enum VkPhysicalDeviceType : int32_t {
    VK_PHYSICAL_DEVICE_TYPE_OTHER = 0,
    VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU = 1,
    VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU = 2,
    VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU = 3,
    VK_PHYSICAL_DEVICE_TYPE_CPU = 4
};

inline constexpr uint32_t VK_MAX_PHYSICAL_DEVICE_NAME_SIZE = 256;
inline constexpr uint32_t VK_UUID_SIZE = 16;
inline constexpr uint32_t VK_WHOLE_SIZE = 0xFFFFFFFFu;

// ---------------------------------------------------------------------------
// Structures (exact Khronos ABI layout)
// ---------------------------------------------------------------------------
struct VkApplicationInfo {
    VkStructureType sType;
    const void*     pNext;
    const char*     pApplicationName;
    uint32_t        applicationVersion;
    const char*     pEngineName;
    uint32_t        engineVersion;
    uint32_t        apiVersion;
};

struct VkInstanceCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    const VkApplicationInfo* pApplicationInfo;
    uint32_t        enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    uint32_t        enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
};

struct VkMemoryType {
    VkFlags propertyFlags;
    uint32_t heapIndex;
};

struct VkMemoryHeap {
    VkDeviceSize size;
    VkFlags flags;
};

struct VkPhysicalDeviceMemoryProperties {
    uint32_t memoryTypeCount;
    VkMemoryType memoryTypes[32];
    uint32_t memoryHeapCount;
    VkMemoryHeap memoryHeaps[16];
};

struct VkQueueFamilyProperties {
    VkFlags queueFlags;
    uint32_t queueCount;
    uint32_t timestampValidBits;
    struct { uint32_t width, height, depth; } minImageTransferGranularity;
};

struct VkExtent3D { uint32_t width, height, depth; };

struct VkMemoryAllocateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkDeviceSize    allocationSize;
    uint32_t        memoryTypeIndex;
};

struct VkBufferCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    VkDeviceSize    size;
    VkFlags         usage;
    VkFlags         sharingMode;
    uint32_t        queueFamilyIndexCount;
    const uint32_t* pQueueFamilyIndices;
};

struct VkMemoryRequirements {
    VkDeviceSize size;
    VkDeviceSize alignment;
    uint32_t     memoryTypeBits;
};

struct VkShaderModuleCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    size_t          codeSize;
    const uint32_t* pCode;
};

struct VkDescriptorSetLayoutBinding {
    uint32_t         binding;
    VkFlags          descriptorType;
    uint32_t         descriptorCount;
    VkFlags          stageFlags;
    const void*      pImmutableSamplers;
};

struct VkDescriptorSetLayoutCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    uint32_t        bindingCount;
    const VkDescriptorSetLayoutBinding* pBindings;
};

struct VkPushConstantRange {
    VkFlags  stageFlags;
    uint32_t offset;
    uint32_t size;
};

struct VkPipelineLayoutCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    uint32_t        setLayoutCount;
    const VkDescriptorSetLayout* pSetLayouts;
    uint32_t        pushConstantRangeCount;
    const VkPushConstantRange* pPushConstantRanges;
};

struct VkSpecializationInfo;

struct VkPipelineShaderStageCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    VkFlags         stage;
    VkShaderModule  module;
    const char*     pName;
    const VkSpecializationInfo* pSpecializationInfo;
};

struct VkComputePipelineCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    VkPipelineShaderStageCreateInfo stage;
    VkPipelineLayout layout;
    VkPipeline      basePipelineHandle;
    int32_t         basePipelineIndex;
};

struct VkDescriptorPoolSize {
    VkFlags  type;
    uint32_t descriptorCount;
};

struct VkDescriptorPoolCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    uint32_t        maxSets;
    uint32_t        poolSizeCount;
    const VkDescriptorPoolSize* pPoolSizes;
};

struct VkDescriptorSetAllocateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkDescriptorPool descriptorPool;
    uint32_t        descriptorSetCount;
    const VkDescriptorSetLayout* pSetLayouts;
};

struct VkDescriptorBufferInfo {
    VkBuffer     buffer;
    VkDeviceSize offset;
    VkDeviceSize range;
};

struct VkWriteDescriptorSet {
    VkStructureType sType;
    const void*     pNext;
    VkDescriptorSet dstSet;
    uint32_t        dstBinding;
    uint32_t        dstArrayElement;
    uint32_t        descriptorCount;
    VkFlags         descriptorType;
    const void*     pImageInfo;
    const VkDescriptorBufferInfo* pBufferInfo;
    const void*     pTexelBufferView;
};

struct VkCommandPoolCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    uint32_t        queueFamilyIndex;
};

struct VkCommandBufferAllocateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkCommandPool   commandPool;
    VkFlags         level;
    uint32_t        commandBufferCount;
};

struct VkCommandBufferBeginInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    const void*     pInheritanceInfo;
};

struct VkSubmitInfo {
    VkStructureType sType;
    const void*     pNext;
    uint32_t        waitSemaphoreCount;
    const void*     pWaitSemaphores;
    const VkFlags*  pWaitDstStageMask;
    uint32_t        commandBufferCount;
    const VkCommandBuffer* pCommandBuffers;
    uint32_t        signalSemaphoreCount;
    const void*     pSignalSemaphores;
};

struct VkFenceCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
};

struct VkMappedMemoryRange {
    VkStructureType sType;
    const void*     pNext;
    VkDeviceMemory  memory;
    VkDeviceSize    offset;
    VkDeviceSize    size;
};

struct VkDeviceQueueCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    uint32_t        queueFamilyIndex;
    uint32_t        queueCount;
    const float*    pQueuePriorities;
};

struct VkDeviceCreateInfo {
    VkStructureType sType;
    const void*     pNext;
    VkFlags         flags;
    uint32_t        queueCreateInfoCount;
    const VkDeviceQueueCreateInfo* pQueueCreateInfos;
    uint32_t        enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    uint32_t        enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
    const void*     pEnabledFeatures;
};

// Parsed prefix of VkPhysicalDeviceProperties (the full struct contains the
// huge VkPhysicalDeviceLimits; the loader only reads this documented prefix).
struct PhysicalDeviceInfoRaw {
    uint32_t apiVersion;
    uint32_t driverVersion;
    uint32_t vendorID;
    uint32_t deviceID;
    int32_t  deviceType;
    char     deviceName[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE];
    uint8_t  pipelineCacheUUID[VK_UUID_SIZE];
    // Followed by VkPhysicalDeviceLimits; we request a large buffer for it.
};

} // namespace fwa::vkabi
