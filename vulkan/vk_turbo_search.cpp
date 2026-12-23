#include "vulkan/vk_turbo_search.hpp"
#include "vulkan/shaders/compiled_shaders.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <thread>

namespace fwa::vk {

using namespace vkabi;

// ===========================================================================
// Lifecycle
// ===========================================================================
TurboSearch::~TurboSearch() {
    releasePipeline(windowPipe_);
    releasePipeline(pairPipe_);
    ctx_.shutdown();
}

bool TurboSearch::initialize() {
    if (available_) return true;
    if (!ctx_.initialize()) {
        lastError_ = ctx_.error();
        return false;
    }
    available_ = true;
    return true;
}

void TurboSearch::destroyPipeline() {
    releasePipeline(windowPipe_);
    releasePipeline(pairPipe_);
}

void TurboSearch::releasePipeline(Pipeline& p) {
    if (!ctx_.available()) return;
    const Context::Fns& f = ctx_.fns();
    const VkDevice dev = ctx_.device();
    if (dev) {
        if (p.fence && f.vkDestroyFence) f.vkDestroyFence(dev, p.fence, nullptr);
        if (p.cmdPool && f.vkDestroyCommandPool) f.vkDestroyCommandPool(dev, p.cmdPool, nullptr);
        if (p.pool && f.vkDestroyDescriptorPool) f.vkDestroyDescriptorPool(dev, p.pool, nullptr);
        if (p.pipeline && f.vkDestroyPipeline) f.vkDestroyPipeline(dev, p.pipeline, nullptr);
        if (p.layout && f.vkDestroyPipelineLayout) f.vkDestroyPipelineLayout(dev, p.layout, nullptr);
        if (p.setLayout && f.vkDestroyDescriptorSetLayout) f.vkDestroyDescriptorSetLayout(dev, p.setLayout, nullptr);
        if (p.module && f.vkDestroyShaderModule) f.vkDestroyShaderModule(dev, p.module, nullptr);
    }
    p = Pipeline{};
}

// ===========================================================================
// Buffers
// ===========================================================================
bool TurboSearch::createHostBuffer(uint64_t size, VkBuffer& buf, VkDeviceMemory& mem, void** mapped) {
    const Context::Fns& f = ctx_.fns();
    const VkDevice dev = ctx_.device();

    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bci.sharingMode = 0; // exclusive

    if (f.vkCreateBuffer(dev, &bci, nullptr, &buf) != VK_SUCCESS) {
        lastError_ = "vkCreateBuffer failed";
        return false;
    }

    VkMemoryRequirements req{};
    f.vkGetBufferMemoryRequirements(dev, buf, &req);

    VkPhysicalDeviceMemoryProperties props{};
    ctx_.getMemoryProperties(props);

    uint32_t typeIndex = UINT32_MAX;
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
        const bool wanted = (req.memoryTypeBits & (1u << i)) &&
            (props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
            (props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (wanted) { typeIndex = i; break; }
    }
    if (typeIndex == UINT32_MAX) {
        for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
            if (req.memoryTypeBits & (1u << i)) { typeIndex = i; break; }
        }
    }
    if (typeIndex == UINT32_MAX) {
        lastError_ = "no suitable memory type";
        return false;
    }

    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = typeIndex;

    if (f.vkAllocateMemory(dev, &mai, nullptr, &mem) != VK_SUCCESS) {
        lastError_ = "vkAllocateMemory failed";
        return false;
    }
    if (f.vkBindBufferMemory(dev, buf, mem, 0) != VK_SUCCESS) {
        lastError_ = "vkBindBufferMemory failed";
        return false;
    }

    if (mapped) {
        void* ptr = nullptr;
        if (f.vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, &ptr) != VK_SUCCESS) {
            lastError_ = "vkMapMemory failed";
            return false;
        }
        *mapped = ptr;
    }
    return true;
}

void TurboSearch::destroyBuffer(VkBuffer& buf, VkDeviceMemory& mem, bool mapped) {
    const Context::Fns& f = ctx_.fns();
    const VkDevice dev = ctx_.device();
    if (!dev) return;
    if (mapped && f.vkUnmapMemory) f.vkUnmapMemory(dev, mem);
    if (buf && f.vkDestroyBuffer) f.vkDestroyBuffer(dev, buf, nullptr);
    if (mem && f.vkFreeMemory) f.vkFreeMemory(dev, mem, nullptr);
    buf = 0;
    mem = 0;
}

// ===========================================================================
// Pipeline creation
// ===========================================================================
bool TurboSearch::createPipeline(const char* name, uint32_t bindings,
                                 const uint32_t* spv, size_t spvWords) {
    (void)name; (void)bindings; (void)spv; (void)spvWords;
    return false;
}

bool TurboSearch::ensurePipeline(Pipeline& p, const uint32_t* spv, size_t words) {
    if (!available_) return false;
    if (p.pipeline) return true;

    const Context::Fns& f = ctx_.fns();
    const VkDevice dev = ctx_.device();

    // 1. Shader module
    VkShaderModuleCreateInfo smci{};
    smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = words * sizeof(uint32_t);
    smci.pCode = spv;
    if (f.vkCreateShaderModule(dev, &smci, nullptr, &p.module) != VK_SUCCESS) {
        lastError_ = "vkCreateShaderModule failed";
        return false;
    }

    // 2. Descriptor set layout: 5 storage buffers
    VkDescriptorSetLayoutBinding binds[5]{};
    for (uint32_t i = 0; i < 5; ++i) {
        binds[i].binding = i;
        binds[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        binds[i].descriptorCount = 1;
        binds[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }

    VkDescriptorSetLayoutCreateInfo dslci{};
    dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.bindingCount = 5;
    dslci.pBindings = binds;
    if (f.vkCreateDescriptorSetLayout(dev, &dslci, nullptr, &p.setLayout) != VK_SUCCESS) {
        lastError_ = "vkCreateDescriptorSetLayout failed";
        return false;
    }

    // 3. Pipeline layout
    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &p.setLayout;
    if (f.vkCreatePipelineLayout(dev, &plci, nullptr, &p.layout) != VK_SUCCESS) {
        lastError_ = "vkCreatePipelineLayout failed";
        return false;
    }

    // 4. Compute pipeline
    VkPipelineShaderStageCreateInfo stage{};
    stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    stage.module = p.module;
    stage.pName = "main";

    VkComputePipelineCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    cpci.stage = stage;
    cpci.layout = p.layout;
    if (f.vkCreateComputePipelines(dev, 0, 1, &cpci, nullptr, &p.pipeline) != VK_SUCCESS) {
        lastError_ = "vkCreateComputePipelines failed";
        return false;
    }

    // 5. Descriptor pool + set
    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    poolSize.descriptorCount = 5;

    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets = 1;
    dpci.poolSizeCount = 1;
    dpci.pPoolSizes = &poolSize;
    if (f.vkCreateDescriptorPool(dev, &dpci, nullptr, &p.pool) != VK_SUCCESS) {
        lastError_ = "vkCreateDescriptorPool failed";
        return false;
    }

    VkDescriptorSetAllocateInfo dsai{};
    dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsai.descriptorPool = p.pool;
    dsai.descriptorSetCount = 1;
    dsai.pSetLayouts = &p.setLayout;
    if (f.vkAllocateDescriptorSets(dev, &dsai, &p.set) != VK_SUCCESS) {
        lastError_ = "vkAllocateDescriptorSets failed";
        return false;
    }

    // 6. Command pool + buffer + fence
    VkCommandPoolCreateInfo cpci2{};
    cpci2.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci2.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci2.queueFamilyIndex = ctx_.computeQueueFamily();
    if (f.vkCreateCommandPool(dev, &cpci2, nullptr, &p.cmdPool) != VK_SUCCESS) {
        lastError_ = "vkCreateCommandPool failed";
        return false;
    }

    VkCommandBufferAllocateInfo cbai{};
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = p.cmdPool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    if (f.vkAllocateCommandBuffers(dev, &cbai, &p.cmd) != VK_SUCCESS) {
        lastError_ = "vkAllocateCommandBuffers failed";
        return false;
    }

    VkFenceCreateInfo fci{};
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    if (f.vkCreateFence(dev, &fci, nullptr, &p.fence) != VK_SUCCESS) {
        lastError_ = "vkCreateFence failed";
        return false;
    }

    return true;
}

// ===========================================================================
// World upload
// ===========================================================================
bool TurboSearch::uploadWorld(const sim::World& world) {
    objects_.clear();
    objects_.reserve(world.objects.size());

    for (const sim::ObjectDef& o : world.objects) {
        SimObjectGPU g{};
        g.rect[0] = o.x;
        g.rect[1] = o.y;
        g.rect[2] = o.w;
        g.rect[3] = o.h;
        g.params0[0] = o.slopeBaseY;
        g.params0[1] = o.slopeRise;
        g.params0[2] = o.hazardRadius;
        g.params0[3] = o.rotation;
        g.params1[0] = static_cast<float>(o.modeNew);
        g.params1[1] = static_cast<float>(o.speedNew);
        g.params1[2] = static_cast<float>(o.orbType);
        g.params1[3] = static_cast<float>(o.padType);
        g.params2[0] = o.portalType;
        g.params2[1] = static_cast<uint32_t>(o.kind);
        g.params2[2] = (o.kind != sim::ObjectKind::Decoration) ? 1u : 0u;
        g.params2[3] = o.hazardShape;
        objects_.push_back(g);
    }

    levelLength_ = world.header.levelLength;
    floorY_ = 0.0;

    // Sort by X so the shader's early-out loop is exact.
    std::stable_sort(objects_.begin(), objects_.end(),
        [](const SimObjectGPU& a, const SimObjectGPU& b) { return a.rect[0] < b.rect[0]; });

    worldUploaded_ = true;
    return true;
}

// ===========================================================================
// Generic dispatch
// ===========================================================================
bool TurboSearch::dispatchGeneric(Pipeline& p,
                                  const std::vector<SimObjectGPU>& objects,
                                  const std::vector<SnapshotGPU>& snapshots,
                                  const std::vector<CandidateGPU>& candidates,
                                  std::vector<ResultGPU>& results) {
    if (!available_ || candidates.empty()) return false;
    if (!ensurePipeline(p, &kWindowSweepSpv[0], std::size(kWindowSweepSpv))) return false;

    const Context::Fns& f = ctx_.fns();
    const VkDevice dev = ctx_.device();
    const VkQueue queue = ctx_.computeQueue();

    struct WorldHeaderGPU { float meta[4]; float extras[4]; };

    WorldHeaderGPU header{};
    header.meta[0] = static_cast<float>(objects.size());
    header.meta[1] = 0.0f;
    header.meta[2] = static_cast<float>(levelLength_);
    header.meta[3] = 0.0f;          // candidateCount patched per batch
    header.extras[0] = static_cast<float>(floorY_);
    header.extras[1] = 1.0f;
    header.extras[2] = static_cast<float>(sim::World::kCellSize);
    header.extras[3] = 0.0f;

    // World buffer
    VkBuffer worldBuf = 0; VkDeviceMemory worldMem = 0; void* worldMap = nullptr;
    if (!createHostBuffer(sizeof(WorldHeaderGPU), worldBuf, worldMem, &worldMap)) return false;

    // Objects buffer
    const uint64_t objBytes = std::max<uint64_t>(sizeof(SimObjectGPU), objects.size() * sizeof(SimObjectGPU));
    VkBuffer objBuf = 0; VkDeviceMemory objMem = 0; void* objMap = nullptr;
    if (!createHostBuffer(objBytes, objBuf, objMem, &objMap)) {
        destroyBuffer(worldBuf, worldMem, true);
        return false;
    }

    // Snapshot buffer
    const uint64_t snapBytes = std::max<uint64_t>(sizeof(SnapshotGPU), snapshots.size() * sizeof(SnapshotGPU));
    VkBuffer snapBuf = 0; VkDeviceMemory snapMem = 0; void* snapMap = nullptr;
    if (!createHostBuffer(snapBytes, snapBuf, snapMem, &snapMap)) {
        destroyBuffer(worldBuf, worldMem, true);
        destroyBuffer(objBuf, objMem, true);
        return false;
    }

    // Candidate + result buffers (sized to the full batch)
    const uint64_t candCount = std::min<uint64_t>(candidates.size(), kMaxBatch);
    const uint64_t candBytes = std::max<uint64_t>(sizeof(CandidateGPU), candCount * sizeof(CandidateGPU));
    const uint64_t resBytes = std::max<uint64_t>(sizeof(ResultGPU), candCount * sizeof(ResultGPU));

    VkBuffer candBuf = 0; VkDeviceMemory candMem = 0; void* candMap = nullptr;
    VkBuffer resBuf = 0; VkDeviceMemory resMem = 0; void* resMap = nullptr;

    bool ok = createHostBuffer(candBytes, candBuf, candMem, &candMap) &&
              createHostBuffer(resBytes, resBuf, resMem, &resMap);

    if (ok) {
        std::memcpy(objMap, objects.data(), objects.size() * sizeof(SimObjectGPU));
        if (!snapshots.empty()) std::memcpy(snapMap, snapshots.data(), snapshots.size() * sizeof(SnapshotGPU));
        std::memcpy(candMap, candidates.data(), candCount * sizeof(CandidateGPU));
        std::memset(resMap, 0, static_cast<size_t>(resBytes));

        // Descriptor writes
        VkDescriptorBufferInfo infos[5]{};
        infos[0].buffer = worldBuf; infos[0].range = sizeof(WorldHeaderGPU);
        infos[1].buffer = objBuf;   infos[1].range = VK_WHOLE_SIZE;
        infos[2].buffer = snapBuf;  infos[2].range = VK_WHOLE_SIZE;
        infos[3].buffer = candBuf;  infos[3].range = candCount * sizeof(CandidateGPU);
        infos[4].buffer = resBuf;   infos[4].range = candCount * sizeof(ResultGPU);

        VkWriteDescriptorSet writes[5]{};
        for (uint32_t i = 0; i < 5; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = p.set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].pBufferInfo = &infos[i];
        }
        f.vkUpdateDescriptorSets(dev, 5, writes, 0, nullptr);

        // Record + submit
        header.meta[3] = static_cast<float>(candCount);
        std::memcpy(worldMap, &header, sizeof(header));

        VkCommandBufferBeginInfo bi{};
        bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

        VkResult r = f.vkResetFences(dev, 1, &p.fence);
        if (r == VK_SUCCESS) r = f.vkBeginCommandBuffer(p.cmd, &bi);
        if (r == VK_SUCCESS) {
            f.vkCmdBindPipeline(p.cmd, Context::kBindPointCompute, p.pipeline);
            f.vkCmdBindDescriptorSets(p.cmd, Context::kBindPointCompute, p.layout,
                                      0, 1, &p.set, 0, nullptr);
            const uint32_t groups = static_cast<uint32_t>((candCount + 255) / 256);
            f.vkCmdDispatch(p.cmd, groups, 1, 1);
            r = f.vkEndCommandBuffer(p.cmd);
        }
        if (r == VK_SUCCESS) {
            VkSubmitInfo si{};
            si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            si.commandBufferCount = 1;
            si.pCommandBuffers = &p.cmd;
            r = f.vkQueueSubmit(queue, 1, &si, p.fence);
        }
        if (r == VK_SUCCESS) {
            r = f.vkWaitForFences(dev, 1, &p.fence, 1, UINT64_MAX);
        }

        if (r == VK_SUCCESS) {
            results.resize(candCount);
            std::memcpy(results.data(), resMap, candCount * sizeof(ResultGPU));
        } else {
            lastError_ = "compute dispatch failed (" + std::to_string(r) + ")";
            ok = false;
        }
    }

    destroyBuffer(resBuf, resMem, true);
    destroyBuffer(candBuf, candMem, true);
    destroyBuffer(snapBuf, snapMem, true);
    destroyBuffer(objBuf, objMem, true);
    destroyBuffer(worldBuf, worldMem, true);

    return ok;
}

// ===========================================================================
// Public dispatches
// ===========================================================================
bool TurboSearch::dispatchWindowSweep(const std::vector<SnapshotGPU>& snapshots,
                                      const std::vector<WindowCandidate>& candidates,
                                      std::vector<WindowCandidateResult>& out) {
    if (!available_ || candidates.empty()) return false;
    if (!ensurePipeline(windowPipe_, &kWindowSweepSpv[0], std::size(kWindowSweepSpv))) return false;

    std::vector<CandidateGPU> gpu;
    gpu.reserve(candidates.size());
    for (const WindowCandidate& c : candidates) {
        CandidateGPU g{};
        g.setup[0] = static_cast<float>(c.snapshotIndex);
        g.setup[1] = static_cast<float>(c.stepA);
        g.setup[2] = static_cast<float>(c.deltaA);
        g.setup[3] = static_cast<float>(c.subAlphaA);
        g.extra[0] = static_cast<float>(c.horizonTicks);
        g.extra[1] = c.down ? 1.0f : 0.0f;
        g.extra[2] = c.player2 ? 1.0f : 0.0f;
        g.extra[3] = 0.0f;
        g.seed[0] = static_cast<float>(c.id);
        g.seed[1] = static_cast<float>(c.heldBefore);
        g.seed[2] = 0.0f;
        g.seed[3] = 0.0f;
        gpu.push_back(g);
    }

    std::vector<ResultGPU> results;
    if (!dispatchGeneric(windowPipe_, objects_, snapshots, gpu, results)) return false;

    out.clear();
    out.reserve(candidates.size());
    for (size_t i = 0; i < candidates.size() && i < results.size(); ++i) {
        WindowCandidateResult r;
        r.id = candidates[i].id;
        r.survived = results[i].survived[0] > 0.5f;
        r.deathTick = static_cast<uint32_t>(results[i].survived[1]);
        r.finalX = results[i].survived[2];
        r.finalY = results[i].survived[3];
        out.push_back(r);
    }
    return true;
}

bool TurboSearch::dispatchPairSweep(const std::vector<SnapshotGPU>& snapshots,
                                    const std::vector<PairCandidate>& candidates,
                                    std::vector<WindowCandidateResult>& out) {
    if (!available_ || candidates.empty()) return false;
    if (!ensurePipeline(pairPipe_, &kPairSweepSpv[0], std::size(kPairSweepSpv))) return false;

    std::vector<CandidateGPU> gpu;
    gpu.reserve(candidates.size());
    for (const PairCandidate& c : candidates) {
        CandidateGPU g{};
        g.setup[0] = static_cast<float>(c.snapshotIndex);
        g.setup[1] = static_cast<float>(c.stepA);
        g.setup[2] = static_cast<float>(c.deltaA);
        g.setup[3] = 0.5f;
        g.extra[0] = static_cast<float>(c.stepB);
        g.extra[1] = static_cast<float>(c.deltaB);
        g.extra[2] = 0.0f;
        g.extra[3] = static_cast<float>(c.horizonTicks);
        g.seed[0] = c.downA ? 1.0f : 0.0f;
        g.seed[1] = static_cast<float>(c.heldBefore);
        g.seed[2] = static_cast<float>(c.id);
        g.seed[3] = 0.0f;
        gpu.push_back(g);
    }

    std::vector<ResultGPU> results;
    if (!dispatchGeneric(pairPipe_, objects_, snapshots, gpu, results)) return false;

    out.clear();
    out.reserve(candidates.size());
    for (size_t i = 0; i < candidates.size() && i < results.size(); ++i) {
        WindowCandidateResult r;
        r.id = candidates[i].id;
        r.survived = results[i].survived[0] > 0.5f;
        r.deathTick = static_cast<uint32_t>(results[i].survived[1]);
        r.finalX = results[i].survived[2];
        r.finalY = results[i].survived[3];
        out.push_back(r);
    }
    return true;
}

// ===========================================================================
// CPU bit-exact verification + fallback pool
// ===========================================================================
bool TurboSearch::cpuVerifyWindow(const sim::World& world,
                                  const std::vector<sim::GameSnapshot>& snapshots,
                                  const std::vector<uint8_t>& tickButtons,
                                  const WindowCandidate& cand) {
    const int64_t edgeTick = cand.stepA + cand.deltaA;
    // Snapshot at or before min(nominal, shifted) edge: a snapshot past
    // the nominal step already contains the nominal edge.
    const sim::GameSnapshot* snap = sim::findSnapshot(
        snapshots, static_cast<uint64_t>(
                       std::max<int64_t>(std::min<int64_t>(cand.stepA, edgeTick), 0)));
    sim::Game g;
    if (snap) {
        g = snap->game;
    } else {
        g.reset(world);
    }

    const uint64_t startTick = snap ? snap->tick : 0;
    const uint64_t end = static_cast<uint64_t>(
        std::max<int64_t>(static_cast<int64_t>(startTick), edgeTick + cand.horizonTicks));

    const uint8_t mask = cand.player2 ? 2u : 1u;
    auto setBit = [&](uint8_t v, bool val) -> uint8_t {
        return val ? static_cast<uint8_t>(v | mask)
                   : static_cast<uint8_t>(v & ~mask);
    };
    // Held state relative to the candidate edge: it differs from nominal
    // over the whole interval between cand.stepA and edgeTick, not just
    // at the two edge ticks (undoing only the nominal tick would re-press
    // on the next tick).
    auto heldAt = [&](uint64_t t) -> uint8_t {
        uint8_t base = t < tickButtons.size() ? tickButtons[t]
                                             : (tickButtons.empty() ? 0u : tickButtons.back());
        const int64_t tt = static_cast<int64_t>(t);
        if (edgeTick < cand.stepA && tt >= edgeTick && tt < cand.stepA) {
            base = setBit(base, cand.down);
        } else if (edgeTick > cand.stepA && tt >= cand.stepA && tt < edgeTick) {
            base = setBit(base, !cand.down);
        }
        return base;
    };

    for (uint64_t t = startTick; t < end; ++t) {
        if (static_cast<int64_t>(t) == edgeTick &&
            cand.subAlphaA > 0.0 && cand.subAlphaA < 1.0) {
            // Pre-edge held state -> post-edge state.
            const uint8_t prev = setBit(heldAt(t), !cand.down);
            const uint8_t next = setBit(heldAt(t), cand.down);
            sim::stepTickSubstep(g, prev, next, cand.subAlphaA);
        } else {
            uint8_t base = heldAt(t);
            if (static_cast<int64_t>(t) == edgeTick) base = setBit(base, cand.down);
            sim::stepTick(g, base);
        }

        if (g.dead) return false;
        if (g.completed) return true;
    }
    return true;
}

void cpuWindowSweep(const sim::World& world,
                    const std::vector<sim::GameSnapshot>& snapshots,
                    const std::vector<uint8_t>& tickButtons,
                    const std::vector<WindowCandidate>& candidates,
                    std::vector<WindowCandidateResult>& out,
                    uint32_t threadCount) {
    out.resize(candidates.size());

    if (candidates.empty()) return;

    uint32_t threads = threadCount ? threadCount
                                   : std::max(1u, std::thread::hardware_concurrency());
    threads = static_cast<uint32_t>(std::min<size_t>(threads, candidates.size()));

    auto work = [&](size_t i) {
        WindowCandidateResult r;
        r.id = candidates[i].id;
        r.survived = TurboSearch::cpuVerifyWindow(world, snapshots, tickButtons, candidates[i]);
        out[i] = r;
    };

    if (threads <= 1) {
        for (size_t i = 0; i < candidates.size(); ++i) work(i);
        return;
    }

    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    pool.reserve(threads);
    for (uint32_t t = 0; t < threads; ++t) {
        pool.emplace_back([&]() {
            for (;;) {
                const size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= candidates.size()) break;
                work(i);
            }
        });
    }
    for (auto& th : pool) th.join();
}

bool TurboSweepService::sweep(const sim::World& world,
                              const std::vector<sim::GameSnapshot>& snapshots,
                              const std::vector<sim::GpuWindowCandidate>& candidates,
                              std::vector<sim::GpuWindowResult>& out,
                              std::string& deviceName) {
    out.clear();
    if (candidates.empty() || snapshots.empty()) return false;
    if (!turbo_.initialize()) {
        lastError_ = turbo_.lastError();
        return false;
    }
    if (!turbo_.uploadWorld(world)) {
        lastError_ = turbo_.lastError();
        return false;
    }

    std::vector<SnapshotGPU> snaps;
    snaps.reserve(snapshots.size());
    for (const sim::GameSnapshot& s : snapshots) {
        SnapshotGPU g{};
        g.pos[0] = static_cast<float>(s.game.p1.s.x);
        g.pos[1] = static_cast<float>(s.game.p1.s.y);
        g.pos[2] = static_cast<float>(s.game.p1.s.vx);
        g.pos[3] = static_cast<float>(s.game.p1.s.vy);
        g.state[0] = static_cast<float>(s.game.p1.s.mode);
        g.state[1] = static_cast<float>(s.game.p1.s.speed);
        g.state[2] = (s.game.p1.s.gravity ? 1.0f : 0.0f) +
                      (s.game.p1.s.mini ? 2.0f : 0.0f);
        g.meta[0] = static_cast<float>(s.tick);
        g.meta[1] = static_cast<float>(s.game.effects.timeWarp);
        g.meta[2] = s.game.p1.s.onGround ? 1.0f : 0.0f;
        snaps.push_back(g);
    }

    std::vector<WindowCandidate> cands;
    cands.reserve(candidates.size());
    for (const sim::GpuWindowCandidate& c : candidates) {
        const int64_t edgeTick = c.stepA + c.deltaA;
        const int64_t startStep = std::min<int64_t>(c.stepA, edgeTick);
        uint32_t snapIdx = 0;
        for (size_t i = 0; i < snapshots.size(); ++i) {
            if (static_cast<int64_t>(snapshots[i].tick) <= startStep) snapIdx = static_cast<uint32_t>(i);
            else break;
        }
        WindowCandidate w;
        w.snapshotIndex = snapIdx;
        w.stepA = c.stepA;
        w.deltaA = c.deltaA;
        w.subAlphaA = 0.0;  // integer-tick sweep: no sub-step split
        w.horizonTicks = c.horizonTicks;
        w.down = c.down;
        w.player2 = c.player2;
        w.heldBefore = 0;
        w.id = c.id;
        cands.push_back(w);
    }

    std::vector<WindowCandidateResult> gpuRes;
    if (!turbo_.dispatchWindowSweep(snaps, cands, gpuRes) ||
        gpuRes.size() != cands.size()) {
        lastError_ = turbo_.lastError();
        return false;
    }

    out.reserve(gpuRes.size());
    for (const WindowCandidateResult& r : gpuRes) {
        sim::GpuWindowResult o;
        o.id = r.id;
        o.survived = r.survived;
        out.push_back(o);
    }
    deviceName = turbo_.deviceName();
    return true;
}

} // namespace fwa::vk
