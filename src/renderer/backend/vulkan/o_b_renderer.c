#include "o_log.h"

#include "o_renderer.h"
#include "o_file.h"
#include "renderer/backend/vulkan/o_b_renderer_internal.h"
#include "core/o_typedefs.h"
#include "renderer/backend/vulkan/o_b_vulkan_loader.h"
#include "vulkan/vulkan_core.h"

#include <stdlib.h>
#include <string.h>

#define COUNT_OF(array) ((u32)(sizeof(array) / sizeof((array)[0])))

static const char *const k_instance_extensions[] = {
    VK_KHR_SURFACE_EXTENSION_NAME,
    VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
};

static const char *const k_device_extensions[] = {
    VK_KHR_SWAPCHAIN_EXTENSION_NAME,
    VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME,
    VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME,
    // VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME,
    // VK_KHR_SHADER_UNTYPED_POINTERS_EXTENSION_NAME,
    // VK_KHR_DEVICE_ADDRESS_COMMANDS_EXTENSION_NAME,
    // VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME
};

ORenderer g_renderer;

static bool create_fences(VkDevice device, VkFence *fences, size_t count) {
    VkFenceCreateInfo fci = {0};
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (u32 i = 0; i < count; i++) {
        VkResult vr = vkCreateFence(device, &fci, NULL, &fences[i]);
        if (vr != VK_SUCCESS) {
            LOG_ERROR("vkCreateFence[%u] failed (vr=%d)", (unsigned)i, (int)vr);
            return false;
        }
    }
    return true;
}

static bool create_command_buffers(VkDevice device, VkCommandPool cmdPool, VkCommandBuffer cmdBuffers[], size_t count) {
    VkCommandBufferAllocateInfo cbai;
    memset(&cbai, 0, sizeof(cbai));
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = cmdPool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = count;

    VkResult vr = vkAllocateCommandBuffers(device, &cbai, cmdBuffers);
    if (vr != VK_SUCCESS) {
        LOG_ERROR("vkAllocateCommandBuffers failed (vr=%d)", (int)vr);
        return false;
    }

    return true;
}

static bool create_command_pool(VkDevice device, u32 queueFamilyIndex, VkCommandPool* cmdPool) {
    VkCommandPoolCreateInfo cpci;
    memset(&cpci, 0, sizeof(cpci));
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = queueFamilyIndex;

    VkResult vr = vkCreateCommandPool(device, &cpci, NULL, cmdPool);
    if (vr != VK_SUCCESS || *cmdPool == VK_NULL_HANDLE) {
        LOG_ERROR("vkCreateCommandPool failed (vr=%d)", (int)vr);
        return false;
    }
    return true;
}

static bool device_has_extensions(VkPhysicalDevice device, const char *deviceName, const char *const *names, u32 count) {
    if (count == 0) return true;
    u32 available = 0;
    if (vkEnumerateDeviceExtensionProperties(device, NULL, &available, NULL) != VK_SUCCESS) return false;
    VkExtensionProperties *props = calloc(available, sizeof *props);
    if (!props) return false;
    vkEnumerateDeviceExtensionProperties(device, NULL, &available, props);

    bool all_found = true;
    for (u32 i = 0; i < count; i++) {
        bool found = false;
        for (u32 j = 0; j < available && !found; j++) found = strcmp(props[j].extensionName, names[i]) == 0;
        if (!found) LOG_WARN("%s: missing device extension %s", deviceName, names[i]);
        all_found = all_found && found;
    }
    free(props);
    return all_found;
}

static bool instance_has_extensions(const char *const *names, u32 count) {
    if (count == 0) return true;
    u32 nAvailExts = 0;
    if (vkEnumerateInstanceExtensionProperties(NULL, &nAvailExts, NULL) != VK_SUCCESS) return false;
    VkExtensionProperties *availExts = calloc(nAvailExts, sizeof *availExts);
    if (!availExts) return false;
    vkEnumerateInstanceExtensionProperties(NULL, &nAvailExts, availExts);

    bool all_found = true;
    for (u32 i = 0; i < count && all_found; i++) {
        bool found = false;
        for (u32 j = 0; j < nAvailExts && !found; j++) found = strcmp(availExts[j].extensionName, names[i]) == 0;
        all_found = found;
        if (!found) LOG_ERROR("required Vulkan instance extension not available: %s", names[i]);
    }
    free(availExts);
    return all_found;
}

static bool instance_has_requested_layers(const char *const *names, u32 count) {
    if (count == 0) return true;

    VkLayerProperties *availLayers = NULL;
    u32 nAvailLayers = 0;

    vkEnumerateInstanceLayerProperties(&nAvailLayers, NULL);
    if (nAvailLayers > 0) {
        availLayers = (VkLayerProperties *)calloc(nAvailLayers, sizeof(VkLayerProperties));
        if (availLayers) {
            vkEnumerateInstanceLayerProperties(&nAvailLayers, availLayers);
        }
    }

    bool all_found = true;
    for (u32 i = 0; i < count && all_found; i++) {
        bool found = false;
        for (u32 j = 0; j < nAvailLayers && !found; j++) found = strcmp(availLayers[j].layerName, names[i]) == 0;
        all_found = found;
        if (!found) LOG_ERROR("required Vulkan instance extension not available: %s", names[i]);
    }

    free(availLayers);
    return all_found;
}

static bool device_supports_d3d12_fence_import(VkPhysicalDevice device, const char *deviceName) {
    VkSemaphoreTypeCreateInfo timeline = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
    };
    VkPhysicalDeviceExternalSemaphoreInfo info = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO,
        .pNext = &timeline,
        .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT,
    };
    VkExternalSemaphoreProperties props = {.sType = VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES};
    vkGetPhysicalDeviceExternalSemaphoreProperties(device, &info, &props);

    bool ok = (props.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT) &&
              (props.compatibleHandleTypes & VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT);
    if (!ok) {
        LOG_WARN("%s: D3D12 fences cannot be imported as timeline semaphores (features=0x%x compatible=0x%x exportFrom=0x%x)",
                 deviceName, (unsigned)props.externalSemaphoreFeatures, (unsigned)props.compatibleHandleTypes,
                 (unsigned)props.exportFromImportedHandleTypes);
    }
    return ok;
}

static bool device_supports_required_features(VkPhysicalDevice device, const VkPhysicalDeviceProperties *props) {
    if (props->apiVersion < VK_API_VERSION_1_3) {
        LOG_WARN("%s: Vulkan %u.%u.%u, need 1.3", props->deviceName, VK_API_VERSION_MAJOR(props->apiVersion),
                 VK_API_VERSION_MINOR(props->apiVersion), VK_API_VERSION_PATCH(props->apiVersion));
        return false;
    }

    VkPhysicalDeviceVulkan13Features f13 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13};
    VkPhysicalDeviceFeatures2 f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12};
    vkGetPhysicalDeviceFeatures2(device, &f2);

    const struct { VkBool32 supported; const char *name; } required[] = {
        {f12.timelineSemaphore, "timelineSemaphore"},
        {f12.descriptorIndexing, "descriptorIndexing"},
        {f12.runtimeDescriptorArray, "runtimeDescriptorArray"},
        {f12.descriptorBindingPartiallyBound, "descriptorBindingPartiallyBound"},
        {f12.shaderSampledImageArrayNonUniformIndexing, "shaderSampledImageArrayNonUniformIndexing"},
        {f12.descriptorBindingSampledImageUpdateAfterBind, "descriptorBindingSampledImageUpdateAfterBind"},
        {f12.descriptorBindingStorageImageUpdateAfterBind, "descriptorBindingStorageImageUpdateAfterBind"},
        {f12.bufferDeviceAddress, "bufferDeviceAddress"},
        {f13.synchronization2, "synchronization2"},
        {f13.dynamicRendering, "dynamicRendering"},
    };

    bool ok = true;
    for (u32 i = 0; i < COUNT_OF(required); i++) {
        if (!required[i].supported) {
            LOG_WARN("%s: missing feature %s", props->deviceName, required[i].name);
            ok = false;
        }
    }
    return ok;
}

bool create_default_graphics_pipeline(ORenderer * renderer) {
    size_t dataSize = 0;
    file_read("src/shader/vert.glsl", NULL, &dataSize);
    u8 *vertSource = malloc(dataSize + 1);
    file_read("src/shader/vert.glsl", vertSource, &dataSize);
    vertSource[dataSize] = '\0';

    OShader vert = renderer_shader_create(renderer, (OShaderDesc){
        .stage = O_SHADER_VERTEX,
        .entry = "main",
        .name = "vert.glsl",
        .sourceSize = dataSize,
        .data.source = vertSource
    });

    if (!HANDLE_IS_NULL(vert)) {
    }

    free(vertSource);
    return vert.id != 0;
}

ORenderer *renderer_create(ORendererDesc desc) {
    (void)desc;
    renderer_destroy(&g_renderer);

    const u32 nReqInstanceExts = COUNT_OF(k_instance_extensions);
    const u32 nReqDeviceExts = COUNT_OF(k_device_extensions);
    const char *requestedLayer[] = {"VK_LAYER_KHRONOS_validation"};
    const char *debug_utils = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;

    HMODULE vulkanLib;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physDevice = VK_NULL_HANDLE;
    VkDevice logicalDevice = VK_NULL_HANDLE;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    VkQueue transferQueue = VK_NULL_HANDLE;
    u32 graphicsqfi = UINT32_MAX;
    u32 transferqfi = UINT32_MAX;
    VkCommandPool cmdPool = VK_NULL_HANDLE;

    // load the vulkan dll
    if (!vk_load_lib(&vulkanLib)) {
        LOG_ERROR("renderer_create(): Failed to load vulkan lib");
        goto return_err;
    }

    const char *extensions[32];
    u32 nExt = 0;
    if (instance_has_extensions(k_instance_extensions, nReqInstanceExts)) {
        for (u32 i = 0; i < nReqInstanceExts; i++)
            extensions[nExt++] = k_instance_extensions[i];
    } else {
        goto return_err;
    }

    bool validationLayerSupported = false;
    if (RENDERER_VALIDATION) {
        if (instance_has_requested_layers(requestedLayer, 1)) {
            if (instance_has_extensions(&debug_utils, 1)) {
                extensions[nExt++] = debug_utils;
                validationLayerSupported = true;
            }
        } else {
            LOG_WARN("validation requested but VK_LAYER_KHRONOS_validation not available");
        }
    }

    VkApplicationInfo appInfo;
    memset(&appInfo, 0, sizeof(appInfo));
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Obsidian";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 0, 1);
    appInfo.pEngineName = "Obsidian";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 0, 1);
    appInfo.apiVersion = VK_API_VERSION_1_2;

    VkInstanceCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &appInfo;
    ici.enabledExtensionCount = nExt;
    ici.ppEnabledExtensionNames = extensions;
    if (validationLayerSupported) {
        ici.enabledLayerCount = 1;
        ici.ppEnabledLayerNames = requestedLayer;
    }

    VkResult res = vkCreateInstance(&ici, NULL, &instance);
    if (res != VK_SUCCESS || instance == VK_NULL_HANDLE) {
        LOG_ERROR("renderer_create: vkCreateInstance failed: VkResult %d", (int)res);
        goto return_err;
    }

    if (!vk_load_instance_fns(instance)) {
        LOG_ERROR("renderer_create: failed to load vulkan functions ");
        goto return_err;
    }

    u32 npd = 0;
    res = vkEnumeratePhysicalDevices(instance, &npd, NULL);
    if (res != VK_SUCCESS || npd == 0) {
        LOG_ERROR("vkEnumeratePhysicalDevices failed or no devices (vr=%d)", (int)res);
        goto return_err;
    }

    VkPhysicalDevice physDevices[MAX_PHYS_DEVICES];
    if (npd > MAX_PHYS_DEVICES) npd = MAX_PHYS_DEVICES;
    res = vkEnumeratePhysicalDevices(instance, &npd, physDevices);
    if (res != VK_SUCCESS && res != VK_INCOMPLETE) {
        LOG_ERROR("vkEnumeratePhysicalDevices failed or no devices (vr=%d)", (int)res);
        goto return_err;
    }

    for (u32 i = 0; i < npd && i < MAX_PHYS_DEVICES; i++) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(physDevices[i], &props);
        LOG_INFO("checking GPU: %s (Vulkan %u.%u.%u)", props.deviceName, VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion));

        bool suitable = device_has_extensions(physDevices[i], props.deviceName, k_device_extensions, nReqDeviceExts);
        suitable = device_supports_required_features(physDevices[i], &props) && suitable;
        suitable = device_supports_d3d12_fence_import(physDevices[i], props.deviceName) && suitable;
        if (!suitable) continue;
        graphicsqfi = UINT32_MAX;
        transferqfi = UINT32_MAX;
        u32 nqfi = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(physDevices[i], &nqfi, NULL);
        if (nqfi == 0) continue;

        VkQueueFamilyProperties *qfs = (VkQueueFamilyProperties *)calloc(nqfi, sizeof(VkQueueFamilyProperties));
        if (!qfs) {
            LOG_ERROR("renderer_create(): failed to allocate memory");
            continue;
        }

        vkGetPhysicalDeviceQueueFamilyProperties(physDevices[i], &nqfi, qfs);

        for (u32 j = 0; j < nqfi; j++) {
            VkQueueFlags flags = qfs[j].queueFlags;
            if ((flags & VK_QUEUE_GRAPHICS_BIT) && graphicsqfi == UINT32_MAX) {
                graphicsqfi = j;
            }

            // dedicated transfer family: prefer pure DMA (no compute) over async compute
            if ((flags & VK_QUEUE_TRANSFER_BIT) && !(flags & VK_QUEUE_GRAPHICS_BIT)) {
                if (!(flags & VK_QUEUE_COMPUTE_BIT) || transferqfi == UINT32_MAX) transferqfi = j;
            }
        }

        free(qfs);

        if (graphicsqfi != UINT32_MAX) {
            if (transferqfi == UINT32_MAX) transferqfi = graphicsqfi;
            physDevice = physDevices[i];
            break;
        }
        LOG_WARN("%s: no graphics queue family", props.deviceName);
    }

    if (physDevice == VK_NULL_HANDLE) {
        LOG_ERROR("renderer_create(): no suitable Vulkan physical device found (need Vulkan 1.3, bindless features, D3D12 fence import and a graphics queue)");
        goto return_err;
    }

    const float prio = 1.0f;
    VkDeviceQueueCreateInfo qci[2];
    qci[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci[0].queueFamilyIndex = graphicsqfi;
    qci[0].queueCount = 1;
    qci[0].pQueuePriorities = &prio;
    qci[0].pNext = NULL;
    qci[0].flags = 0;

    qci[1].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci[1].queueFamilyIndex = transferqfi;
    qci[1].queueCount = 1;
    qci[1].pQueuePriorities = &prio;
    qci[1].pNext = NULL;
    qci[1].flags = 0;

    VkPhysicalDeviceVulkan13Features enabled13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .synchronization2 = VK_TRUE,
        .dynamicRendering = VK_TRUE,
    };

    VkPhysicalDeviceVulkan12Features enabled12 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .pNext = &enabled13,
        .timelineSemaphore = VK_TRUE,
        .descriptorIndexing = VK_TRUE,
        .runtimeDescriptorArray = VK_TRUE,
        .descriptorBindingPartiallyBound = VK_TRUE,
        .shaderSampledImageArrayNonUniformIndexing = VK_TRUE,
        .descriptorBindingSampledImageUpdateAfterBind = VK_TRUE,
        .descriptorBindingStorageImageUpdateAfterBind = VK_TRUE,
        .bufferDeviceAddress = VK_TRUE,
    };

    VkDeviceCreateInfo dci;
    memset(&dci, 0, sizeof(dci));
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.pNext = &enabled12;
    dci.queueCreateInfoCount = (graphicsqfi == transferqfi) ? 1 : 2;
    dci.pQueueCreateInfos = qci;
    dci.enabledExtensionCount = nReqDeviceExts;
    dci.ppEnabledExtensionNames = k_device_extensions;

    res = vkCreateDevice(physDevice, &dci, NULL, &logicalDevice);
    if (res != VK_SUCCESS || logicalDevice == VK_NULL_HANDLE) {
        LOG_ERROR("vkCreateDevice failed (vr=%d)", (int)res);
        goto return_err;
    }

    if (!vk_load_device_fns(logicalDevice)) {
        LOG_ERROR("failed to load Vulkan device functions");
        goto return_err;
    }

    vkGetDeviceQueue(logicalDevice, graphicsqfi, 0, &graphicsQueue);
    if (graphicsQueue == VK_NULL_HANDLE) {
        LOG_ERROR("vkGetDeviceQueue returned NULL queue");
        goto return_err;
    }

    if (transferqfi != graphicsqfi) {
        vkGetDeviceQueue(logicalDevice, transferqfi, 0, &transferQueue);
        if (transferQueue == VK_NULL_HANDLE) {
            LOG_ERROR("vkGetDeviceQueue returned NULL queue");
            goto return_err;
        }
    } else {
        transferQueue = graphicsQueue;
    }

    if (!create_command_pool(logicalDevice, graphicsqfi, &cmdPool)) {
        LOG_ERROR("failed to create command pool");
        goto return_err;
    }


    g_renderer.shaderPool = memory_pool_create(sizeof(OShaderSlot), MAX_SHADER_COUNT);
    g_renderer.imagePool = memory_pool_create(sizeof(OImageSlot), MAX_TEXTURE_COUNT);
    g_renderer.vulkanLib = vulkanLib;
    g_renderer.instance = instance;
    g_renderer.physDevice = physDevice;
    g_renderer.device = logicalDevice;
    g_renderer.queue.graphics = graphicsQueue;
    g_renderer.queue.transfer = transferQueue;
    g_renderer.queue.graphicsqfi = graphicsqfi;
    g_renderer.queue.transferqfi = transferqfi;
    g_renderer.cmdPool = cmdPool;

    create_default_graphics_pipeline(&g_renderer);

    return &g_renderer;

 return_err:
    renderer_destroy(&g_renderer);
    return NULL;
}

static void surface_slot_release(ORenderer *renderer, OSurfaceSlot *surfaceSlot) {
    swapchain_destroy(surfaceSlot->swapchain);
    for (u32 i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        if (surfaceSlot->fences[i]) vkDestroyFence(renderer->device, surfaceSlot->fences[i], NULL);
    }
    if (surfaceSlot->cmdBuffer[0]) vkFreeCommandBuffers(renderer->device, renderer->cmdPool, MAX_FRAMES_IN_FLIGHT, surfaceSlot->cmdBuffer);

    const u32 age = surfaceSlot->age;
    memset(surfaceSlot, 0, sizeof(*surfaceSlot));
    surfaceSlot->age = age;
}

static OSurfaceSlot *surface_slot_get(ORenderer *renderer, OSurface surface) {
    if (!surface.id || surface.id > MAX_SURFACE_COUNT) return NULL;
    OSurfaceSlot *surfaceSlot = &renderer->surfaceList.data[surface.id - 1];
    return surfaceSlot->swapchain && surfaceSlot->age == surface.age ? surfaceSlot : NULL;
}

void renderer_destroy(ORenderer *renderer) {
    if (!renderer) return;

    if (renderer->device && vkDeviceWaitIdle) vkDeviceWaitIdle(renderer->device);

    for (u32 i = 0; i < MAX_SURFACE_COUNT; i++) {
        surface_slot_release(renderer, &renderer->surfaceList.data[i]);
    }

    if(renderer->shaderPool) renderer_shadermodule_destroy_all(renderer, renderer->shaderPool);

    if (renderer->device) {
        if (renderer->cmdPool) vkDestroyCommandPool(renderer->device, renderer->cmdPool, NULL);
        if (vkDestroyDevice) vkDestroyDevice(renderer->device, NULL);
    }
    if (renderer->instance && vkDestroyInstance) vkDestroyInstance(renderer->instance, NULL);
    if (renderer->vulkanLib) FreeLibrary(renderer->vulkanLib);

    if (renderer->shaderPool) memory_pool_destroy(renderer->shaderPool);
    if (renderer->imagePool) memory_pool_destroy(renderer->imagePool);

    memset(renderer, 0, sizeof(*renderer));
}


void renderer_wait_idle(ORenderer *renderer) {
    if(!renderer) return;
    vkDeviceWaitIdle(renderer->device);
}

bool renderer_begin_frame(ORenderer *renderer, OSurface surface) {
    if(!renderer) return false;

    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot || renderer->currentSurface) {
        LOG_WARN("renderer_begin_frame: surface is destroyed or a frame is already in progress");
        return false;
    }

    u32 frameInFlight = surfaceSlot->frameInFlight;

    VkExtent2D extent = swapchain_extent(surfaceSlot->swapchain);
    if (extent.width != surfaceSlot->desc.width || extent.height != surfaceSlot->desc.height) {
        if (vkWaitForFences(renderer->device, MAX_FRAMES_IN_FLIGHT, surfaceSlot->fences, VK_TRUE, 0) != VK_SUCCESS) return false;
        if (!swapchain_resize(surfaceSlot->swapchain, surfaceSlot->desc.width, surfaceSlot->desc.height)) return false;
    }

    VkResult vr = vkWaitForFences(renderer->device, 1, &surfaceSlot->fences[frameInFlight], VK_TRUE, 0);
    if (vr == VK_TIMEOUT) return false;
    if (vr != VK_SUCCESS) {
        LOG_ERROR("vkWaitForFences failed for frame in flight %u (vr=%d)", frameInFlight, (int)vr);
        return false;
    }

    if (!swapchain_wait_for_frame(surfaceSlot->swapchain, 0)) return false;

    // Reset the fence last: once it is reset, end_frame's submit is the only thing that signals it again.
    vr = vkResetCommandBuffer(surfaceSlot->cmdBuffer[frameInFlight], 0);
    if (vr != VK_SUCCESS) {
        LOG_ERROR("vkResetCommandBuffer failed (vr=%d)", (int)vr);
        return false;
    }

    VkCommandBufferBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    vr = vkBeginCommandBuffer(surfaceSlot->cmdBuffer[frameInFlight], &begin);
    if (vr != VK_SUCCESS) {
        LOG_ERROR("vkBeginCommandBuffer failed (vr=%d)", (int)vr);
        return false;
    }

    vr = vkResetFences(renderer->device, 1, &surfaceSlot->fences[frameInFlight]);
    if (vr != VK_SUCCESS) {
        LOG_ERROR("vkResetFences failed (vr=%d)", (int)vr);
        return false;
    }

    surfaceSlot->shouldPresent = false;
    renderer->currentSurface = surfaceSlot;
    return true;
}

void renderer_end_frame_and_present(ORenderer *renderer, OSurface surface) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot || surfaceSlot != renderer->currentSurface) {
        LOG_WARN("renderer_end_frame_and_present: surface is destroyed or not in a frame");
        return;
    }

    u32 frameInFlight = surfaceSlot->frameInFlight;
    const bool present = surfaceSlot->shouldPresent && !swapchain_is_lost(surfaceSlot->swapchain);
    const u32 syncCount = present ? 1 : 0;
    const SwapchainFrameSync sync = swapchain_frame_sync(surfaceSlot->swapchain);
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;

    VkResult vr = vkEndCommandBuffer(surfaceSlot->cmdBuffer[frameInFlight]);
    if (vr == VK_SUCCESS) {
        VkTimelineSemaphoreSubmitInfo timeline = {
            .sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO,
            .waitSemaphoreValueCount = syncCount,
            .pWaitSemaphoreValues = &sync.waitValue,
            .signalSemaphoreValueCount = syncCount,
            .pSignalSemaphoreValues = &sync.signalValue,
        };
        VkSubmitInfo submit = {
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .pNext = &timeline,
            .waitSemaphoreCount = syncCount,
            .pWaitSemaphores = &sync.waitSemaphore,
            .pWaitDstStageMask = &waitStage,
            .commandBufferCount = 1,
            .pCommandBuffers = &surfaceSlot->cmdBuffer[frameInFlight],
            .signalSemaphoreCount = syncCount,
            .pSignalSemaphores = &sync.signalSemaphore,
        };
        vr = vkQueueSubmit(renderer->queue.graphics, 1, &submit, surfaceSlot->fences[frameInFlight]);
    }

    if (vr != VK_SUCCESS) {
        LOG_ERROR("frame in flight %u was not submitted (vr=%d)", frameInFlight, (int)vr);
        // Signal the reset fence anyway so the frame in flight does not stall forever. Nothing is presented:
        // D3D11 would wait on a renderFence value that this frame never signals.
        if (vkQueueSubmit(renderer->queue.graphics, 0, NULL, surfaceSlot->fences[frameInFlight]) != VK_SUCCESS) {
            LOG_ERROR("failed to signal frame in flight %u, the device is likely lost", frameInFlight);
        }
    } else if (present) {
        swapchain_present(surfaceSlot->swapchain, surfaceSlot->desc.present_mode == O_PRESENT_VSYNC);
    }

    surfaceSlot->shouldPresent = false;
    surfaceSlot->frameInFlight = (frameInFlight + 1) % MAX_FRAMES_IN_FLIGHT;
    renderer->currentSurface = NULL;
}

void renderer_begin_render(ORenderer *renderer, ORenderTargets targets) {
    (void)renderer;
    (void)targets;
}

void renderer_end_render(ORenderer *renderer) {
    (void)renderer;
}

OImage renderer_image_create(ORenderer *renderer, OImageDesc desc) {
    (void)renderer;
    (void)desc;
    return (OImage){0};
}

void renderer_image_destroy(ORenderer *renderer, OImage image) {
    (void)renderer;
    (void)image;
}

OSurface renderer_surface_create(ORenderer *renderer, void *native_window_handle, OSurfaceDesc desc) {
    if(!renderer) return (OSurface){0};
    // get the first free surface slot
    i32 freeID = 0;
    for (int i = 0; i < MAX_SURFACE_COUNT; i++) {
        if (renderer->surfaceList.data[i].hwnd == NULL) {
            freeID = i + 1;
            break;
        }
    }

    // return if all slots are busy
    if (!freeID) {
        LOG_WARN("OUT OF CAPACITY: attempting to create a surface beyond the capacity[8]");
        return (OSurface){0};
    }

    OSurfaceSlot *surfaceSlot = &renderer->surfaceList.data[freeID - 1];
    surfaceSlot->swapchain = swapchain_create(native_window_handle, (SwapchainDesc){.device = g_renderer.device, .physDevice = g_renderer.physDevice, .instance = g_renderer.instance});
    if (!surfaceSlot->swapchain) {
        LOG_ERROR("renderer_surface_create: failed to create swapchain");
        return (OSurface){0};
    }

    if (!create_command_buffers(renderer->device, renderer->cmdPool, surfaceSlot->cmdBuffer, MAX_FRAMES_IN_FLIGHT) ||
        !create_fences(renderer->device, surfaceSlot->fences, MAX_FRAMES_IN_FLIGHT)) {
        LOG_ERROR("renderer_surface_create: failed to create the frame command buffers and fences");
        surface_slot_release(renderer, surfaceSlot);
        return (OSurface){0};
    }

    if (!desc.width || !desc.height) {
        VkExtent2D extent = swapchain_extent(surfaceSlot->swapchain);
        desc.width = extent.width;
        desc.height = extent.height;
    }

    surfaceSlot->desc = desc;
    surfaceSlot->hwnd = native_window_handle;
    return (OSurface){.id = freeID, .age = surfaceSlot->age};
}

void renderer_surface_update(ORenderer *renderer, OSurface surface, OSurfaceDesc desc) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot) {
        LOG_WARN("renderer_surface_update: surface is destroyed");
        return;
    }

    surfaceSlot->desc = desc;
}

void renderer_surface_destroy(ORenderer *renderer, OSurface surface) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot) {
        LOG_WARN("attempting to destroy an already destroyed surface");
        return;
    }
    if (surfaceSlot == renderer->currentSurface) {
        LOG_WARN("renderer_surface_destroy: surface is in a frame, end the frame first");
        return;
    }

    VkResult vr = vkWaitForFences(renderer->device, MAX_FRAMES_IN_FLIGHT, surfaceSlot->fences, VK_TRUE, 5000000000ull);
    if (vr != VK_SUCCESS) {
        LOG_WARN("GPU has been busy with the surface for longer than 5s (vr=%d)", (int)vr);
    }

    surface_slot_release(renderer, surfaceSlot);
    surfaceSlot->age++;
}

void renderer_surface_blit(ORenderer *renderer, OSurface surface, OImage image) {
    (void)image;
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot || surfaceSlot != renderer->currentSurface) {
        LOG_WARN("renderer_surface_blit: surface is destroyed or not in a frame");
        return;
    }

    surfaceSlot->shouldPresent = true;
}
