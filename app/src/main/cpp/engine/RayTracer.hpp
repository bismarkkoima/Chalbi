#pragma once
#include <memory>
#include <vector>

#include "MemoryBuffer.hpp"
#include "SceneManager.hpp"
#include "TileScheduler.hpp"

namespace chalbi {

enum class Quality : int { Draft, Balanced, Ultra };
struct QualityProfile { float renderScale; uint32_t bounces, samples; };
QualityProfile profileFor(Quality q);

// GPU side of the renderer: images, descriptor set, pipelines and command recording.
class RayTracer {
public:
    explicit RayTracer(VulkanContext& vk);
    ~RayTracer();
    RayTracer(const RayTracer&) = delete;
    RayTracer& operator=(const RayTracer&) = delete;

    // Full output size. Reallocates only when it changes.
    void resize(uint32_t width, uint32_t height);
    uint32_t width() const { return display_.width(); }
    uint32_t height() const { return display_.height(); }

    // Call between frames only: the GPU must not be reading these.
    void setCamera(const CameraUBO& ubo);
    void setPrimitives(const std::vector<Primitive>& p);
    void setHeightmap(const Heightmap& h);

    struct Work { std::vector<Tile> tiles; uint32_t width, height, sample, bounces, seed; bool resolveAll; };
    // Traces and tone-maps the tiles, and blits to the screen if one is attached. Returns the GPU time in ms.
    double render(const Work& work);
    // Shows the current picture again, for example after the surface comes back.
    void present();
    // Reads the tone-mapped picture as RGBA8.
    std::vector<uint8_t> readDisplay();

private:
    void createDescriptors();
    void createPipelines();
    void writeImageDescriptors();
    void recordCommandBuffer(VkCommandBuffer cmd, const Work& work);
    void recordBlit(VkCommandBuffer cmd, VkImage target);
    void destroy();

    VulkanContext& vk_;
    Image accumImage_, display_, heightImage_;
    Buffer camera_, primitives_;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkFormat heightFormat_ = VK_FORMAT_R16_SFLOAT;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline tracePipeline_ = VK_NULL_HANDLE, tonemapPipeline_ = VK_NULL_HANDLE;
    VkQueryPool queries_ = VK_NULL_HANDLE;
};

} // namespace chalbi
