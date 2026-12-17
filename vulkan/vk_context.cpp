#include "vulkan/vk_context.hpp"

#include <cstring>
#include <algorithm>

#if defined(_WIN32)
   // NOMINMAX: windows.h otherwise defines min/max macros that break every
   // std::min/std::max in this translation unit.
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

namespace fwa::vk {

namespace {

void* loadLibraryModule(const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(::LoadLibraryA(name));
#else
    return ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
#endif
}

void* getSymbol(void* module, const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(::GetProcAddress(
        reinterpret_cast<HMODULE>(module), name));
#else
    return ::dlsym(module, name);
#endif
}

void freeLibrary(void* module) {
#if defined(_WIN32)
    ::FreeLibrary(reinterpret_cast<HMODULE>(module));
#else
    ::dlclose(module);
#endif
}

template <class Fn>
bool resolve(void* module, const char* name, Fn& fn) {
    fn = reinterpret_cast<Fn>(getSymbol(module, name));
    return fn != nullptr;
}

struct PropertiesBuffer {
    alignas(8) unsigned char bytes[4096]{};
};

} // namespace

Context::~Context() { shutdown(); }

bool Context::loadLibrary() {
#if defined(_WIN32)
    module_ = loadLibraryModule("vulkan-1.dll");
#else
    module_ = loadLibraryModule("libvulkan.so.1");
    if (!module_) module_ = loadLibraryModule("libvulkan.so");
#endif
    if (!module_) {
        error_ = "vulkan loader library not found";
        return false;
    }

    if (!resolve(module_, "vkGetInstanceProcAddr", vkGetInstanceProcAddr)) {
        error_ = "vkGetInstanceProcAddr missing";
        return false;
    }
    void* createInst = getSymbol(module_, "vkCreateInstance");
    if (!createInst) {
        error_ = "vkCreateInstance missing";
        return false;
    }
    return true;
}

void* Context::getInstanceProc(const char* name) {
    if (!vkGetInstanceProcAddr) return nullptr;
    return vkGetInstanceProcAddr(instance_, name);
}

void* Context::getDeviceProc(const char* name) {
    if (vkGetDeviceProcAddr && device_) return vkGetDeviceProcAddr(device_, name);
    return getInstanceProc(name);
}

bool Context::createInstance() {
    vkCreateInstance = reinterpret_cast<decltype(vkCreateInstance)>(
        getSymbol(module_, "vkCreateInstance"));
    if (!vkCreateInstance) { error_ = "vkCreateInstance missing"; return false; }

    vkabi::VkApplicationInfo app{};
    app.sType = vkabi::VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "FrameWindowAnalyzer";
    app.applicationVersion = 1;
    app.pEngineName = "FWA";
    app.engineVersion = 1;
    app.apiVersion = (1u << 22);

    vkabi::VkInstanceCreateInfo ci{};
    ci.sType = vkabi::VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;

    const vkabi::VkResult r = vkCreateInstance(&ci, nullptr, &instance_);
    if (r != vkabi::VK_SUCCESS || !instance_) {
        error_ = "vkCreateInstance failed (" + std::to_string(r) + ")";
        return false;
    }

    vkDestroyInstance = reinterpret_cast<decltype(vkDestroyInstance)>(
        getInstanceProc("vkDestroyInstance"));
    vkEnumeratePhysicalDevices = reinterpret_cast<decltype(vkEnumeratePhysicalDevices)>(
        getInstanceProc("vkEnumeratePhysicalDevices"));
    vkGetPhysicalDeviceProperties = reinterpret_cast<decltype(vkGetPhysicalDeviceProperties)>(
        getInstanceProc("vkGetPhysicalDeviceProperties"));
    vkGetPhysicalDeviceMemoryProperties = reinterpret_cast<decltype(vkGetPhysicalDeviceMemoryProperties)>(
        getInstanceProc("vkGetPhysicalDeviceMemoryProperties"));
    vkGetPhysicalDeviceQueueFamilyProperties = reinterpret_cast<decltype(vkGetPhysicalDeviceQueueFamilyProperties)>(
        getInstanceProc("vkGetPhysicalDeviceQueueFamilyProperties"));
    vkCreateDevice = reinterpret_cast<decltype(vkCreateDevice)>(
        getInstanceProc("vkCreateDevice"));
    vkDestroyDevice = reinterpret_cast<decltype(vkDestroyDevice)>(
        getInstanceProc("vkDestroyDevice"));
    vkGetDeviceQueue = reinterpret_cast<decltype(vkGetDeviceQueue)>(
        getInstanceProc("vkGetDeviceQueue"));
    vkGetDeviceProcAddr = reinterpret_cast<decltype(vkGetDeviceProcAddr)>(
        getInstanceProc("vkGetDeviceProcAddr"));

    if (!vkEnumeratePhysicalDevices || !vkGetPhysicalDeviceProperties ||
        !vkCreateDevice || !vkGetDeviceQueue) {
        error_ = "core instance entry points missing";
        return false;
    }
    return true;
}

bool Context::pickPhysicalDevice() {
    uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance_, &count, nullptr) != vkabi::VK_SUCCESS || count == 0) {
        error_ = "no Vulkan physical devices";
        return false;
    }

    std::vector<vkabi::VkPhysicalDevice> devices(count);
    if (vkEnumeratePhysicalDevices(instance_, &count, devices.data()) != vkabi::VK_SUCCESS) {
        error_ = "enumerate physical devices failed";
        return false;
    }

    // Prefer a discrete GPU; then integrated; then anything with a compute queue.
    uint32_t bestScore = 0;

    for (vkabi::VkPhysicalDevice dev : devices) {
        PropertiesBuffer buf;
        vkGetPhysicalDeviceProperties(dev, buf.bytes);
        const auto* info = reinterpret_cast<const vkabi::PhysicalDeviceInfoRaw*>(buf.bytes);

        uint32_t rqCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &rqCount, nullptr);
        std::vector<vkabi::VkQueueFamilyProperties> fams(rqCount);
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &rqCount, fams.data());

        bool hasCompute = false;
        for (const auto& q : fams) {
            if ((q.queueFlags & vkabi::VK_QUEUE_COMPUTE_BIT) != 0) { hasCompute = true; break; }
        }
        if (!hasCompute) continue;

        uint32_t score = 1;
        if (info->deviceType == vkabi::VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score = 100;
        else if (info->deviceType == vkabi::VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score = 50;
        else if (info->deviceType == vkabi::VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU) score = 40;
        else if (info->deviceType == vkabi::VK_PHYSICAL_DEVICE_TYPE_CPU) score = 10;

        if (score > bestScore) {
            bestScore = score;
            physical_ = dev;
            deviceType_ = info->deviceType;
            deviceName_ = std::string(info->deviceName,
                                      strnlen(info->deviceName, sizeof(info->deviceName)));

            // The limits struct follows the 256-byte name + 16-byte UUID in
            // VkPhysicalDeviceProperties. Its first members are the size fields
            // we need; they are documented to start with maxImageDimension1D...
            // maxComputeWorkGroupCount and maxComputeWorkGroupInvocations are
            // deeper in the struct; the safe default is a 256 invocations floor
            // which every Vulkan implementation must support for compute.
        }
    }

    if (!physical_) {
        error_ = "no device with a compute queue";
        return false;
    }

    uint32_t famCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &famCount, nullptr);
    std::vector<vkabi::VkQueueFamilyProperties> fams(famCount);
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &famCount, fams.data());
    for (uint32_t i = 0; i < famCount; ++i) {
        if ((fams[i].queueFlags & vkabi::VK_QUEUE_COMPUTE_BIT) != 0) {
            queueFamily_ = i;
            break;
        }
    }
    return true;
}

bool Context::createDevice() {
    const float prio = 1.0f;
    vkabi::VkDeviceQueueCreateInfo qci{};
    qci.sType = vkabi::VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = queueFamily_;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;

    vkabi::VkDeviceCreateInfo dci{};
    dci.sType = vkabi::VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;

    const vkabi::VkResult r = vkCreateDevice(physical_, &dci, nullptr, &device_);
    if (r != vkabi::VK_SUCCESS || !device_) {
        error_ = "vkCreateDevice failed (" + std::to_string(r) + ")";
        return false;
    }
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);
    return queue_ != nullptr;
}

bool Context::loadDeviceFns() {
    bool ok = true;
    Fns& f = fns_;

    // Device-level entry points must come through vkGetDeviceProcAddr so the
    // loader returns the ICD's own trampolines (never dlsym on the loader).
    f.vkCreateBuffer = reinterpret_cast<decltype(f.vkCreateBuffer)>(getDeviceProc("vkCreateBuffer"));
    ok = ok && (f.vkCreateBuffer != nullptr);
    f.vkDestroyBuffer = reinterpret_cast<decltype(f.vkDestroyBuffer)>(getDeviceProc("vkDestroyBuffer"));
    ok = ok && (f.vkDestroyBuffer != nullptr);
    f.vkGetBufferMemoryRequirements = reinterpret_cast<decltype(f.vkGetBufferMemoryRequirements)>(getDeviceProc("vkGetBufferMemoryRequirements"));
    ok = ok && (f.vkGetBufferMemoryRequirements != nullptr);
    f.vkAllocateMemory = reinterpret_cast<decltype(f.vkAllocateMemory)>(getDeviceProc("vkAllocateMemory"));
    ok = ok && (f.vkAllocateMemory != nullptr);
    f.vkFreeMemory = reinterpret_cast<decltype(f.vkFreeMemory)>(getDeviceProc("vkFreeMemory"));
    ok = ok && (f.vkFreeMemory != nullptr);
    f.vkBindBufferMemory = reinterpret_cast<decltype(f.vkBindBufferMemory)>(getDeviceProc("vkBindBufferMemory"));
    ok = ok && (f.vkBindBufferMemory != nullptr);
    f.vkMapMemory = reinterpret_cast<decltype(f.vkMapMemory)>(getDeviceProc("vkMapMemory"));
    ok = ok && (f.vkMapMemory != nullptr);
    f.vkUnmapMemory = reinterpret_cast<decltype(f.vkUnmapMemory)>(getDeviceProc("vkUnmapMemory"));
    ok = ok && (f.vkUnmapMemory != nullptr);
    f.vkCreateShaderModule = reinterpret_cast<decltype(f.vkCreateShaderModule)>(getDeviceProc("vkCreateShaderModule"));
    ok = ok && (f.vkCreateShaderModule != nullptr);
    f.vkDestroyShaderModule = reinterpret_cast<decltype(f.vkDestroyShaderModule)>(getDeviceProc("vkDestroyShaderModule"));
    ok = ok && (f.vkDestroyShaderModule != nullptr);
    f.vkCreateDescriptorSetLayout = reinterpret_cast<decltype(f.vkCreateDescriptorSetLayout)>(getDeviceProc("vkCreateDescriptorSetLayout"));
    ok = ok && (f.vkCreateDescriptorSetLayout != nullptr);
    f.vkDestroyDescriptorSetLayout = reinterpret_cast<decltype(f.vkDestroyDescriptorSetLayout)>(getDeviceProc("vkDestroyDescriptorSetLayout"));
    ok = ok && (f.vkDestroyDescriptorSetLayout != nullptr);
    f.vkCreatePipelineLayout = reinterpret_cast<decltype(f.vkCreatePipelineLayout)>(getDeviceProc("vkCreatePipelineLayout"));
    ok = ok && (f.vkCreatePipelineLayout != nullptr);
    f.vkDestroyPipelineLayout = reinterpret_cast<decltype(f.vkDestroyPipelineLayout)>(getDeviceProc("vkDestroyPipelineLayout"));
    ok = ok && (f.vkDestroyPipelineLayout != nullptr);
    f.vkCreateComputePipelines = reinterpret_cast<decltype(f.vkCreateComputePipelines)>(getDeviceProc("vkCreateComputePipelines"));
    ok = ok && (f.vkCreateComputePipelines != nullptr);
    f.vkDestroyPipeline = reinterpret_cast<decltype(f.vkDestroyPipeline)>(getDeviceProc("vkDestroyPipeline"));
    ok = ok && (f.vkDestroyPipeline != nullptr);
    f.vkCreateDescriptorPool = reinterpret_cast<decltype(f.vkCreateDescriptorPool)>(getDeviceProc("vkCreateDescriptorPool"));
    ok = ok && (f.vkCreateDescriptorPool != nullptr);
    f.vkDestroyDescriptorPool = reinterpret_cast<decltype(f.vkDestroyDescriptorPool)>(getDeviceProc("vkDestroyDescriptorPool"));
    ok = ok && (f.vkDestroyDescriptorPool != nullptr);
    f.vkAllocateDescriptorSets = reinterpret_cast<decltype(f.vkAllocateDescriptorSets)>(getDeviceProc("vkAllocateDescriptorSets"));
    ok = ok && (f.vkAllocateDescriptorSets != nullptr);
    f.vkUpdateDescriptorSets = reinterpret_cast<decltype(f.vkUpdateDescriptorSets)>(getDeviceProc("vkUpdateDescriptorSets"));
    ok = ok && (f.vkUpdateDescriptorSets != nullptr);
    f.vkCreateCommandPool = reinterpret_cast<decltype(f.vkCreateCommandPool)>(getDeviceProc("vkCreateCommandPool"));
    ok = ok && (f.vkCreateCommandPool != nullptr);
    f.vkDestroyCommandPool = reinterpret_cast<decltype(f.vkDestroyCommandPool)>(getDeviceProc("vkDestroyCommandPool"));
    ok = ok && (f.vkDestroyCommandPool != nullptr);
    f.vkAllocateCommandBuffers = reinterpret_cast<decltype(f.vkAllocateCommandBuffers)>(getDeviceProc("vkAllocateCommandBuffers"));
    ok = ok && (f.vkAllocateCommandBuffers != nullptr);
    f.vkBeginCommandBuffer = reinterpret_cast<decltype(f.vkBeginCommandBuffer)>(getDeviceProc("vkBeginCommandBuffer"));
    ok = ok && (f.vkBeginCommandBuffer != nullptr);
    f.vkEndCommandBuffer = reinterpret_cast<decltype(f.vkEndCommandBuffer)>(getDeviceProc("vkEndCommandBuffer"));
    ok = ok && (f.vkEndCommandBuffer != nullptr);
    f.vkCmdBindPipeline = reinterpret_cast<decltype(f.vkCmdBindPipeline)>(getDeviceProc("vkCmdBindPipeline"));
    ok = ok && (f.vkCmdBindPipeline != nullptr);
    f.vkCmdBindDescriptorSets = reinterpret_cast<decltype(f.vkCmdBindDescriptorSets)>(getDeviceProc("vkCmdBindDescriptorSets"));
    ok = ok && (f.vkCmdBindDescriptorSets != nullptr);
    f.vkCmdDispatch = reinterpret_cast<decltype(f.vkCmdDispatch)>(getDeviceProc("vkCmdDispatch"));
    ok = ok && (f.vkCmdDispatch != nullptr);
    f.vkQueueSubmit = reinterpret_cast<decltype(f.vkQueueSubmit)>(getDeviceProc("vkQueueSubmit"));
    ok = ok && (f.vkQueueSubmit != nullptr);
    f.vkQueueWaitIdle = reinterpret_cast<decltype(f.vkQueueWaitIdle)>(getDeviceProc("vkQueueWaitIdle"));
    ok = ok && (f.vkQueueWaitIdle != nullptr);
    f.vkCreateFence = reinterpret_cast<decltype(f.vkCreateFence)>(getDeviceProc("vkCreateFence"));
    ok = ok && (f.vkCreateFence != nullptr);
    f.vkDestroyFence = reinterpret_cast<decltype(f.vkDestroyFence)>(getDeviceProc("vkDestroyFence"));
    ok = ok && (f.vkDestroyFence != nullptr);
    f.vkWaitForFences = reinterpret_cast<decltype(f.vkWaitForFences)>(getDeviceProc("vkWaitForFences"));
    ok = ok && (f.vkWaitForFences != nullptr);
    f.vkResetFences = reinterpret_cast<decltype(f.vkResetFences)>(getDeviceProc("vkResetFences"));
    ok = ok && (f.vkResetFences != nullptr);
    f.vkDeviceWaitIdle = reinterpret_cast<decltype(f.vkDeviceWaitIdle)>(getDeviceProc("vkDeviceWaitIdle"));
    ok = ok && (f.vkDeviceWaitIdle != nullptr);

    if (!ok) error_ = "some Vulkan device entry points are missing";
    return ok;
}

bool Context::initialize() {
    if (available_) return true;
    if (module_) return true;

    if (!loadLibrary()) return false;
    if (!createInstance()) { shutdown(); return false; }
    if (!pickPhysicalDevice()) { shutdown(); return false; }
    if (!createDevice()) { shutdown(); return false; }
    if (!loadDeviceFns()) { shutdown(); return false; }

    available_ = true;
    return true;
}

void Context::getMemoryProperties(vkabi::VkPhysicalDeviceMemoryProperties& out) const {
    out = vkabi::VkPhysicalDeviceMemoryProperties{};
    if (physical_ && vkGetPhysicalDeviceMemoryProperties) {
        vkGetPhysicalDeviceMemoryProperties(physical_, &out);
    }
}

void Context::shutdown() {
    if (device_) {
        if (fns_.vkDeviceWaitIdle) fns_.vkDeviceWaitIdle(device_);
        if (vkDestroyDevice) vkDestroyDevice(device_, nullptr);
        device_ = nullptr;
    }
    queue_ = nullptr;
    physical_ = nullptr;

    if (instance_ && vkDestroyInstance) vkDestroyInstance(instance_, nullptr);
    instance_ = nullptr;

    if (module_) { freeLibrary(module_); module_ = nullptr; }

    available_ = false;
    fns_ = Fns{};
    if (error_.empty()) error_ = "shut down";
}

} // namespace fwa::vk
