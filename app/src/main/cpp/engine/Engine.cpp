#include "Engine.hpp"

#include <algorithm>
#include <chrono>

namespace chalbi {

Engine::Engine(bool validation) {
    vk_ = std::make_unique<VulkanContext>(validation);
    diagnostics_ = vk_->diagnostics();
    tracer_ = std::make_unique<RayTracer>(*vk_);
    thread_ = std::thread([this] { run(); });
}
Engine::~Engine() {
    { std::lock_guard lock(mutex_); quit_ = true; }
    wake_.notify_all();
    thread_.join();
}

void Engine::sync(std::function<void()> fn) {
    std::packaged_task<void()> task(std::move(fn));
    auto done = task.get_future();
    { std::lock_guard lock(mutex_); tasks_.push_back(std::move(task)); }
    wake_.notify_all();
    done.get();
}

void Engine::setWindow(ANativeWindow* window) {
    sync([=, this] {
        if (failed_) return;
        if (!window) { vk_->detachWindow(); return; }
        vk_->attachWindow(window);
        if (vk_->hasSwapchain()) { outW_ = vk_->extent().width; outH_ = vk_->extent().height; }
        applySize();
        tracer_->present();
    });
}
void Engine::setOutputSize(uint32_t w, uint32_t h) { sync([=, this] { outW_ = w; outH_ = h; applySize(); }); }
void Engine::setInteractive(bool on) { sync([=, this] { if (interactive_ != on) { interactive_ = on; restart_ = true; } }); }
void Engine::setQuality(Quality q) { sync([=, this] { if (quality_ != q) { quality_ = q; restart_ = true; applySize(); } }); }
void Engine::setPaused(bool on) { sync([=, this] { paused_ = on; }); }
void Engine::setCrop(CropRect c) { sync([=, this] { crop_ = c; restart_ = true; }); }

void Engine::applySize() {
    if (!outW_ || !outH_) return;
    const float s = profileFor(quality_).renderScale;
    const uint32_t w = std::max(1u, static_cast<uint32_t>(outW_ * s)), h = std::max(1u, static_cast<uint32_t>(outH_ * s));
    if (w == tracer_->width() && h == tracer_->height()) return;
    tracer_->resize(w, h);
    restart_ = true;
}

Engine::Picture Engine::capture(uint32_t maxSide) {
    Picture p;
    sync([&] {
        if (failed_) throw std::runtime_error("The renderer has stopped.");
        p = {tracer_->width(), tracer_->height(), tracer_->readDisplay()};
    });
    const uint32_t longSide = std::max(p.width, p.height);
    if (!maxSide || longSide <= maxSide) return p;
    Picture s;
    s.width = std::max(1u, p.width * maxSide / longSide); s.height = std::max(1u, p.height * maxSide / longSide);
    s.rgba.resize(static_cast<size_t>(s.width) * s.height * 4);
    for (uint32_t y = 0; y < s.height; y++)
        for (uint32_t x = 0; x < s.width; x++) { // box filter
            const uint32_t x0 = x * p.width / s.width, x1 = std::max(x0 + 1, (x + 1) * p.width / s.width);
            const uint32_t y0 = y * p.height / s.height, y1 = std::max(y0 + 1, (y + 1) * p.height / s.height);
            uint32_t sum[4]{};
            for (uint32_t j = y0; j < y1; j++)
                for (uint32_t i = x0; i < x1; i++)
                    for (int c = 0; c < 4; c++) sum[c] += p.rgba[(static_cast<size_t>(j) * p.width + i) * 4 + c];
            for (int c = 0; c < 4; c++)
                s.rgba[(static_cast<size_t>(y) * s.width + x) * 4 + c] = static_cast<uint8_t>(sum[c] / ((x1 - x0) * (y1 - y0)));
        }
    return s;
}

Engine::Status Engine::status() const { std::lock_guard lock(mutex_); return status_; }
std::string Engine::error() const { std::lock_guard lock(mutex_); return error_; }

void Engine::latch(const SceneManager::Snapshot& s) {
    if (s.heights != uploadedHeights_) { tracer_->setHeightmap(*s.heights); uploadedHeights_ = s.heights; }
    tracer_->setPrimitives(s.scene.primitives);
    tracer_->setCamera(SceneManager::buildUniforms(s.scene, *s.heights, static_cast<float>(tracer_->width()) / tracer_->height()));
    const uint32_t w = tracer_->width(), h = tracer_->height();
    if (interactive_) scheduler_.restart((w + 1) / 2, (h + 1) / 2);
    else scheduler_.restart(w, h, crop_);
    latched_ = s.revision;
    restart_ = false;
}

bool Engine::step() {
    if (failed_ || paused_ || !tracer_->width()) return false;
    const auto profile = profileFor(quality_);
    const uint64_t revision = scene_.revision();
    // While dragging, let the running sweep finish before picking up the newest camera. Restarting on
    // every touch event would never complete a picture.
    if (restart_ || (revision != latched_ && (!interactive_ || scheduler_.atSweepStart()))) latch(scene_.snapshot());
    const uint32_t limit = interactive_ ? 1 : profile.samples;
    if (scheduler_.sampleIndex() >= limit) return false;
    RayTracer::Work work;
    work.tiles = scheduler_.next(budget_.tiles());
    work.width = scheduler_.width(); work.height = scheduler_.height();
    work.sample = scheduler_.sampleIndex();
    work.bounces = interactive_ ? 1 : profile.bounces;
    work.seed = 0x9e3779b9u;
    const uint32_t count = static_cast<uint32_t>(work.tiles.size());
    scheduler_.finish(count);
    work.resolveAll = interactive_ && scheduler_.atSweepStart();
    budget_.report(tracer_->render(work), count);
    if (scheduler_.atSweepStart()) sweeps_++;
    return true;
}

void Engine::runTasks() {
    for (;;) {
        std::packaged_task<void()> task;
        {
            std::lock_guard lock(mutex_);
            if (tasks_.empty()) return;
            task = std::move(tasks_.front()); tasks_.pop_front();
        }
        task(); // exceptions travel to the caller through the future
    }
}

void Engine::run() {
    for (;;) {
        runTasks();
        bool busy = false;
        try { busy = step(); }
        catch (const std::exception& e) { // device loss or out of memory: stop drawing, keep the app and scene alive
            logError(e.what());
            failed_ = true;
            std::lock_guard lock(mutex_);
            error_ = e.what();
        }
        std::unique_lock lock(mutex_);
        status_.samples = profileFor(quality_).samples;
        status_.sample = interactive_ ? 0 : scheduler_.sampleIndex();
        status_.progress = std::min(1.f, static_cast<float>(status_.sample) / status_.samples);
        status_.tilesPerFrame = budget_.tiles(); status_.gpuMs = static_cast<float>(budget_.lastMs());
        status_.sweeps = sweeps_; status_.paused = paused_; status_.failed = failed_;
        if (quit_) break;
        // The timeout covers a scene edit that lands between step() and this wait.
        if (!busy && tasks_.empty()) wake_.wait_for(lock, std::chrono::milliseconds(100));
    }
    runTasks();
    // Destroy on this thread, after the GPU is idle: tracer first, then device and swapchain.
    tracer_.reset();
    vk_.reset();
}

} // namespace chalbi
