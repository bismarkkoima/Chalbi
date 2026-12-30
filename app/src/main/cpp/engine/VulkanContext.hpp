#pragma once
#include <vulkan/vulkan.h>

#include <atomic>
#include <stdexcept>
#include <string>
#include <vector>

struct ANativeWindow;

namespace chalbi {

struct VulkanError : std::runtime_error {
    VkResult code;
    VulkanError(const char* what, VkResult r);
};
void check(VkResult r, const char* what);
void logInfo(const std::string& s);
void logError(const std::string& s);

// Instance, device, one compute+graphics queue, and (on a phone) the swapchain.
// Owned and used by the render thread only.
class VulkanContext {
public:
    explicit VulkanContext(bool validation);
    ~VulkanContext();
    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    VkPhysicalDevice physical() const { return physical_; }
    VkDevice device() const { return device_; }
    const VkPhysicalDeviceProperties& properties() const { return props_; }
    bool hasTimestamps() const { return timestampBits_ != 0; }
    uint64_t timestampMask() const { return timestampBits_ >= 64 ? ~0ull : (1ull << timestampBits_) - 1; }
    const std::string& diagnostics() const { return diagnostics_; }
    uint32_t validationErrors() const { return validationErrors_; }

    VkCommandBuffer begin();
    // Submits and waits. When an image was acquired, also presents it.
    void submitAndWait();
    void waitIdle();

    // Takes no ownership of the window; the caller keeps it alive until detachWindow().
    void attachWindow(ANativeWindow* window);
    void detachWindow();
    bool hasSwapchain() const { return swapchain_ != VK_NULL_HANDLE; }
    VkExtent2D extent() const { return extent_; }
    // Returns VK_NULL_HANDLE when this frame can't be shown; the swapchain is rebuilt for the next one.
    VkImage acquire();

private:
    void createInstance(bool validation);
    void pickDevice();
    void createDevice();
    void createSwapchain();
    void destroySwapchain();
    void destroyAll();
    static VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                    VkDebugUtilsMessageTypeFlagsEXT,
                                                    const VkDebugUtilsMessengerCallbackDataEXT* data, void* self);

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props_{};
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t family_ = 0, timestampBits_ = 0;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkSemaphore acquired_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    std::vector<VkImage> images_;
    std::vector<VkSemaphore> rendered_; // one per swapchain image
    VkExtent2D extent_{};
    uint32_t imageIndex_ = 0;
    bool imagePending_ = false, swapchainStale_ = false;
    std::string diagnostics_;
    std::atomic<uint32_t> validationErrors_{0};
};

} // namespace chalbi
