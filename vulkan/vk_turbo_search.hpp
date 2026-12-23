#pragma once

// Vulkan Turbo search driver.
//
// Uploads level geometry once per sim::World, batches CandidateGPU dispatches
// (up to 65536 per submission), and passes every survivor plus every
// boundary-adjacent death to the CPU bit-exact verifier (sim::stepTick /
// stepTickSubstep). Falls back seamlessly to a C++20 thread pool when Vulkan is
// unavailable.

#include <cstdint>
#include <string>
#include <vector>

#include "sim/world.hpp"
#include "sim/macro_ir.hpp"
#include "sim/cbf_model.hpp"
#include "sim/window_counter.hpp"
#include "vulkan/vk_context.hpp"

namespace fwa::vk {

// GPU mirror of one SimObjectGPU (16-byte aligned, std430-friendly).
struct SimObjectGPU {
    float rect[4];     // x, y, w, h (center + size)
    float params0[4];  // slopeBaseY, slopeRise, hazardRadius, rotationDeg
    float params1[4];  // modeNew, speedNew, orbType, padType
    uint32_t params2[4]; // portalType, kind, flags, hazardShape
};

struct SnapshotGPU {
    float pos[4];    // x, y, vx, vy
    float state[4];  // mode, speed, packed(gravity|mini), reserved
    float meta[4];   // tick, timeWarp, packed(onGround), reserved
};

struct CandidateGPU {
    float setup[4];  // snapshotIdx, stepA, deltaA, subAlphaA
    float extra[4];  // horizonTicks / stepB, downFlag / deltaB, player2Flag / subAlphaB, reserved
    float seed[4];   // buttonsAtEdge, heldBefore, id, reserved
};

struct ResultGPU {
    float survived[4]; // survived, deathTick, finalX, finalY
    float finalVy[4];
};

// One window-sweep candidate at macro level.
struct WindowCandidate {
    uint32_t snapshotIndex = 0;
    int64_t  stepA = 0;        // nominal tick of the event
    int32_t  deltaA = 0;       // tick shift under test
    double   subAlphaA = 0.5;  // CBF sub-step alpha
    int64_t  horizonTicks = 60;
    bool     down = true;
    bool     player2 = false;
    uint8_t  heldBefore = 0;   // 2-bit held state prior to the edge
    uint32_t id = 0;           // caller tag
};

struct WindowCandidateResult {
    uint32_t id = 0;
    bool survived = false;
    uint32_t deathTick = 0;
    double finalX = 0.0;
    double finalY = 0.0;
};

struct PairCandidate {
    uint32_t snapshotIndex = 0;
    int64_t  stepA = 0;
    int32_t  deltaA = 0;
    int64_t  stepB = 0;
    int32_t  deltaB = 0;
    int64_t  horizonTicks = 90;
    bool     downA = true;
    bool     downB = true;
    uint8_t  heldBefore = 0;
    uint32_t id = 0;
};

class TurboSearch {
public:
    TurboSearch() = default;
    ~TurboSearch();

    TurboSearch(const TurboSearch&) = delete;
    TurboSearch& operator=(const TurboSearch&) = delete;

    // Tries to bring up the Vulkan context + pipelines. Returns false when the
    // backend is unavailable (caller falls back to the CPU pool).
    bool initialize();

    [[nodiscard]] bool available() const noexcept { return available_; }
    [[nodiscard]] const std::string& deviceName() const noexcept { return ctx_.deviceName(); }
    [[nodiscard]] const std::string& lastError() const noexcept { return lastError_; }

    // Uploads the world geometry once. Must be called before dispatch and
    // again whenever the World pointer/contents change.
    bool uploadWorld(const sim::World& world);

    // Window sweep dispatch. Results are index-parallel to `candidates`.
    // Returns false when the GPU path failed (caller must fall back).
    bool dispatchWindowSweep(const std::vector<SnapshotGPU>& snapshots,
                             const std::vector<WindowCandidate>& candidates,
                             std::vector<WindowCandidateResult>& out);

    // Pair sweep dispatch (2D dependent-pair grids).
    bool dispatchPairSweep(const std::vector<SnapshotGPU>& snapshots,
                           const std::vector<PairCandidate>& candidates,
                           std::vector<WindowCandidateResult>& out);

    // CPU bit-exact verification of a single window candidate; always used to
    // confirm survivors and boundary deaths flagged by the GPU.
    static bool cpuVerifyWindow(const sim::World& world,
                                const std::vector<sim::GameSnapshot>& snapshots,
                                const std::vector<uint8_t>& tickButtons,
                                const WindowCandidate& cand);

private:
    bool createPipeline(const char* name, uint32_t bindings,
                        const uint32_t* spv, size_t spvWords);
    void destroyPipeline();

    struct Pipeline {
        vkabi::VkShaderModule module = 0;
        vkabi::VkDescriptorSetLayout setLayout = 0;
        vkabi::VkPipelineLayout layout = 0;
        vkabi::VkPipeline pipeline = 0;
        vkabi::VkDescriptorPool pool = 0;
        vkabi::VkDescriptorSet set = 0;
        vkabi::VkCommandPool cmdPool = 0;
        vkabi::VkCommandBuffer cmd = nullptr;
        vkabi::VkFence fence = 0;
    };

    bool ensurePipeline(Pipeline& p, const uint32_t* spv, size_t words);
    void releasePipeline(Pipeline& p);

    // Buffer helpers.
    bool createHostBuffer(uint64_t size, vkabi::VkBuffer& buf, vkabi::VkDeviceMemory& mem, void** mapped);
    void destroyBuffer(vkabi::VkBuffer& buf, vkabi::VkDeviceMemory& mem, bool mapped);

    bool dispatchGeneric(Pipeline& p,
                         const std::vector<SimObjectGPU>& objects,
                         const std::vector<SnapshotGPU>& snapshots,
                         const std::vector<CandidateGPU>& candidates,
                         std::vector<ResultGPU>& results);

    Context ctx_;
    bool available_ = false;
    bool worldUploaded_ = false;
    std::string lastError_;

    std::vector<SimObjectGPU> objects_;
    double levelLength_ = 0.0;
    double floorY_ = 0.0;

    Pipeline windowPipe_;
    Pipeline pairPipe_;

    static constexpr uint64_t kMaxBatch = 65536;
};

// Adapter from the sim::GpuSweepFn hook (sim/window_counter.hpp) to a
// TurboSearch instance. Lazily initializes Vulkan and re-uploads the world
// geometry on every sweep; returns false when the backend is unavailable so
// the counter falls back to the CPU sweep. Not thread-safe: counts run on a
// single worker thread at a time.
class TurboSweepService {
public:
    bool sweep(const sim::World& world,
               const std::vector<sim::GameSnapshot>& snapshots,
               const std::vector<sim::GpuWindowCandidate>& candidates,
               std::vector<sim::GpuWindowResult>& out,
               std::string& deviceName);

    [[nodiscard]] const std::string& lastError() const { return lastError_; }

private:
    TurboSearch turbo_;
    std::string lastError_;
};

// CPU fallback sweep using the C++20 thread pool (no Vulkan required).
void cpuWindowSweep(const sim::World& world,
                    const std::vector<sim::GameSnapshot>& snapshots,
                    const std::vector<uint8_t>& tickButtons,
                    const std::vector<WindowCandidate>& candidates,
                    std::vector<WindowCandidateResult>& out,
                    uint32_t threadCount = 0);

} // namespace fwa::vk
