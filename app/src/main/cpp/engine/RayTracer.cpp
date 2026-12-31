#include "RayTracer.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace chalbi {

static const uint32_t kTraceSpv[] = {
#include "trace_tile.comp.inc"
};
static const uint32_t kTonemapSpv[] = {
#include "tonemap.comp.inc"
};

QualityProfile profileFor(Quality q) {
    switch (q) {
        case Quality::Draft: return {0.5f, 2, 24};
        case Quality::Ultra: return {1.0f, 7, 512};
        default: return {0.75f, 4, 128};
    }
}

// Enough of IEEE half for values in [0, 1].
static uint16_t halfFromUnit(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    const int e = static_cast<int>(b >> 23) - 112;
    if (e <= 0) return 0;
    return static_cast<uint16_t>(((static_cast<uint32_t>(e) << 23 | (b & 0x7fffff)) + 0x1000) >> 13);
}

RayTracer::RayTracer(VulkanContext& vk) : vk_(vk) {
    try {
        camera_ = Buffer(vk, sizeof(CameraUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true);
        primitives_ = Buffer(vk, sizeof(Primitive) * kMaxPrimitives, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
        std::memset(camera_.mapped(), 0, camera_.size());
        std::memset(primitives_.mapped(), 0, primitives_.size());
        // r16_unorm holds the map exactly, but filtering it is optional in Vulkan. r16f always works.
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(vk.physical(), VK_FORMAT_R16_UNORM, &fp);
        constexpr VkFormatFeatureFlags kNeed = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((fp.optimalTilingFeatures & kNeed) == kNeed) heightFormat_ = VK_FORMAT_R16_UNORM;
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = si.minFilter = VK_FILTER_LINEAR;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        check(vkCreateSampler(vk.device(), &si, nullptr, &sampler_), "vkCreateSampler");
        if (vk.hasTimestamps()) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP; qi.queryCount = 2;
            check(vkCreateQueryPool(vk.device(), &qi, nullptr, &queries_), "vkCreateQueryPool");
        }
        createDescriptors();
        createPipelines();
    } catch (...) { destroy(); throw; }
}
RayTracer::~RayTracer() { vk_.waitIdle(); destroy(); }

void RayTracer::destroy() {
    VkDevice d = vk_.device();
    if (tracePipeline_) vkDestroyPipeline(d, tracePipeline_, nullptr);
    if (tonemapPipeline_) vkDestroyPipeline(d, tonemapPipeline_, nullptr);
    if (layout_) vkDestroyPipelineLayout(d, layout_, nullptr);
    if (pool_) vkDestroyDescriptorPool(d, pool_, nullptr);
    if (setLayout_) vkDestroyDescriptorSetLayout(d, setLayout_, nullptr);
    if (queries_) vkDestroyQueryPool(d, queries_, nullptr);
    if (sampler_) vkDestroySampler(d, sampler_, nullptr);
}

void RayTracer::createDescriptors() {
    const VkDescriptorType types[] = {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                      VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                      VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER};
    VkDescriptorSetLayoutBinding b[5]{};
    for (uint32_t i = 0; i < 5; i++) b[i] = {i, types[i], 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 5; li.pBindings = b;
    check(vkCreateDescriptorSetLayout(vk_.device(), &li, nullptr, &setLayout_), "vkCreateDescriptorSetLayout");
    const VkDescriptorPoolSize sizes[] = {{types[0], 2}, {types[2], 1}, {types[3], 1}, {types[4], 1}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = 1; pi.poolSizeCount = 4; pi.pPoolSizes = sizes;
    check(vkCreateDescriptorPool(vk_.device(), &pi, nullptr, &pool_), "vkCreateDescriptorPool");
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool_; ai.descriptorSetCount = 1; ai.pSetLayouts = &setLayout_;
    check(vkAllocateDescriptorSets(vk_.device(), &ai, &set_), "vkAllocateDescriptorSets");
    const VkDescriptorBufferInfo ubo{camera_.handle(), 0, VK_WHOLE_SIZE}, ssbo{primitives_.handle(), 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet w[2]{{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    for (uint32_t i = 0; i < 2; i++) {
        w[i].dstSet = set_; w[i].dstBinding = 2 + i; w[i].descriptorCount = 1; w[i].descriptorType = types[2 + i];
        w[i].pBufferInfo = i ? &ssbo : &ubo;
    }
    vkUpdateDescriptorSets(vk_.device(), 2, w, 0, nullptr);
}

void RayTracer::createPipelines() {
    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PushConstants)};
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.setLayoutCount = 1; li.pSetLayouts = &setLayout_; li.pushConstantRangeCount = 1; li.pPushConstantRanges = &range;
    check(vkCreatePipelineLayout(vk_.device(), &li, nullptr, &layout_), "vkCreatePipelineLayout");
    auto build = [&](const uint32_t* code, size_t bytes, VkPipeline* out) {
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = bytes; mi.pCode = code;
        VkShaderModule m;
        check(vkCreateShaderModule(vk_.device(), &mi, nullptr, &m), "vkCreateShaderModule");
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.layout = layout_;
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", nullptr};
        const VkResult r = vkCreateComputePipelines(vk_.device(), VK_NULL_HANDLE, 1, &ci, nullptr, out);
        vkDestroyShaderModule(vk_.device(), m, nullptr);
        check(r, "vkCreateComputePipelines");
    };
    build(kTraceSpv, sizeof kTraceSpv, &tracePipeline_);
    build(kTonemapSpv, sizeof kTonemapSpv, &tonemapPipeline_);
}

void RayTracer::writeImageDescriptors() {
    const VkDescriptorImageInfo info[] = {{VK_NULL_HANDLE, accumImage_.view(), VK_IMAGE_LAYOUT_GENERAL},
                                          {VK_NULL_HANDLE, display_.view(), VK_IMAGE_LAYOUT_GENERAL},
                                          {sampler_, heightImage_.view(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    std::vector<VkWriteDescriptorSet> w;
    for (uint32_t i = 0; i < 3; i++) {
        if (!info[i].imageView) continue;
        VkWriteDescriptorSet s{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        s.dstSet = set_; s.dstBinding = i == 2 ? 4 : i; s.descriptorCount = 1; s.pImageInfo = &info[i];
        s.descriptorType = i == 2 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        w.push_back(s);
    }
    vkUpdateDescriptorSets(vk_.device(), static_cast<uint32_t>(w.size()), w.data(), 0, nullptr);
}

void RayTracer::resize(uint32_t w, uint32_t h) {
    const uint32_t limit = vk_.properties().limits.maxImageDimension2D;
    w = std::clamp(w, 1u, limit); h = std::clamp(h, 1u, limit);
    if (display_.handle() && w == width() && h == height()) return;
    vk_.waitIdle();
    accumImage_ = Image(); display_ = Image(); // free first: peak memory matters on phones
    accumImage_ = Image(vk_, w, h, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT);
    display_ = Image(vk_, w, h, VK_FORMAT_R8G8B8A8_UNORM,
                     VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    writeImageDescriptors();
    VkCommandBuffer cmd = vk_.begin();
    accumImage_.transition(cmd, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
    display_.transition(cmd, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
                        VK_ACCESS_TRANSFER_WRITE_BIT);
    const VkClearColorValue ink{{0.075f, 0.078f, 0.082f, 1.f}};
    const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(cmd, display_.handle(), VK_IMAGE_LAYOUT_GENERAL, &ink, 1, &all);
    display_.transition(cmd, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
    vk_.submitAndWait();
}

void RayTracer::setCamera(const CameraUBO& u) { std::memcpy(camera_.mapped(), &u, sizeof u); }
void RayTracer::setPrimitives(const std::vector<Primitive>& p) {
    std::memcpy(primitives_.mapped(), p.data(), sizeof(Primitive) * std::min<size_t>(p.size(), kMaxPrimitives));
}

void RayTracer::setHeightmap(const Heightmap& h) {
    if (heightImage_.width() != h.size) {
        vk_.waitIdle();
        heightImage_ = Image();
        heightImage_ = Image(vk_, h.size, h.size, heightFormat_, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        writeImageDescriptors();
    }
    Buffer staging(vk_, h.data.size() * 2, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    auto* out = static_cast<uint16_t*>(staging.mapped());
    if (heightFormat_ == VK_FORMAT_R16_UNORM) std::memcpy(out, h.data.data(), h.data.size() * 2);
    else for (size_t i = 0; i < h.data.size(); i++) out[i] = halfFromUnit(h.data[i] / 65535.f);
    VkCommandBuffer cmd = vk_.begin();
    heightImage_.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy c{};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; c.imageExtent = {h.size, h.size, 1};
    vkCmdCopyBufferToImage(cmd, staging.handle(), heightImage_.handle(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    heightImage_.transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    vk_.submitAndWait();
}

void RayTracer::recordCommandBuffer(VkCommandBuffer cmd, const Work& w) {
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &set_, 0, nullptr);
    auto dispatch = [&](uint32_t x, uint32_t y, uint32_t tw, uint32_t th) {
        const PushConstants pc{w.width, w.height, x, y, w.sample, w.bounces, w.seed, w.sample == 0 ? 1u : 0u};
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, &pc);
        vkCmdDispatch(cmd, (tw + 7) / 8, (th + 7) / 8, 1);
    };
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, tracePipeline_);
    for (const Tile& t : w.tiles) dispatch(t.x, t.y, t.w, t.h);
    accumImage_.transition(cmd, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, tonemapPipeline_);
    // At full size each tile is resolved as it lands, so the drag preview stays visible under tiles still to come.
    if (w.resolveAll) dispatch(0, 0, width(), height());
    else if (w.width == width() && w.height == height()) for (const Tile& t : w.tiles) dispatch(t.x, t.y, t.w, t.h);
    display_.transition(cmd, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                        VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT);
}

void RayTracer::recordBlit(VkCommandBuffer cmd, VkImage target) {
    imageBarrier(cmd, target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                 VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageBlit b{};
    b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    b.srcOffsets[1] = {static_cast<int32_t>(width()), static_cast<int32_t>(height()), 1};
    b.dstOffsets[1] = {static_cast<int32_t>(vk_.extent().width), static_cast<int32_t>(vk_.extent().height), 1};
    vkCmdBlitImage(cmd, display_.handle(), VK_IMAGE_LAYOUT_GENERAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    imageBarrier(cmd, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_TRANSFER_BIT,
                 VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0);
}

double RayTracer::render(const Work& work) {
    const VkImage target = vk_.acquire();
    VkCommandBuffer cmd = vk_.begin();
    if (queries_) {
        vkCmdResetQueryPool(cmd, queries_, 0, 2);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries_, 0);
    }
    recordCommandBuffer(cmd, work);
    if (queries_) vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, queries_, 1);
    if (target) recordBlit(cmd, target);
    const auto start = std::chrono::steady_clock::now();
    vk_.submitAndWait();
    if (queries_) {
        uint64_t t[2]{};
        if (vkGetQueryPoolResults(vk_.device(), queries_, 0, 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
            return static_cast<double>((t[1] - t[0]) & vk_.timestampMask()) * vk_.properties().limits.timestampPeriod * 1e-6;
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void RayTracer::present() {
    if (!display_.handle()) return;
    const VkImage target = vk_.acquire();
    if (!target) return;
    recordBlit(vk_.begin(), target);
    vk_.submitAndWait();
}

std::vector<uint8_t> RayTracer::readDisplay() {
    if (!display_.handle()) return {};
    Buffer out(vk_, static_cast<VkDeviceSize>(width()) * height() * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
    VkCommandBuffer cmd = vk_.begin();
    VkBufferImageCopy c{};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; c.imageExtent = {width(), height(), 1};
    vkCmdCopyImageToBuffer(cmd, display_.handle(), VK_IMAGE_LAYOUT_GENERAL, out.handle(), 1, &c);
    VkBufferMemoryBarrier b{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.buffer = out.handle(); b.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &b, 0, nullptr);
    vk_.submitAndWait();
    const auto* p = static_cast<const uint8_t*>(out.mapped());
    return {p, p + out.size()};
}

} // namespace chalbi
