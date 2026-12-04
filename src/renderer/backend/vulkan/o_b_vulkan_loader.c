#include "renderer/backend/vulkan/o_b_vulkan_loader.h"

#include "o_log.h"

/* Global */
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr;

/* Instance */
PFN_vkCreateInstance vkCreateInstance;
PFN_vkDestroyInstance vkDestroyInstance;
PFN_vkEnumerateInstanceExtensionProperties vkEnumerateInstanceExtensionProperties;
PFN_vkEnumerateInstanceLayerProperties vkEnumerateInstanceLayerProperties;
PFN_vkEnumeratePhysicalDevices vkEnumeratePhysicalDevices;
PFN_vkGetPhysicalDeviceProperties vkGetPhysicalDeviceProperties;
PFN_vkGetPhysicalDeviceProperties2 vkGetPhysicalDeviceProperties2;
PFN_vkGetPhysicalDeviceFeatures2 vkGetPhysicalDeviceFeatures2;
PFN_vkGetPhysicalDeviceExternalSemaphoreProperties vkGetPhysicalDeviceExternalSemaphoreProperties;
PFN_vkEnumerateDeviceExtensionProperties vkEnumerateDeviceExtensionProperties;
PFN_vkGetPhysicalDeviceQueueFamilyProperties vkGetPhysicalDeviceQueueFamilyProperties;

PFN_vkCreateDevice vkCreateDevice;

PFN_vkGetPhysicalDeviceSurfaceSupportKHR vkGetPhysicalDeviceSurfaceSupportKHR;
PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR vkGetPhysicalDeviceSurfaceCapabilitiesKHR;
PFN_vkGetPhysicalDeviceSurfaceFormatsKHR vkGetPhysicalDeviceSurfaceFormatsKHR;
PFN_vkGetPhysicalDeviceSurfacePresentModesKHR vkGetPhysicalDeviceSurfacePresentModesKHR;

PFN_vkCreateWin32SurfaceKHR vkCreateWin32SurfaceKHR;
PFN_vkDestroySurfaceKHR vkDestroySurfaceKHR;

/* Device */
PFN_vkDestroyDevice vkDestroyDevice;
PFN_vkGetDeviceQueue vkGetDeviceQueue;
PFN_vkDeviceWaitIdle vkDeviceWaitIdle;

PFN_vkCreateSwapchainKHR vkCreateSwapchainKHR;
PFN_vkDestroySwapchainKHR vkDestroySwapchainKHR;
PFN_vkGetSwapchainImagesKHR vkGetSwapchainImagesKHR;
PFN_vkAcquireNextImageKHR vkAcquireNextImageKHR;

PFN_vkQueueSubmit vkQueueSubmit;
PFN_vkQueuePresentKHR vkQueuePresentKHR;
PFN_vkQueueWaitIdle vkQueueWaitIdle;

PFN_vkCreateSemaphore vkCreateSemaphore;
PFN_vkDestroySemaphore vkDestroySemaphore;
PFN_vkImportSemaphoreWin32HandleKHR vkImportSemaphoreWin32HandleKHR;
PFN_vkCreateFence vkCreateFence;
PFN_vkDestroyFence vkDestroyFence;
PFN_vkWaitForFences vkWaitForFences;
PFN_vkResetFences vkResetFences;

PFN_vkCreateCommandPool vkCreateCommandPool;
PFN_vkDestroyCommandPool vkDestroyCommandPool;
PFN_vkResetCommandPool vkResetCommandPool;
PFN_vkResetCommandBuffer vkResetCommandBuffer;
PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers;
PFN_vkFreeCommandBuffers vkFreeCommandBuffers;

PFN_vkBeginCommandBuffer vkBeginCommandBuffer;
PFN_vkEndCommandBuffer vkEndCommandBuffer;
PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier;
PFN_vkCmdClearColorImage vkCmdClearColorImage;

/* Buffer management */
PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties;
PFN_vkCreateBuffer vkCreateBuffer;
PFN_vkDestroyBuffer vkDestroyBuffer;
PFN_vkCreateImage vkCreateImage;
PFN_vkDestroyImage vkDestroyImage;
PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements;
PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements;
PFN_vkAllocateMemory vkAllocateMemory;
PFN_vkFreeMemory vkFreeMemory;
PFN_vkBindBufferMemory vkBindBufferMemory;
PFN_vkBindImageMemory vkBindImageMemory;
PFN_vkMapMemory vkMapMemory;
PFN_vkUnmapMemory vkUnmapMemory;
PFN_vkFlushMappedMemoryRanges vkFlushMappedMemoryRanges;
PFN_vkCmdCopyBuffer vkCmdCopyBuffer;
PFN_vkCmdCopyImage vkCmdCopyImage;
PFN_vkCmdCopyBufferToImage vkCmdCopyBufferToImage;

/* Shader management */
PFN_vkCreateShaderModule vkCreateShaderModule;
PFN_vkDestroyShaderModule vkDestroyShaderModule;

/* Render pass */
PFN_vkCreateRenderPass vkCreateRenderPass;
PFN_vkDestroyRenderPass vkDestroyRenderPass;

/* Image views */
PFN_vkCreateImageView vkCreateImageView;
PFN_vkDestroyImageView vkDestroyImageView;

/* Framebuffers */
PFN_vkCreateFramebuffer vkCreateFramebuffer;
PFN_vkDestroyFramebuffer vkDestroyFramebuffer;

/* Pipeline */
PFN_vkCreatePipelineLayout vkCreatePipelineLayout;
PFN_vkDestroyPipelineLayout vkDestroyPipelineLayout;
PFN_vkCreateGraphicsPipelines vkCreateGraphicsPipelines;
PFN_vkDestroyPipeline vkDestroyPipeline;

/* Render pass commands */
PFN_vkCmdBeginRenderPass vkCmdBeginRenderPass;
PFN_vkCmdEndRenderPass vkCmdEndRenderPass;
PFN_vkCmdBindPipeline vkCmdBindPipeline;
PFN_vkCmdBindVertexBuffers vkCmdBindVertexBuffers;
PFN_vkCmdBindIndexBuffer vkCmdBindIndexBuffer;
PFN_vkCmdSetViewport vkCmdSetViewport;
PFN_vkCmdSetScissor vkCmdSetScissor;
PFN_vkCmdDraw vkCmdDraw;
PFN_vkCmdDrawIndexed vkCmdDrawIndexed;
PFN_vkCmdPushConstants vkCmdPushConstants;

static void *vk_get_global_proc(const char *name) {
    if (!vkGetInstanceProcAddr) {
        return NULL;
    }
    return (void *)vkGetInstanceProcAddr(VK_NULL_HANDLE, name);
}

void *vk_get_instance_proc(VkInstance instance, const char *name) {
    if (!vkGetInstanceProcAddr) {
        return NULL;
    }
    return (void *)vkGetInstanceProcAddr(instance, name);
}

void *vk_get_device_proc(VkDevice device, const char *name) {
    if (!vkGetDeviceProcAddr) {
        return NULL;
    }
    return (void *)vkGetDeviceProcAddr(device, name);
}

bool vk_load_instance_fns(VkInstance instance) {
    vkDestroyInstance = (PFN_vkDestroyInstance)vk_get_instance_proc(instance, "vkDestroyInstance");
    vkEnumeratePhysicalDevices = (PFN_vkEnumeratePhysicalDevices)vk_get_instance_proc(instance, "vkEnumeratePhysicalDevices");
    vkGetPhysicalDeviceProperties = (PFN_vkGetPhysicalDeviceProperties)vk_get_instance_proc(instance, "vkGetPhysicalDeviceProperties");
    vkGetPhysicalDeviceProperties2 = (PFN_vkGetPhysicalDeviceProperties2)vk_get_instance_proc(instance, "vkGetPhysicalDeviceProperties2");
    vkGetPhysicalDeviceFeatures2 = (PFN_vkGetPhysicalDeviceFeatures2)vk_get_instance_proc(instance, "vkGetPhysicalDeviceFeatures2");
    vkGetPhysicalDeviceExternalSemaphoreProperties = (PFN_vkGetPhysicalDeviceExternalSemaphoreProperties)vk_get_instance_proc(instance, "vkGetPhysicalDeviceExternalSemaphoreProperties");
    vkEnumerateDeviceExtensionProperties = (PFN_vkEnumerateDeviceExtensionProperties)vk_get_instance_proc(instance, "vkEnumerateDeviceExtensionProperties");
    vkGetPhysicalDeviceQueueFamilyProperties = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)vk_get_instance_proc(instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    vkCreateDevice = (PFN_vkCreateDevice)vk_get_instance_proc(instance, "vkCreateDevice");
    vkGetPhysicalDeviceMemoryProperties = (PFN_vkGetPhysicalDeviceMemoryProperties)vk_get_instance_proc(instance, "vkGetPhysicalDeviceMemoryProperties");

    vkCreateWin32SurfaceKHR = (PFN_vkCreateWin32SurfaceKHR)vk_get_instance_proc(instance, "vkCreateWin32SurfaceKHR");
    vkDestroySurfaceKHR = (PFN_vkDestroySurfaceKHR)vk_get_instance_proc(instance, "vkDestroySurfaceKHR");

    vkGetPhysicalDeviceSurfaceSupportKHR = (PFN_vkGetPhysicalDeviceSurfaceSupportKHR)vk_get_instance_proc(instance, "vkGetPhysicalDeviceSurfaceSupportKHR");
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR = (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)vk_get_instance_proc(instance, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    vkGetPhysicalDeviceSurfaceFormatsKHR = (PFN_vkGetPhysicalDeviceSurfaceFormatsKHR)vk_get_instance_proc(instance, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    vkGetPhysicalDeviceSurfacePresentModesKHR = (PFN_vkGetPhysicalDeviceSurfacePresentModesKHR)vk_get_instance_proc(instance, "vkGetPhysicalDeviceSurfacePresentModesKHR");

    return vkDestroyInstance && vkEnumeratePhysicalDevices && vkGetPhysicalDeviceProperties && vkGetPhysicalDeviceFeatures2 &&
           vkGetPhysicalDeviceExternalSemaphoreProperties &&
           vkGetPhysicalDeviceQueueFamilyProperties && vkCreateDevice &&
           vkCreateWin32SurfaceKHR && vkDestroySurfaceKHR && vkGetPhysicalDeviceSurfaceSupportKHR &&
           vkGetPhysicalDeviceSurfaceCapabilitiesKHR && vkGetPhysicalDeviceSurfaceFormatsKHR && vkGetPhysicalDeviceSurfacePresentModesKHR &&
           vkGetPhysicalDeviceMemoryProperties;
}

bool vk_load_device_fns(VkDevice device) {
    vkDestroyDevice = (PFN_vkDestroyDevice)vk_get_device_proc(device, "vkDestroyDevice");
    vkGetDeviceQueue = (PFN_vkGetDeviceQueue)vk_get_device_proc(device, "vkGetDeviceQueue");
    vkDeviceWaitIdle = (PFN_vkDeviceWaitIdle)vk_get_device_proc(device, "vkDeviceWaitIdle");

    vkCreateSwapchainKHR = (PFN_vkCreateSwapchainKHR)vk_get_device_proc(device, "vkCreateSwapchainKHR");
    vkDestroySwapchainKHR = (PFN_vkDestroySwapchainKHR)vk_get_device_proc(device, "vkDestroySwapchainKHR");
    vkGetSwapchainImagesKHR = (PFN_vkGetSwapchainImagesKHR)vk_get_device_proc(device, "vkGetSwapchainImagesKHR");
    vkAcquireNextImageKHR = (PFN_vkAcquireNextImageKHR)vk_get_device_proc(device, "vkAcquireNextImageKHR");

    vkQueueSubmit = (PFN_vkQueueSubmit)vk_get_device_proc(device, "vkQueueSubmit");
    vkQueuePresentKHR = (PFN_vkQueuePresentKHR)vk_get_device_proc(device, "vkQueuePresentKHR");
    vkQueueWaitIdle = (PFN_vkQueueWaitIdle)vk_get_device_proc(device, "vkQueueWaitIdle");

    vkCreateSemaphore = (PFN_vkCreateSemaphore)vk_get_device_proc(device, "vkCreateSemaphore");
    vkDestroySemaphore = (PFN_vkDestroySemaphore)vk_get_device_proc(device, "vkDestroySemaphore");
    vkImportSemaphoreWin32HandleKHR = (PFN_vkImportSemaphoreWin32HandleKHR)vk_get_device_proc(device, "vkImportSemaphoreWin32HandleKHR");
    vkCreateFence = (PFN_vkCreateFence)vk_get_device_proc(device, "vkCreateFence");
    vkDestroyFence = (PFN_vkDestroyFence)vk_get_device_proc(device, "vkDestroyFence");
    vkWaitForFences = (PFN_vkWaitForFences)vk_get_device_proc(device, "vkWaitForFences");
    vkResetFences = (PFN_vkResetFences)vk_get_device_proc(device, "vkResetFences");

    vkCreateCommandPool = (PFN_vkCreateCommandPool)vk_get_device_proc(device, "vkCreateCommandPool");
    vkDestroyCommandPool = (PFN_vkDestroyCommandPool)vk_get_device_proc(device, "vkDestroyCommandPool");
    vkResetCommandPool = (PFN_vkResetCommandPool)vk_get_device_proc(device, "vkResetCommandPool");
    vkResetCommandBuffer = (PFN_vkResetCommandBuffer)vk_get_device_proc(device, "vkResetCommandBuffer");
    vkAllocateCommandBuffers = (PFN_vkAllocateCommandBuffers)vk_get_device_proc(device, "vkAllocateCommandBuffers");
    vkFreeCommandBuffers = (PFN_vkFreeCommandBuffers)vk_get_device_proc(device, "vkFreeCommandBuffers");

    vkBeginCommandBuffer = (PFN_vkBeginCommandBuffer)vk_get_device_proc(device, "vkBeginCommandBuffer");
    vkEndCommandBuffer = (PFN_vkEndCommandBuffer)vk_get_device_proc(device, "vkEndCommandBuffer");
    vkCmdPipelineBarrier = (PFN_vkCmdPipelineBarrier)vk_get_device_proc(device, "vkCmdPipelineBarrier");
    vkCmdClearColorImage = (PFN_vkCmdClearColorImage)vk_get_device_proc(device, "vkCmdClearColorImage");

    /* Buffer management functions */
    vkCreateBuffer = (PFN_vkCreateBuffer)vk_get_device_proc(device, "vkCreateBuffer");
    vkDestroyBuffer = (PFN_vkDestroyBuffer)vk_get_device_proc(device, "vkDestroyBuffer");
    vkCreateImage = (PFN_vkCreateImage)vk_get_device_proc(device, "vkCreateImage");
    vkDestroyImage = (PFN_vkDestroyImage)vk_get_device_proc(device, "vkDestroyImage");
    vkGetBufferMemoryRequirements = (PFN_vkGetBufferMemoryRequirements)vk_get_device_proc(device, "vkGetBufferMemoryRequirements");
    vkGetImageMemoryRequirements = (PFN_vkGetImageMemoryRequirements)vk_get_device_proc(device, "vkGetImageMemoryRequirements");
    vkAllocateMemory = (PFN_vkAllocateMemory)vk_get_device_proc(device, "vkAllocateMemory");
    vkFreeMemory = (PFN_vkFreeMemory)vk_get_device_proc(device, "vkFreeMemory");
    vkBindBufferMemory = (PFN_vkBindBufferMemory)vk_get_device_proc(device, "vkBindBufferMemory");
    vkBindImageMemory = (PFN_vkBindImageMemory)vk_get_device_proc(device, "vkBindImageMemory");
    vkMapMemory = (PFN_vkMapMemory)vk_get_device_proc(device, "vkMapMemory");
    vkUnmapMemory = (PFN_vkUnmapMemory)vk_get_device_proc(device, "vkUnmapMemory");
    vkFlushMappedMemoryRanges = (PFN_vkFlushMappedMemoryRanges)vk_get_device_proc(device, "vkFlushMappedMemoryRanges");
    vkCmdCopyBuffer = (PFN_vkCmdCopyBuffer)vk_get_device_proc(device, "vkCmdCopyBuffer");
    vkCmdCopyImage = (PFN_vkCmdCopyImage)vk_get_device_proc(device, "vkCmdCopyImage");
    vkCmdCopyBufferToImage = (PFN_vkCmdCopyBufferToImage)vk_get_device_proc(device, "vkCmdCopyBufferToImage");

    /* Shader management functions */
    vkCreateShaderModule = (PFN_vkCreateShaderModule)vk_get_device_proc(device, "vkCreateShaderModule");
    vkDestroyShaderModule = (PFN_vkDestroyShaderModule)vk_get_device_proc(device, "vkDestroyShaderModule");

    /* Render pass */
    vkCreateRenderPass = (PFN_vkCreateRenderPass)vk_get_device_proc(device, "vkCreateRenderPass");
    vkDestroyRenderPass = (PFN_vkDestroyRenderPass)vk_get_device_proc(device, "vkDestroyRenderPass");

    /* Image views */
    vkCreateImageView = (PFN_vkCreateImageView)vk_get_device_proc(device, "vkCreateImageView");
    vkDestroyImageView = (PFN_vkDestroyImageView)vk_get_device_proc(device, "vkDestroyImageView");

    /* Framebuffers */
    vkCreateFramebuffer = (PFN_vkCreateFramebuffer)vk_get_device_proc(device, "vkCreateFramebuffer");
    vkDestroyFramebuffer = (PFN_vkDestroyFramebuffer)vk_get_device_proc(device, "vkDestroyFramebuffer");

    /* Pipeline */
    vkCreatePipelineLayout = (PFN_vkCreatePipelineLayout)vk_get_device_proc(device, "vkCreatePipelineLayout");
    vkDestroyPipelineLayout = (PFN_vkDestroyPipelineLayout)vk_get_device_proc(device, "vkDestroyPipelineLayout");
    vkCreateGraphicsPipelines = (PFN_vkCreateGraphicsPipelines)vk_get_device_proc(device, "vkCreateGraphicsPipelines");
    vkDestroyPipeline = (PFN_vkDestroyPipeline)vk_get_device_proc(device, "vkDestroyPipeline");

    /* Render pass commands */
    vkCmdBeginRenderPass = (PFN_vkCmdBeginRenderPass)vk_get_device_proc(device, "vkCmdBeginRenderPass");
    vkCmdEndRenderPass = (PFN_vkCmdEndRenderPass)vk_get_device_proc(device, "vkCmdEndRenderPass");
    vkCmdBindPipeline = (PFN_vkCmdBindPipeline)vk_get_device_proc(device, "vkCmdBindPipeline");
    vkCmdBindVertexBuffers = (PFN_vkCmdBindVertexBuffers)vk_get_device_proc(device, "vkCmdBindVertexBuffers");
    vkCmdBindIndexBuffer = (PFN_vkCmdBindIndexBuffer)vk_get_device_proc(device, "vkCmdBindIndexBuffer");
    vkCmdSetViewport = (PFN_vkCmdSetViewport)vk_get_device_proc(device, "vkCmdSetViewport");
    vkCmdSetScissor = (PFN_vkCmdSetScissor)vk_get_device_proc(device, "vkCmdSetScissor");
    vkCmdDraw = (PFN_vkCmdDraw)vk_get_device_proc(device, "vkCmdDraw");
    vkCmdDrawIndexed = (PFN_vkCmdDrawIndexed)vk_get_device_proc(device, "vkCmdDrawIndexed");
    vkCmdPushConstants = (PFN_vkCmdPushConstants)vk_get_device_proc(device, "vkCmdPushConstants");

    return vkDestroyDevice && vkGetDeviceQueue && vkCreateSwapchainKHR && vkGetSwapchainImagesKHR &&
           vkAcquireNextImageKHR && vkQueueSubmit && vkQueuePresentKHR && vkCreateSemaphore && vkDestroySemaphore &&
           vkImportSemaphoreWin32HandleKHR && vkCreateFence &&
           vkWaitForFences && vkResetFences && vkCreateCommandPool && vkResetCommandBuffer && vkAllocateCommandBuffers &&
           vkBeginCommandBuffer && vkEndCommandBuffer && vkCmdPipelineBarrier && vkCmdClearColorImage &&
           vkCreateBuffer && vkDestroyBuffer && vkGetBufferMemoryRequirements && vkAllocateMemory && vkFreeMemory && vkBindBufferMemory &&
           vkMapMemory && vkUnmapMemory && vkFlushMappedMemoryRanges && vkCmdCopyBuffer &&
           vkCreateShaderModule && vkDestroyShaderModule &&
           vkCreateRenderPass && vkDestroyRenderPass &&
           vkCreateImageView && vkDestroyImageView &&
           vkCreateFramebuffer && vkDestroyFramebuffer &&
           vkCreatePipelineLayout && vkDestroyPipelineLayout &&
           vkCreateGraphicsPipelines && vkDestroyPipeline &&
           vkCmdBeginRenderPass && vkCmdEndRenderPass &&
           vkCmdBindPipeline && vkCmdBindVertexBuffers && vkCmdBindIndexBuffer &&
           vkCmdSetViewport && vkCmdSetScissor &&
           vkCmdDraw && vkCmdDrawIndexed && vkCmdPushConstants;
}

bool vk_load_lib(HMODULE* vulkan_lib_handle) {
    *vulkan_lib_handle = LoadLibraryA("vulkan-1.dll");
    if (!*vulkan_lib_handle) {
        LOG_ERROR("failed to load vulkan-1.dll (Vulkan runtime not installed?)");
        return false;
    }

    vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)GetProcAddress(*vulkan_lib_handle, "vkGetInstanceProcAddr");
    vkGetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)GetProcAddress(*vulkan_lib_handle, "vkGetDeviceProcAddr");

    if (!vkGetInstanceProcAddr || !vkGetDeviceProcAddr) {
        LOG_ERROR("failed to get Vulkan proc address functions");
        return false;
    }

    vkCreateInstance = (PFN_vkCreateInstance)vk_get_global_proc("vkCreateInstance");
    vkEnumerateInstanceExtensionProperties = (PFN_vkEnumerateInstanceExtensionProperties)vk_get_global_proc("vkEnumerateInstanceExtensionProperties");
    vkEnumerateInstanceLayerProperties = (PFN_vkEnumerateInstanceLayerProperties)vk_get_global_proc("vkEnumerateInstanceLayerProperties");

    if (!vkCreateInstance || !vkEnumerateInstanceExtensionProperties) {
        LOG_ERROR("failed to load required Vulkan loader entry points");
        return false;
    }

    return true;
}
