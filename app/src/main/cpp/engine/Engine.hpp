#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "RayTracer.hpp"

namespace chalbi {

// Runs the renderer on its own thread. Every public method is safe to call from any thread.
class Engine {
public:
    explicit Engine(bool validation); // throws if the device can't run the renderer
    ~Engine();

    SceneManager& scene() { return scene_; }
    void sceneChanged() { wake_.notify_all(); }

    // Blocks until the render thread has let go of the old window.
    void setWindow(ANativeWindow* window);
    void setOutputSize(uint32_t w, uint32_t h);
    void setInteractive(bool on);
    void setQuality(Quality q);
    void setPaused(bool on);
    void setCrop(CropRect crop);

    struct Picture { uint32_t width = 0, height = 0; std::vector<uint8_t> rgba; };
    Picture capture(uint32_t maxSide = 0); // 0 keeps the full size

    struct Status {
        uint32_t sample = 0, samples = 0, tilesPerFrame = 0, sweeps = 0;
        float gpuMs = 0, progress = 0;
        bool paused = false, failed = false;
    };
    Status status() const;
    std::string error() const;
    std::string diagnostics() const { return diagnostics_; }
    uint32_t validationErrors() const { return vk_ ? vk_->validationErrors() : 0; }

private:
    void run();
    void runTasks();
    bool step(); // false when there is nothing left to do
    void latch(const SceneManager::Snapshot& s);
    void applySize();
    // Runs fn on the render thread and waits. Rethrows what it throws.
    void sync(std::function<void()> fn);

    SceneManager scene_;
    std::unique_ptr<VulkanContext> vk_;
    std::unique_ptr<RayTracer> tracer_;
    std::string diagnostics_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::packaged_task<void()>> tasks_;
    Status status_;
    std::string error_;
    bool quit_ = false;

    // Render thread only.
    TileScheduler scheduler_;
    FrameBudget budget_;
    uint32_t outW_ = 0, outH_ = 0, sweeps_ = 0;
    Quality quality_ = Quality::Balanced;
    CropRect crop_;
    bool interactive_ = false, paused_ = false, restart_ = true, failed_ = false;
    uint64_t latched_ = 0;
    std::shared_ptr<const Heightmap> uploadedHeights_;
    std::thread thread_;
};

} // namespace chalbi
