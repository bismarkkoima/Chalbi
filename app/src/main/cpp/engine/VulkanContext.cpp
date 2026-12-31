#include "VulkanContext.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef __ANDROID__
#include <android/log.h>
#include <android/native_window.h>
#include <vulkan/vulkan_android.h>
#endif

namespace chalbi {

VulkanError::VulkanError(const char* what, VkResult r)
    : std::runtime_error(std::string(what) + " failed (VkResult " + std::to_string(r) + ")"), code(r) {}
void check(VkResult r, const char* what) { if (r != VK_SUCCESS) throw VulkanError(what, r); }

#ifdef __ANDROID__
void logInfo(const std::string& s) { __android_log_write(ANDROID_LOG_INFO, "Chalbi3D", s.c_str()); }
void logError(const std::string& s) { __android_log_write(ANDROID_LOG_ERROR, "Chalbi3D", s.c_str()); }
#else
void logInfo(const std::string& s) { std::fprintf(stderr, "[info] %s\n", s.c_str()); }
void logError(const std::string& s) { std::fprintf(stderr, "[error] %s\n", s.c_str()); }
#endif

static std::string version(uint32_t v) {
    return std::to_string(VK_VERSION_MAJOR(v)) + "." + std::to_string(VK_VERSION_MINOR(v)) + "." +
           std::to_string(VK_VERSION_PATCH(v));
}

VulkanContext::VulkanContext(bool validation) {
    try {
        createInstance(validation);
        pickDevice();
        createDevice();
    } catch (...) {
        destroyAll();
        throw;
    }
}
VulkanContext::~VulkanContext() { destroyAll(); }

void VulkanContext::destroyAll() {
    if (device_) {
        vkDeviceWaitIdle(device_);
        detachWindow();
        if (acquired_) vkDestroySemaphore(device_, acquired_, nullptr);
        if (fence_) vkDestroyFence(device_, fence_, nullptr);
        if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    if (messenger_) {
        auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy) destroy(instance_, messenger_, nullptr);
        messenger_ = VK_NULL_HANDLE;
    }
    if (instance_) vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
}

VkBool32 VulkanContext::onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
                                  const VkDebugUtilsMessengerCallbackDataEXT* data, void* self) {
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) static_cast<VulkanContext*>(self)->validationErrors_++;
    logError(data->pMessage);
    return VK_FALSE;
}

void VulkanContext::createInstance(bool validation) {
    std::vector<const char*> layers, exts;
#ifdef __ANDROID__
    exts = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
#endif
    bool debugUtils = false;
    if (validation) {
        constexpr const char* kLayer = "VK_LAYER_KHRONOS_validation";
        uint32_t n = 0;
        vkEnumerateInstanceLayerProperties(&n, nullptr);
        std::vector<VkLayerProperties> found(n);
        vkEnumerateInstanceLayerProperties(&n, found.data());
        for (uint32_t i = 0; i < n; i++)
            if (!std::strcmp(found[i].layerName, kLayer)) layers.push_back(kLayer);
        for (const char* layer : {static_cast<const char*>(nullptr), layers.empty() ? nullptr : kLayer}) {
            vkEnumerateInstanceExtensionProperties(layer, &n, nullptr);
            std::vector<VkExtensionProperties> ext(n);
            vkEnumerateInstanceExtensionProperties(layer, &n, ext.data());
            for (uint32_t i = 0; i < n; i++)
                debugUtils |= !std::strcmp(ext[i].extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }
        if (debugUtils) exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Chalbi 3D";
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    ci.enabledLayerCount = static_cast<uint32_t>(layers.size());
    ci.ppEnabledLayerNames = layers.data();
    ci.enabledExtensionCount = static_cast<uint32_t>(exts.size());
    ci.ppEnabledExtensionNames = exts.data();
    check(vkCreateInstance(&ci, nullptr, &instance_), "vkCreateInstance");
    if (debugUtils) {
        VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
        mi.pfnUserCallback = onMessage;
        mi.pUserData = this;
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
        if (create) create(instance_, &mi, nullptr, &messenger_);
    }
}

void VulkanContext::pickDevice() {
    uint32_t n = 0;
    check(vkEnumeratePhysicalDevices(instance_, &n, nullptr), "vkEnumeratePhysicalDevices");
    std::vector<VkPhysicalDevice> devices(n);
    if (n) check(vkEnumeratePhysicalDevices(instance_, &n, devices.data()), "vkEnumeratePhysicalDevices");
    int bestScore = -1;
    for (VkPhysicalDevice d : devices) {
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qs(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(d, &p);
        for (uint32_t q = 0; q < qn; q++) {
            constexpr VkQueueFlags kNeed = VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT; // graphics: vkCmdBlitImage
            if ((qs[q].queueFlags & kNeed) != kNeed) continue;
            int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 1;
            if (score > bestScore) {
                bestScore = score; physical_ = d; family_ = q; props_ = p; timestampBits_ = qs[q].timestampValidBits;
            }
            break;
        }
    }
    if (!physical_)
        throw std::runtime_error(n ? "This device's GPU has no combined graphics and compute queue."
                                   : "No Vulkan GPU driver was found on this device.");
    const auto& l = props_.limits;
    char hex[16];
    std::snprintf(hex, sizeof hex, "0x%04X", props_.vendorID);
    diagnostics_ = std::string("GPU: ") + props_.deviceName + "\nVendor: " + hex + "  Driver: " +
                   std::to_string(props_.driverVersion) + "\nVulkan: " + version(props_.apiVersion) +
                   "\nWorkgroup limit: " + std::to_string(l.maxComputeWorkGroupInvocations) + " (" +
                   std::to_string(l.maxComputeWorkGroupSize[0]) + "x" + std::to_string(l.maxComputeWorkGroupSize[1]) +
                   ")\nLargest image: " + std::to_string(l.maxImageDimension2D) +
                   "\nGPU timing: " + (timestampBits_ ? "yes" : "no, using CPU clock");
    logInfo(diagnostics_);
    if (l.maxComputeWorkGroupInvocations < 64 || l.maxComputeWorkGroupSize[0] < 8 || l.maxComputeWorkGroupSize[1] < 8)
        throw std::runtime_error("This GPU can't run 8x8 compute workgroups.\n" + diagnostics_);
}

void VulkanContext::createDevice() {
    float priority = 1.f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family_; qi.queueCount = 1; qi.pQueuePriorities = &priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi;
#ifdef __ANDROID__
    const char* ext = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    di.enabledExtensionCount = 1; di.ppEnabledExtensionNames = &ext;
#endif
    check(vkCreateDevice(physical_, &di, nullptr, &device_), "vkCreateDevice");
    vkGetDeviceQueue(device_, family_, 0, &queue_);
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; pi.queueFamilyIndex = family_;
    check(vkCreateCommandPool(device_, &pi, nullptr, &pool_), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool_; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = 1;
    check(vkAllocateCommandBuffers(device_, &ai, &cmd_), "vkAllocateCommandBuffers");
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    check(vkCreateFence(device_, &fi, nullptr, &fence_), "vkCreateFence");
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    check(vkCreateSemaphore(device_, &si, nullptr, &acquired_), "vkCreateSemaphore");
}

VkCommandBuffer VulkanContext::begin() {
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(cmd_, &bi), "vkBeginCommandBuffer");
    return cmd_;
}

void VulkanContext::submitAndWait() {
    check(vkEndCommandBuffer(cmd_), "vkEndCommandBuffer");
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1; si.pCommandBuffers = &cmd_;
    if (imagePending_) {
        si.waitSemaphoreCount = 1; si.pWaitSemaphores = &acquired_; si.pWaitDstStageMask = &stage;
        si.signalSemaphoreCount = 1; si.pSignalSemaphores = &rendered_[imageIndex_];
    }
    check(vkQueueSubmit(queue_, 1, &si, fence_), "vkQueueSubmit");
    if (imagePending_) {
        imagePending_ = false;
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &rendered_[imageIndex_];
        pi.swapchainCount = 1; pi.pSwapchains = &swapchain_; pi.pImageIndices = &imageIndex_;
        VkResult r = vkQueuePresentKHR(queue_, &pi);
        // Android reports SUBOPTIMAL for as long as the screen is rotated; only OUT_OF_DATE needs a rebuild.
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) swapchainStale_ = true;
        else if (r != VK_SUBOPTIMAL_KHR) check(r, "vkQueuePresentKHR");
    }
    // Generous because some drivers finish compiling the shaders during the first frame.
    check(vkWaitForFences(device_, 1, &fence_, VK_TRUE, 30'000'000'000ull), "vkWaitForFences");
    check(vkResetFences(device_, 1, &fence_), "vkResetFences");
}
void VulkanContext::waitIdle() { vkDeviceWaitIdle(device_); }

void VulkanContext::attachWindow(ANativeWindow* window) {
#ifdef __ANDROID__
    detachWindow();
    VkAndroidSurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    si.window = window;
    check(vkCreateAndroidSurfaceKHR(instance_, &si, nullptr, &surface_), "vkCreateAndroidSurfaceKHR");
    VkBool32 ok = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(physical_, family_, surface_, &ok);
    if (!ok) throw std::runtime_error("This GPU queue can't draw to the screen.");
    createSwapchain();
#else
    (void)window;
#endif
}

void VulkanContext::detachWindow() {
    destroySwapchain();
    if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
}

void VulkanContext::createSwapchain() {
    VkSurfaceCapabilitiesKHR caps;
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0) return;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        throw std::runtime_error("This GPU can't copy images to the screen.");
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, formats.data());
    if (formats.empty()) throw std::runtime_error("The screen offers no pixel formats.");
    VkSurfaceFormatKHR format = formats[0];
    for (auto f : formats) // tonemap.comp already writes sRGB-encoded values
        if (f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM) { format = f; break; }
    extent_ = caps.currentExtent;
    if (extent_.width == UINT32_MAX) extent_ = {1080, 1920};
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = surface_;
    ci.minImageCount = std::max(caps.minImageCount, 3u);
    if (caps.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
    ci.imageFormat = format.format; ci.imageColorSpace = format.colorSpace;
    ci.imageExtent = extent_; ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                      : caps.currentTransform;
    for (auto a : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                   VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
        if (caps.supportedCompositeAlpha & a) { ci.compositeAlpha = a; break; }
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    check(vkCreateSwapchainKHR(device_, &ci, nullptr, &swapchain_), "vkCreateSwapchainKHR");
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, nullptr);
    images_.resize(n);
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, images_.data());
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    rendered_.resize(n, VK_NULL_HANDLE);
    for (auto& s : rendered_) check(vkCreateSemaphore(device_, &si, nullptr, &s), "vkCreateSemaphore");
    swapchainStale_ = false;
}

void VulkanContext::destroySwapchain() {
    if (!device_) return;
    vkDeviceWaitIdle(device_);
    for (auto s : rendered_) if (s) vkDestroySemaphore(device_, s, nullptr);
    rendered_.clear(); images_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
}

VkImage VulkanContext::acquire() {
    if (surface_ && (swapchainStale_ || !swapchain_)) { destroySwapchain(); createSwapchain(); }
    if (!swapchain_) return VK_NULL_HANDLE;
    VkResult r = vkAcquireNextImageKHR(device_, swapchain_, 1'000'000'000ull, acquired_, VK_NULL_HANDLE, &imageIndex_);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) { swapchainStale_ = true; return VK_NULL_HANDLE; }
    if (r == VK_TIMEOUT || r == VK_NOT_READY) return VK_NULL_HANDLE;
    if (r != VK_SUBOPTIMAL_KHR) check(r, "vkAcquireNextImageKHR");
    imagePending_ = true;
    return images_[imageIndex_];
}

} // namespace chalbi
