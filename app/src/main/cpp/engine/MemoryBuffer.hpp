#pragma once
#include "VulkanContext.hpp"

namespace chalbi {

// Move-only owner of a buffer and its memory. Host-visible buffers stay mapped.
class Buffer {
public:
    Buffer() = default;
    Buffer(const VulkanContext& vk, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible);
    ~Buffer() { reset(); }
    Buffer(Buffer&& o) noexcept { swap(o); }
    Buffer& operator=(Buffer&& o) noexcept { swap(o); return *this; }
    VkBuffer handle() const { return buffer_; }
    VkDeviceSize size() const { return size_; }
    void* mapped() const { return mapped_; }
    void reset();

private:
    void swap(Buffer& o) noexcept;
    VkDevice device_ = VK_NULL_HANDLE;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkDeviceSize size_ = 0;
    void* mapped_ = nullptr;
};

// Move-only owner of a device-local 2D image, its view and memory. Tracks its layout.
class Image {
public:
    Image() = default;
    Image(const VulkanContext& vk, uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage);
    ~Image() { reset(); }
    Image(Image&& o) noexcept { swap(o); }
    Image& operator=(Image&& o) noexcept { swap(o); return *this; }
    VkImage handle() const { return image_; }
    VkImageView view() const { return view_; }
    uint32_t width() const { return width_; }
    uint32_t height() const { return height_; }
    VkImageLayout layout() const { return layout_; }
    void transition(VkCommandBuffer cmd, VkImageLayout to, VkPipelineStageFlags srcStage, VkAccessFlags srcAccess,
                    VkPipelineStageFlags dstStage, VkAccessFlags dstAccess);
    void reset();

private:
    void swap(Image& o) noexcept;
    VkDevice device_ = VK_NULL_HANDLE;
    VkImage image_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    uint32_t width_ = 0, height_ = 0;
    VkImageLayout layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
};

void imageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags srcStage,
                  VkAccessFlags srcAccess, VkPipelineStageFlags dstStage, VkAccessFlags dstAccess);

} // namespace chalbi
