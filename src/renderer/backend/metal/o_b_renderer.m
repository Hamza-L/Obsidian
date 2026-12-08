#include "o_log.h"
#include "o_memory.h"

#include "renderer/backend/metal/o_b_renderer_internal.h"

#include "core/o_typedefs.h"

#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#include <dispatch/dispatch.h>

#include <stdlib.h>

ORenderer g_renderer;

FrameArenaAlloc frameArena_alloc(ORenderer * renderer, size_t size) {
    size = (size + FRAME_ARENA_ALIGN - 1) & ~(size_t)(FRAME_ARENA_ALIGN - 1);

    size_t offset = renderer->frameArenaHead;
    if (offset + size > renderer->frameArenaEnd) {
        LOG_ERROR("failed to allocate from frame arena with size %zu\n", size);
        return (FrameArenaAlloc){0};
    }

    renderer->frameArenaHead = offset + size;
    return (FrameArenaAlloc){.offset = offset, .gpu = renderer->frameArena.gpuAddress + offset, .cpu = (u8*)renderer->frameArena.contents + offset};
}

static MTLPixelFormat mtl_pixel_format(OFormat format) {
    switch (format) {
    case O_FORMAT_R8_UNORM: return MTLPixelFormatR8Unorm;
    case O_FORMAT_RG8_UNORM: return MTLPixelFormatRG8Unorm;
    case O_FORMAT_RGBA8_UNORM: return MTLPixelFormatRGBA8Unorm;
    case O_FORMAT_RGBA8_SRGB: return MTLPixelFormatRGBA8Unorm_sRGB;
    case O_FORMAT_BGRA8_UNORM: return MTLPixelFormatBGRA8Unorm;
    case O_FORMAT_BGRA8_SRGB: return MTLPixelFormatBGRA8Unorm_sRGB;
    case O_FORMAT_R16_FLOAT: return MTLPixelFormatR16Float;
    case O_FORMAT_RGBA16_FLOAT: return MTLPixelFormatRGBA16Float;
    case O_FORMAT_R32_FLOAT: return MTLPixelFormatR32Float;
    case O_FORMAT_RG32_FLOAT: return MTLPixelFormatRG32Float;
    case O_FORMAT_RGBA32_FLOAT: return MTLPixelFormatRGBA32Float;
    case O_FORMAT_R32_UINT: return MTLPixelFormatR32Uint;
    case O_FORMAT_DEPTH32_FLOAT: return MTLPixelFormatDepth32Float;
    case O_FORMAT_NONE: return MTLPixelFormatInvalid;
    }
    return MTLPixelFormatInvalid;
}

static MTLTextureUsage mtl_texture_usage(OImageUsage usage) {
    MTLTextureUsage mtlusage = 0;
    if(usage & O_IMAGE_READ) mtlusage |= MTLTextureUsageShaderRead;
    if(usage & O_IMAGE_WRITE) mtlusage |= MTLTextureUsageShaderWrite;
    if(usage & O_IMAGE_RENDERTARGET) mtlusage |= MTLTextureUsageRenderTarget;
    return mtlusage;
}

static MTLLoadAction mtl_load_action(OLoadOp load) {
    switch (load) {
        case O_LOAD_CLEAR: return MTLLoadActionClear;
        case O_LOAD_KEEP: return MTLLoadActionLoad;
        case O_LOAD_DONT_CARE: return MTLLoadActionDontCare;
    }
    return MTLLoadActionDontCare;
}

static MTLStoreAction mtl_store_action(OStoreOp store) {
    switch (store) {
        case O_STORE_KEEP: return MTLStoreActionStore;
        case O_STORE_DONT_CARE: return MTLStoreActionDontCare;
    }
    return MTLStoreActionDontCare;
}

static bool frame_in_flight_is_done(const OSurfaceSlot *surfaceSlot, u32 frameInFlight) {
    return surfaceSlot->frameEvent.signaledValue >= surfaceSlot->frameSignal[frameInFlight];
}

static void image_mark_unfinished_frames(ORenderer *renderer, OImageSlot *imgSlot) {
    imgSlot->usedByFramesBitset = 0;
    for (u32 bit = 0; bit < FRAME_BIT_COUNT; bit++) {
        OSurfaceSlot *surfaceSlot = &renderer->surfaceList.data[bit / MAX_FRAMES_IN_FLIGHT];
        if (!frame_in_flight_is_done(surfaceSlot, bit % MAX_FRAMES_IN_FLIGHT)) {
            imgSlot->usedByFramesBitset |= 1u << bit;
        }
    }
}

static void image_update_frame_usage(ORenderer *renderer, OImageSlot *imgSlot) {
    for (u32 bit = 0; bit < FRAME_BIT_COUNT; bit++) {
        OSurfaceSlot *surfaceSlot = &renderer->surfaceList.data[bit / MAX_FRAMES_IN_FLIGHT];
        if (frame_in_flight_is_done(surfaceSlot, bit % MAX_FRAMES_IN_FLIGHT)) {
            imgSlot->usedByFramesBitset &= ~(1u << bit);
        }
    }
}

static bool image_still_in_use(const OImageSlot *imgSlot) {
    return imgSlot->usedByFramesBitset != 0;
}

static void image_release(ORenderer *renderer, OImage image) {
    OImageSlot* imgSlot = memory_pool_item_at(renderer->imagePool, image.id);
    if (imgSlot) {
        ((GPU_TEX*)renderer->imageTable.contents)[image.id] = (MTLResourceID){0};

        [renderer->residencySet removeAllocation: imgSlot->gpuData];
        CFBridgingRelease((__bridge CFTypeRef _Nullable)imgSlot->gpuData);
    }

    memory_pool_item_recycle(renderer->imagePool, (MHandle){.id = image.id, .age = image.age});
}

static void drain_all_images(ORenderer* renderer) {
    for (u32 i = 0; i < renderer->retireList.count; i++) {
        image_release(renderer, renderer->retireList.data[i]);
    }
    renderer->retireList.count = 0;
}

static void drain_retired_images(ORenderer* renderer) {
    for (u32 i = 0; i < renderer->retireList.count; i++) {
        OImage img = renderer->retireList.data[i];
        OImageSlot* imgSlot = memory_pool_item_at(renderer->imagePool, img.id);
        if (imgSlot) {
            image_update_frame_usage(renderer, imgSlot);
            if (image_still_in_use(imgSlot)) continue;
        }

        image_release(renderer, img);

        //remove from retire list.
        renderer->retireList.data[i] = renderer->retireList.data[renderer->retireList.count - 1];
        renderer->retireList.count--;
        i--;
    }
}

ORenderer *renderer_create(ORendererDesc desc) {
    (void)desc;
    NSError * err = nil;

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) {
        LOG_ERROR("failed to create Metal device");
        return NULL;
    }

    MTL4CompilerDescriptor *cDesc = [MTL4CompilerDescriptor new];
    cDesc.label = @"Compiler";
    id<MTL4Compiler> compiler = [device newCompilerWithDescriptor:cDesc
                                                            error:&err];
    if (!compiler) {
        LOG_ERROR("failed to create Metal compiler");
        return NULL;
    }

    //create ressouces
    g_renderer.imageTable = [device newBufferWithLength:(MAX_TEXTURE_BIND_COUNT + 1) * sizeof(GPU_TEX)
                                                options:MTLResourceStorageModeShared];
    if (!g_renderer.imageTable) {
        LOG_ERROR("failed to create image table\n");
        return NULL;
    } else {
        g_renderer.imageTable.label = @"Image Table";
    }

    g_renderer.frameArena = [device newBufferWithLength: FRAME_ARENA_SIZE * MAX_FRAMES_IN_FLIGHT * MAX_SURFACE_COUNT
                                                options:MTLResourceStorageModeShared];
    if (!g_renderer.frameArena) {
        LOG_ERROR("failed to create frame arena\n");
        return NULL;
    } else {
        g_renderer.frameArena.label = @"Frame Arena";
    }

    // create residency set
    MTLResidencySetDescriptor *rsdesc = [[MTLResidencySetDescriptor alloc] init];
    rsdesc.label = @"Primary Residency set";
    rsdesc.initialCapacity = MAX_RESIDENCY_BUFFER_ALLOCS;
    id<MTLResidencySet> residencySet = [device newResidencySetWithDescriptor:rsdesc
                                                                       error: &err];
    if (!residencySet) {
        LOG_ERROR("failed to create Metal residency set: %s", err.localizedDescription.UTF8String);
        return NULL;
    }

    // create the argument table that will own the resource indices/ids
    MTL4ArgumentTableDescriptor * atdesc = [MTL4ArgumentTableDescriptor new];
    atdesc.label = @"main table descriptor";
    atdesc.maxBufferBindCount = MAX_BUFFER_BIND_COUNT; //slot 0 : table, slot 1 : constants
    g_renderer.argumentTable = [device newArgumentTableWithDescriptor:atdesc
                                                                error:&err];

    if (!g_renderer.argumentTable) {
        LOG_ERROR("failed to create argument table\n");
        return NULL;
    }

    [g_renderer.argumentTable setAddress:g_renderer.imageTable.gpuAddress
                                 atIndex:0];

    // add resouces to residency set
    [residencySet addAllocation: g_renderer.imageTable];
    [residencySet addAllocation: g_renderer.frameArena];

    g_renderer.device = device;
    g_renderer.compiler = compiler;
    g_renderer.residencySet = residencySet;

    if (!(g_renderer.cmdBuffer = [g_renderer.device newCommandBuffer])) {
        LOG_ERROR("failed to create command buffer"); return NULL;
    }

    g_renderer.imagePool = memory_pool_create(sizeof(OImageSlot), MAX_TEXTURE_BIND_COUNT);
    g_renderer.shaderPool = memory_pool_create(sizeof(OShaderSlot), MAX_SHADER_COUNT);
    g_renderer.retireList.capacity = INIT_IMAGE_RETIRE_COUNT;
    g_renderer.retireList.count = 0;
    g_renderer.retireList.data = malloc(g_renderer.retireList.capacity * sizeof(*g_renderer.retireList.data));

    // DEBUG frame capture
    MTLCaptureDescriptor *cd = [MTLCaptureDescriptor new];
    cd.captureObject = g_renderer.device;
    cd.destination = MTLCaptureDestinationGPUTraceDocument;
    cd.outputURL = [NSURL fileURLWithPath:@"/tmp/first_frames.gputrace"];

    // err = nil;
    // if (![MTLCaptureManager.sharedCaptureManager startCaptureWithDescriptor:cd error:&err]) {
    //     LOG_ERROR("Capture : %s", err.localizedDescription.UTF8String);
    // }

    return &g_renderer;
}

void renderer_wait_idle(ORenderer *renderer) {
    for (u32 i = 0; i < MAX_SURFACE_COUNT; i++) {
        OSurfaceSlot *surfaceSlot = &renderer->surfaceList.data[i];
        u64 lastSubmitted = surfaceSlot == renderer->currentSurface ? surfaceSlot->frameNumber - 1 : surfaceSlot->frameNumber;
        if (surfaceSlot->frameEvent && ![surfaceSlot->frameEvent waitUntilSignaledValue:lastSubmitted timeoutMS:5000]) {
            LOG_WARN("GPU has been busy for longer than 5s\n");
        }
    }
}

static OSurfaceSlot *surface_slot_get(ORenderer *renderer, OSurface surface) {
    if (!surface.id || surface.id > MAX_SURFACE_COUNT) return NULL;
    OSurfaceSlot *surfaceSlot = &renderer->surfaceList.data[surface.id - 1];
    return surfaceSlot->layer && surfaceSlot->age == surface.age ? surfaceSlot : NULL;
}

bool renderer_begin_frame(ORenderer *renderer, OSurface surface) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot || renderer->currentSurface) {
        LOG_WARN("renderer_begin_frame: surface is destroyed or a frame is already in progress\n");
        return false;
    }

    u32 frameInFlight = surfaceSlot->frameInFlight;
    if (!frame_in_flight_is_done(surfaceSlot, frameInFlight)) return false;
    if (surfaceSlot->drawablesInFlight >= surfaceSlot->layer.maximumDrawableCount - 1) return false;

    drain_retired_images(renderer);

    [surfaceSlot->cmdAllocator[frameInFlight] reset]; //cmd allocator is an arena. here reset moves the pointer back to the start

    renderer->frameArenaHead = ((surface.id - 1) * MAX_FRAMES_IN_FLIGHT + frameInFlight) * FRAME_ARENA_SIZE;
    renderer->frameArenaEnd = renderer->frameArenaHead + FRAME_ARENA_SIZE;

    [renderer->cmdBuffer beginCommandBufferWithAllocator:surfaceSlot->cmdAllocator[frameInFlight]];

    surfaceSlot->frameNumber++;
    surfaceSlot->frameSignal[frameInFlight] = surfaceSlot->frameNumber;
    renderer->currentSurface = surfaceSlot;
    return true;
}

void renderer_end_frame_and_present(ORenderer *renderer, OSurface surface) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot || surfaceSlot != renderer->currentSurface) {
        LOG_WARN("renderer_end_frame_and_present: surface is destroyed or not in a frame\n");
        return;
    }

    [renderer->cmdBuffer endCommandBuffer];

    [renderer->residencySet commit];

    [surfaceSlot->queue commit: &renderer->cmdBuffer count: 1];
    [surfaceSlot->queue signalEvent: surfaceSlot->frameEvent value: surfaceSlot->frameNumber];

    if (surfaceSlot->currentDrawable) {
        surfaceSlot->drawablesInFlight++;
        u32 age = surfaceSlot->age;
        [surfaceSlot->currentDrawable addPresentedHandler:^(id<MTLDrawable> presented) {
            (void)presented;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (surfaceSlot->age == age) surfaceSlot->drawablesInFlight--;
            });
        }];
        [surfaceSlot->queue signalDrawable:surfaceSlot->currentDrawable];
        [surfaceSlot->currentDrawable present];
        surfaceSlot->currentDrawable = nil;
    }

    // if (surfaceSlot->frameNumber >= 5) {
    //     [MTLCaptureManager.sharedCaptureManager stopCapture];
    // }

    surfaceSlot->frameInFlight = (surfaceSlot->frameInFlight + 1) % MAX_FRAMES_IN_FLIGHT;
    renderer->currentSurface = NULL;
}

static OImageDesc image_desc_resolve(OImageDesc desc) {
    if (!desc.format) desc.format = O_FORMAT_BGRA8_SRGB;
    if (!desc.usage) desc.usage = O_IMAGE_READ;
    return desc;
}

OImage renderer_image_create(ORenderer *renderer, OImageDesc imgDesc) {
    MHandle h = memory_pool_item_acquire(renderer->imagePool);
    OImageSlot* imgSlot = (OImageSlot*)memory_pool_item_get(renderer->imagePool, h);
    if(!imgSlot) return (OImage){0};

    imgSlot->desc = image_desc_resolve(imgDesc);

    // create image
    MTLTextureDescriptor *desc = [[MTLTextureDescriptor alloc] init];
    desc.width = imgSlot->desc.width;
    desc.height = imgSlot->desc.height;
    desc.pixelFormat = mtl_pixel_format(imgSlot->desc.format);
    desc.usage = mtl_texture_usage(imgSlot->desc.usage);
    desc.storageMode = MTLStorageModePrivate;

    imgSlot->gpuData = (__bridge id<MTLTexture>)CFBridgingRetain([renderer->device newTextureWithDescriptor:desc]);

    if (imgSlot->gpuData) {
        //place it in argument table and residency set
        ((GPU_TEX*)renderer->imageTable.contents)[h.id] = imgSlot->gpuData.gpuResourceID;
        [renderer->residencySet addAllocation:imgSlot->gpuData];
    } else {
        imgSlot->desc = (OImageDesc){0};
        memory_pool_item_remove(renderer->imagePool, h);
        return (OImage){0};
    }
    return (OImage){.id = h.id, .age = h.age};
}

void renderer_begin_render(ORenderer *renderer, ORenderTargets targets) {
    if (!renderer->currentSurface) {
        LOG_WARN("renderer_begin_render: no frame in progress");
        return;
    }

    if (renderer->renderEncoder) {
        LOG_WARN("renderer is already recording a renderpass");
        return; //render is already in progress
    }

    MTL4RenderPassDescriptor* pass = [MTL4RenderPassDescriptor new];
    for (u32 i = 0; i < targets.color_count; i++) {
        MHandle h = (MHandle){.id = targets.colors[i].image.id, .age = targets.colors[i].image.age};
        OImageSlot * imgSlot = (OImageSlot*)memory_pool_item_get(renderer->imagePool, h);
        if (!imgSlot) {
            LOG_WARN("invalid attachment [%d] at index : %d", h.id, i);
            return;
        }

        OAttachment attachment = targets.colors[i];

        pass.colorAttachments[i].texture = imgSlot->gpuData;
        pass.colorAttachments[i].loadAction = mtl_load_action(attachment.load);
        pass.colorAttachments[i].storeAction = mtl_store_action(attachment.store);
        pass.colorAttachments[i].clearColor = MTLClearColorMake(attachment.clear_color[0], attachment.clear_color[1], attachment.clear_color[2], attachment.clear_color[3]);
        //same for depth if the depth image is non-null
    }

    id<MTL4RenderCommandEncoder> renderEncoder = [renderer->cmdBuffer renderCommandEncoderWithDescriptor:pass];
    if (!renderEncoder) {
        LOG_ERROR("failed to create a render encoder");
        return;
    }

    [renderEncoder setArgumentTable:renderer->argumentTable atStages:MTLRenderStageVertex | MTLRenderStageFragment];

    if (targets.viewport.width && targets.viewport.height) {
        MTLViewport viewport;
        viewport.width = targets.viewport.width;
        viewport.height = targets.viewport.height;
        viewport.originX = targets.viewport.x;
        viewport.originY = targets.viewport.y;
        viewport.znear = 0;
        viewport.zfar = 1;
        [renderEncoder setViewport:viewport];
    }
    renderer->renderEncoder = renderEncoder;
}

void renderer_end_render(ORenderer *renderer) {
    if (!renderer->renderEncoder) {
        LOG_WARN("renderer has no renderpass to end");
        return; //no render is in progress
    }

    [renderer->renderEncoder endEncoding];
    renderer->renderEncoder = nil;
}

OSurface renderer_surface_create(ORenderer *renderer, void *native_window_handle, OSurfaceDesc desc) {
    // get the first free surface slot
    i32 freeID = 0;
    for (i32 i = 0; i < MAX_SURFACE_COUNT; i++) {
        if (renderer->surfaceList.data[i].layer == NULL) {
            freeID = i + 1;
            break;
        }
    }

    // return if all slots are busy
    if (!freeID) {
        LOG_WARN("OUT OF CAPACITY: attempting to create a surface beyond the capacity[8]\n");
        return (OSurface){0};
    }

    OSurfaceSlot *surfaceSlot = &renderer->surfaceList.data[freeID - 1];
    if (!surfaceSlot->frameEvent) {
        for (u32 i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            surfaceSlot->cmdAllocator[i] = [renderer->device newCommandAllocator];
            if (!surfaceSlot->cmdAllocator[i]) {
                LOG_ERROR("failed to create command allocator for index: %u", i);
                return (OSurface){0};
            }
        }

        id<MTL4CommandQueue> queue = [renderer->device newMTL4CommandQueue];
        if (!queue) {
            LOG_ERROR("failed to create Metal command queue");
            return (OSurface){0};
        }
        [queue addResidencySet:renderer->residencySet];
        surfaceSlot->queue = queue;

        if (!(surfaceSlot->frameEvent = [renderer->device newSharedEvent])) {
            LOG_ERROR("failed to create shared event object");
            return (OSurface){0};
        }
    }

    CAMetalLayer *layer = [CAMetalLayer layer];
    layer.device = renderer->device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = NO;
    layer.opaque = NO;
    layer.displaySyncEnabled = desc.present_mode == O_PRESENT_VSYNC ? YES : NO;

    NSView *view = (__bridge NSView *)native_window_handle;
    layer.contentsScale = view.window.backingScaleFactor;
    if (!desc.width || !desc.height) {
        desc.width = (u32)(view.bounds.size.width * view.window.backingScaleFactor);
        desc.height = (u32)(view.bounds.size.height * view.window.backingScaleFactor);
    }
    layer.drawableSize = CGSizeMake(desc.width, desc.height);
    view.layer = layer;

    [surfaceSlot->queue addResidencySet:layer.residencySet];

    surfaceSlot->view = view;
    surfaceSlot->layer = layer;
    return (OSurface){freeID, surfaceSlot->age};
}

void renderer_surface_update(ORenderer *renderer, OSurface surface, OSurfaceDesc desc) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot) {
        LOG_WARN("renderer_surface_update: surface is destroyed\n");
        return;
    }

    if (desc.width && desc.height) surfaceSlot->layer.drawableSize = CGSizeMake(desc.width, desc.height);
    surfaceSlot->layer.displaySyncEnabled = desc.present_mode == O_PRESENT_VSYNC ? YES : NO;
}

void renderer_surface_blit(ORenderer *renderer, OSurface surface, OImage image) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot || surfaceSlot != renderer->currentSurface) {
        LOG_WARN("renderer_surface_blit: surface is destroyed or not in a frame\n");
        return;
    }

    NSView *view = surfaceSlot->view;
    CAMetalLayer *layer = surfaceSlot->layer;

    if (layer.contentsScale != view.window.backingScaleFactor) {
        layer.contentsScale = view.window.backingScaleFactor;
    }

    id<CAMetalDrawable> currentDrawable = [layer nextDrawable];
    if (currentDrawable) {
        [surfaceSlot->queue waitForDrawable:currentDrawable];

        OImageSlot* imgSlot = (OImageSlot*)memory_pool_item_get(renderer->imagePool, (MHandle){.id = image.id, .age = image.age});
        if (imgSlot) {
            id<MTL4ComputeCommandEncoder> computeEncoder = [renderer->cmdBuffer computeCommandEncoder];
            if (!computeEncoder) {
                LOG_ERROR("failed to create a compute encoder");
                return;
            }

            [computeEncoder setArgumentTable:renderer->argumentTable];

            [computeEncoder barrierAfterQueueStages:MTLStageDispatch | MTLStageFragment beforeStages:MTLStageBlit visibilityOptions:MTL4VisibilityOptionNone];
            [computeEncoder copyFromTexture:imgSlot->gpuData toTexture:currentDrawable.texture];
            [computeEncoder barrierAfterStages:MTLStageBlit beforeQueueStages:MTLStageDispatch | MTLStageFragment visibilityOptions:MTL4VisibilityOptionNone];
            [computeEncoder endEncoding];

            surfaceSlot->currentDrawable = currentDrawable;
        }
    }
}

void renderer_image_destroy(ORenderer *renderer, OImage image) {
    if(HANDLE_IS_NULL(image)) return;

    MHandle h = (MHandle){.id = image.id, .age = image.age};
    OImageSlot* imgSlot = memory_pool_item_get(renderer->imagePool, h);
    if (!imgSlot || !memory_pool_item_invalidate(renderer->imagePool, h)) return;

    image_mark_unfinished_frames(renderer, imgSlot);
    if (!image_still_in_use(imgSlot)) {
        image_release(renderer, image);
        return;
    }

    if (renderer->retireList.count >= renderer->retireList.capacity) {
        void* newData = realloc(renderer->retireList.data, renderer->retireList.capacity * 2 * sizeof(*renderer->retireList.data));
        if (!newData) {
            LOG_ERROR("renderer_image_destroy(): failed to reallocate retire list.");
            return;
        }
        renderer->retireList.data = newData;
        renderer->retireList.capacity *= 2;
    }

    renderer->retireList.data[renderer->retireList.count++] = image;
}

void renderer_surface_destroy(ORenderer *renderer, OSurface surface) {
    OSurfaceSlot *surfaceSlot = surface_slot_get(renderer, surface);
    if (!surfaceSlot) {
        LOG_WARN("attempting to destroy an already destroyed surface\n");
        return;
    }
    if (surfaceSlot == renderer->currentSurface) {
        LOG_WARN("renderer_surface_destroy: surface is in a frame, end the frame first\n");
        return;
    }

    if (![surfaceSlot->frameEvent waitUntilSignaledValue:surfaceSlot->frameNumber timeoutMS:5000]) {
        LOG_WARN("GPU has been busy with the surface for longer than 5s\n");
    }

    [surfaceSlot->queue removeResidencySet:surfaceSlot->layer.residencySet];

    surfaceSlot->currentDrawable = nil;
    surfaceSlot->drawablesInFlight = 0;
    surfaceSlot->layer = nil;
    surfaceSlot->view = nil;
    surfaceSlot->age++;
}

void renderer_destroy(ORenderer *renderer){
    if (!renderer) return;
    renderer_wait_idle(renderer);
    drain_all_images(renderer);

    [renderer->residencySet removeAllocation: renderer->imageTable];
    [renderer->residencySet removeAllocation: renderer->frameArena];

    for (u32 i = 0; i < MAX_SURFACE_COUNT; i++) {
        for (u32 j = 0; j < MAX_FRAMES_IN_FLIGHT; j++) {
            renderer->surfaceList.data[i].cmdAllocator[j] = nil;
        }
        renderer->surfaceList.data[i].frameEvent = nil;
        renderer->surfaceList.data[i].queue = nil;
    }

    renderer->cmdBuffer = nil;
    renderer->imageTable = nil;
    renderer->frameArena = nil;
    renderer->argumentTable = nil;
    renderer->residencySet = nil;
    renderer->device = nil;

    memory_pool_destroy(renderer->imagePool);

    free(renderer->retireList.data);
    renderer->retireList.capacity = 0;
    renderer->retireList.count = 0;
}

static bool shader_desc_is_valid(OShaderDesc desc) {
    if (!desc.data.binary != !desc.binarySize) {
        LOG_ERROR("shader binary pointer and size must be provided together");
        return false;
    }
    if (!desc.data.source != !desc.sourceSize) {
        LOG_ERROR("shader source pointer and size must be provided together");
        return false;
    }
    if (!desc.data.binary && !desc.data.source) {
        LOG_ERROR("no shader data provided. Cannot create shader");
        return false;
    }
    if (!desc.entry || !desc.entry[0]) {
        LOG_ERROR("no shader entry point provided. Cannot create shader");
        return false;
    }
    if (desc.data.binary && desc.data.source) {
        LOG_INFO("both binary and source shader data provided. using binary");
    }
    return true;
}

OShader renderer_shader_create(ORenderer *renderer, OShaderDesc desc) {
    if (!shader_desc_is_valid(desc)) return (OShader){0};

    NSError * err = nil;
    MHandle h = memory_pool_item_acquire(renderer->shaderPool);
    OShaderSlot * slot = memory_pool_item_get(renderer->shaderPool, h);
    if (!slot) {
        LOG_ERROR("failed to allocate shader from shader pool\n");
        return (OShader){0};
    }
    slot->stage = desc.stage;

    id<MTLLibrary> lib = nil;

    if (desc.data.binary) {
        dispatch_data_t d = dispatch_data_create(desc.data.binary, desc.binarySize, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
        lib = [renderer->device newLibraryWithData:d error:&err];
    } else if (desc.data.source) {
        MTL4LibraryDescriptor * ld = [MTL4LibraryDescriptor new];
        ld.source = [[NSString alloc] initWithBytes:desc.data.source
                                             length:desc.sourceSize
                                           encoding:NSUTF8StringEncoding];
        lib = [renderer->compiler newLibraryWithDescriptor:ld error: &err];
    }

    if (!lib) {
        LOG_ERROR("failed to create MTLLibrary from shader data: %s", err.localizedDescription.UTF8String);
        memory_pool_item_remove(renderer->shaderPool, h);
        return (OShader){0};
    }

    return (OShader){.id = h.id, .age = h.age};
}

void renderer_shader_update(ORenderer *renderer, OShader shader, OShaderDesc desc) {
    (void)renderer;
    (void)shader;
    (void)desc;
}

void renderer_shader_destroy(ORenderer *renderer, OShader shader) {
    (void)renderer;
    (void)shader;
}
