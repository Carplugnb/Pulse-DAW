#include "xwindow_swapchain.h"
#include "vulkan_helper.h"
#include "time_utils.h"

typedef struct AcquireNextImageRequest {
    RingBuffer* responseRing;
    VkContext* context;
    XWindowSwapchain* swapchain;
    uint64_t timeout;
    VkSemaphore signalSemaphore;
    VkFence fence;
} AcquireNextImageRequest;

typedef struct SetIdleImageRequest {
    XWindowSwapchain* swapchain;
    uint8_t imageIndex;
    uint16_t maxFramerate;
} SetIdleImageRequest;

const VkPresentModeKHR supportedPresentModes[4] = {
    VK_PRESENT_MODE_IMMEDIATE_KHR,
    VK_PRESENT_MODE_MAILBOX_KHR,
    VK_PRESENT_MODE_FIFO_KHR,
    VK_PRESENT_MODE_FIFO_RELAXED_KHR
};

void getWindowSize(JMethods* jmethods, int windowId, short* outSize) {
    outSize[0] = (*jmethods->env)->CallShortMethod(jmethods->env, jmethods->obj, jmethods->getWindowWidth, windowId);
    outSize[1] = (*jmethods->env)->CallShortMethod(jmethods->env, jmethods->obj, jmethods->getWindowHeight, windowId);
}

static AHardwareBuffer* getWindowHardwareBuffer(JMethods* jmethods, int windowId, jboolean useHALPixelFormatBGRA8888) {
    jlong hardwareBufferPtr = (*jmethods->env)->CallLongMethod(jmethods->env, jmethods->obj, jmethods->getWindowHardwareBuffer, windowId, useHALPixelFormatBGRA8888);
    return (AHardwareBuffer*)hardwareBufferPtr;
}

static VkResult createWindowImage(XWindowSwapchain* swapchain, VkFormat imageFormat, VkImageUsageFlags imageUsage) {
    jboolean useHALPixelFormatBGRA8888 = imageFormat == VK_FORMAT_B8G8R8A8_UNORM || imageFormat == VK_FORMAT_B8G8R8A8_SRGB;
    AHardwareBuffer* hardwareBuffer = getWindowHardwareBuffer(swapchain->jmethods, swapchain->windowId, useHALPixelFormatBGRA8888);

    if (!hardwareBuffer) {
        logDriver("window image: no hardware buffer for window %d (format %d)", swapchain->windowId, imageFormat); // Pulse
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    }

    AHardwareBuffer_Desc ahbDesc = {0};
    AHardwareBuffer_describe(hardwareBuffer, &ahbDesc);
    swapchain->windowSize[0] = ahbDesc.width;
    swapchain->windowSize[1] = ahbDesc.height;

    VkExternalFormatANDROID externalFormatAndroid = {0};
    externalFormatAndroid.sType = VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_ANDROID;
    externalFormatAndroid.externalFormat = 0;

    VkExternalMemoryImageCreateInfo externalMemoryImageInfo = {0};
    externalMemoryImageInfo.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
    externalMemoryImageInfo.pNext = &externalFormatAndroid;
    externalMemoryImageInfo.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;

    BITMASK_UNSET(imageUsage, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    BITMASK_SET(imageUsage, VK_IMAGE_USAGE_TRANSFER_DST_BIT);

    VkImageCreateInfo imageInfo = {0};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.pNext = &externalMemoryImageInfo;
    imageInfo.flags = VK_IMAGE_CREATE_ALIAS_BIT;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = imageFormat;
    imageInfo.extent.width = swapchain->windowSize[0];
    imageInfo.extent.height = swapchain->windowSize[1];
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = imageUsage;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkResult result;
    result = vulkanWrapper.vkCreateImage(swapchain->device, &imageInfo, NULL, &swapchain->windowImage);
    LOG_IF_REFUSED("window image: vkCreateImage", result);
    if (result != VK_SUCCESS) return result;

    VkAndroidHardwareBufferPropertiesANDROID ahbProperties = {0};
    ahbProperties.sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID;
    result = vulkanWrapper.vkGetAndroidHardwareBufferPropertiesANDROID(swapchain->device, hardwareBuffer, &ahbProperties);
    LOG_IF_REFUSED("window image: vkGetAndroidHardwareBufferPropertiesANDROID", result);

    VkImportAndroidHardwareBufferInfoANDROID memoryImportInfo = {0};
    memoryImportInfo.sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID;
    memoryImportInfo.buffer = hardwareBuffer;

    VkMemoryDedicatedAllocateInfo memoryDedicatedInfo = {0};
    memoryDedicatedInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    memoryDedicatedInfo.pNext = &memoryImportInfo;
    memoryDedicatedInfo.image = swapchain->windowImage;
    memoryDedicatedInfo.buffer = VK_NULL_HANDLE;

    VkMemoryAllocateInfo memoryInfo = {0};
    memoryInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    memoryInfo.pNext = &memoryDedicatedInfo;
    memoryInfo.allocationSize = ahbProperties.allocationSize;
    memoryInfo.memoryTypeIndex = getMemoryTypeIndex(ahbProperties.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    result = vulkanWrapper.vkAllocateMemory(swapchain->device, &memoryInfo, NULL, &swapchain->windowMemory);
    if (result == VK_SUCCESS) result = vulkanWrapper.vkBindImageMemory(swapchain->device, swapchain->windowImage, swapchain->windowMemory, 0);
    logDriver("window image: buffer %ux%u stride %u format %u usage 0x%llx, %llu bytes, memory types 0x%x -> %u: VkResult %d", ahbDesc.width, ahbDesc.height, ahbDesc.stride, ahbDesc.format,
              (unsigned long long)ahbDesc.usage, (unsigned long long)ahbProperties.allocationSize, ahbProperties.memoryTypeBits, memoryInfo.memoryTypeIndex, result);
    return result;
}

static void destroyWindowImage(VkDevice device, XWindowSwapchain* swapchain) {
    if (swapchain->windowImage) {
        vulkanWrapper.vkDestroyImage(device, swapchain->windowImage, NULL);
        swapchain->windowImage = VK_NULL_HANDLE;
    }

    if (swapchain->windowMemory) {
        vulkanWrapper.vkFreeMemory(device, swapchain->windowMemory, NULL);
        swapchain->windowMemory = VK_NULL_HANDLE;
    }
}

static VkResult createOffscreenImage(XWindowSwapchain* swapchain, XWindowSwapchain_Image* swapchainImage, VkFormat imageFormat, VkImageUsageFlags imageUsage) {
    BITMASK_UNSET(imageUsage, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    BITMASK_SET(imageUsage, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);

    VkImageCreateInfo imageInfo = {0};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.flags = VK_IMAGE_CREATE_ALIAS_BIT;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = imageFormat;
    imageInfo.extent.width = swapchain->imageSize[0];
    imageInfo.extent.height = swapchain->imageSize[1];
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = imageUsage;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkResult result;
    result = vulkanWrapper.vkCreateImage(swapchain->device, &imageInfo, NULL, &swapchainImage->image);
    if (result != VK_SUCCESS) return result;

    VkMemoryRequirements memReqs;
    vulkanWrapper.vkGetImageMemoryRequirements(swapchain->device, swapchainImage->image, &memReqs);

    VkMemoryAllocateInfo memoryInfo = {0};
    memoryInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    memoryInfo.allocationSize = memReqs.size;
    memoryInfo.memoryTypeIndex = getMemoryTypeIndex(memReqs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    result = vulkanWrapper.vkAllocateMemory(swapchain->device, &memoryInfo, NULL, &swapchainImage->memory);
    if (result != VK_SUCCESS) return result;

    result = vulkanWrapper.vkBindImageMemory(swapchain->device, swapchainImage->image, swapchainImage->memory, 0);
    if (result != VK_SUCCESS) return result;

    VkFenceCreateInfo fenceInfo = {0};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    result = vulkanWrapper.vkCreateFence(swapchain->device, &fenceInfo, NULL, &swapchainImage->fence);
    return result;
}

int getMinImageCountForPresentMode(VkPresentModeKHR presentMode) {
    if (presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR)
        return 1;
    else if (presentMode == VK_PRESENT_MODE_MAILBOX_KHR)
        return 3;
    else
        return 2;
}

int indexOfPresentMode(VkPresentModeKHR presentMode) {
    for (int i = 0; i < ARRAY_SIZE(supportedPresentModes); i++) {
        if (supportedPresentModes[i] == presentMode) return i;
    }
    return -1;
}

static VkResult createCopyCommandBuffers(XWindowSwapchain* swapchain, uint32_t graphicsQueueIndex) {
    VkCommandPoolCreateInfo commandPoolInfo = {0};
    commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    commandPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    commandPoolInfo.queueFamilyIndex = graphicsQueueIndex;

    VkResult result = vulkanWrapper.vkCreateCommandPool(swapchain->device, &commandPoolInfo, NULL, &swapchain->commandPool);
    if (result != VK_SUCCESS) return result;

    VkCommandBufferAllocateInfo commandBufferInfo = {0};
    commandBufferInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    commandBufferInfo.commandPool = swapchain->commandPool;
    commandBufferInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commandBufferInfo.commandBufferCount = swapchain->imageCount;

    swapchain->commandBuffers = calloc(swapchain->imageCount, sizeof(VkCommandBuffer));
    result = vulkanWrapper.vkAllocateCommandBuffers(swapchain->device, &commandBufferInfo, swapchain->commandBuffers);
    return result;
}

static void setIdleImageThread(void* param) {
    SetIdleImageRequest* req = param;

    XWindowSwapchain_Image* swapchainImage = &req->swapchain->images[req->imageIndex];
    uint64_t frameTime = NSEC_PER_SEC / req->maxFramerate;
    uint64_t now = nanoTime();

    uint64_t lastIdleTime = req->swapchain->lastIdleTime > 0 ? req->swapchain->lastIdleTime : now;
    lastIdleTime = lastIdleTime <= (now - frameTime) ? now + frameTime : lastIdleTime + frameTime;
    uint64_t delayNanos = lastIdleTime - now;
    req->swapchain->lastIdleTime = lastIdleTime;

    struct timespec ts = {.tv_sec = 0, .tv_nsec = delayNanos};
    nanosleep(&ts, NULL);

    swapchainImage->acquired = false;
    req->swapchain->pendingTasks--;
    free(req);
}

VkSurfaceFormatKHR* getSurfaceFormats(uint32_t* formatCount) {
    static const VkFormat supportedFormats[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB};
    int supportedFormatCount = ARRAY_SIZE(supportedFormats);
    VkSurfaceFormatKHR* surfaceFormats = calloc(supportedFormatCount, sizeof(VkSurfaceFormatKHR));

    if (formatCount) *formatCount = supportedFormatCount;

    for (int i = 0; i < supportedFormatCount; i++) {
        surfaceFormats[i].format = supportedFormats[i];
        surfaceFormats[i].colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    }

    return surfaceFormats;
}

XWindowSwapchain* XWindowSwapchain_create(VkDevice device, uint32_t graphicsQueueIndex, VkSwapchainCreateInfoKHR* swapchainInfo, JMethods* jmethods, int windowId) {
    XWindowSwapchain* swapchain = calloc(1, sizeof(XWindowSwapchain));
    swapchain->device = device;
    swapchain->windowId = windowId;
    swapchain->presentMode = swapchainInfo->presentMode;
    swapchain->imageCount = swapchainInfo->minImageCount;
    swapchain->images = calloc(swapchain->imageCount, sizeof(XWindowSwapchain_Image));
    swapchain->jmethods = jmethods;
    swapchain->imageSize[0] = swapchainInfo->imageExtent.width;
    swapchain->imageSize[1] = swapchainInfo->imageExtent.height;
    swapchain->imageFormat = swapchainInfo->imageFormat;
    swapchain->imageUsage = swapchainInfo->imageUsage;
    swapchain->graphicsQueueIndex = graphicsQueueIndex;

    if (createWindowImage(swapchain, swapchainInfo->imageFormat, swapchainInfo->imageUsage) != VK_SUCCESS) goto error;
    if (createCopyCommandBuffers(swapchain, graphicsQueueIndex) != VK_SUCCESS) goto error;

    for (int i = 0; i < swapchain->imageCount; i++) {
        if (swapchain->presentMode != VK_PRESENT_MODE_IMMEDIATE_KHR) {
            VkResult result = createOffscreenImage(swapchain, &swapchain->images[i], swapchainInfo->imageFormat, swapchainInfo->imageUsage);
            LOG_IF_REFUSED("swapchain image", result);
            if (result != VK_SUCCESS) goto error;
        }
        else {
            swapchain->images[i].image = swapchain->windowImage;
            swapchain->images[i].memory = swapchain->windowMemory;
        }
    }

    vulkanWrapper.vkGetDeviceQueue(device, graphicsQueueIndex, 0, &swapchain->queue);
    return swapchain;

error:
    XWindowSwapchain_destroy(device, swapchain);
    return NULL;
}

// Pulse: how long to wait for one frame before going on without it (a driver that hangs must not take the app with it)
#define FRAME_TIMEOUT_NS 1000000000ull

/** Pulse: waits until the copy of this image to the window is really done. false: not within the time (the image stays pending). */
static bool waitForCopy(VkDevice device, XWindowSwapchain_Image* swapchainImage, uint64_t timeout) {
    if (!swapchainImage->pending) return true;
    VkResult result = vulkanWrapper.vkWaitForFences(device, 1, &swapchainImage->fence, VK_TRUE, timeout);
    if (result == VK_TIMEOUT) return false;
    LOG_IF_REFUSED("showing a frame: vkWaitForFences", result);
    swapchainImage->pending = false;
    return true;
}

void XWindowSwapchain_destroy(VkDevice device, XWindowSwapchain* swapchain) {
    if (!swapchain) return;

    // Pulse: a task on the thread pool may still use this swapchain, the GPU its images
    uint32_t busyWaitIter = 0;
    while (swapchain->pendingTasks > 0) busyWaitIter = busyWait(busyWaitIter);
    for (int i = 0; swapchain->images && i < swapchain->imageCount; i++) waitForCopy(device, &swapchain->images[i], FRAME_TIMEOUT_NS);

    destroyWindowImage(device, swapchain);

    if (swapchain->commandBuffers) {
        vulkanWrapper.vkFreeCommandBuffers(device, swapchain->commandPool, swapchain->imageCount, swapchain->commandBuffers);
        MEMFREE(swapchain->commandBuffers);
    }

    if (swapchain->commandPool) {
        vulkanWrapper.vkDestroyCommandPool(device, swapchain->commandPool, NULL);
        swapchain->commandPool = NULL;
    }

    for (int i = 0; i < swapchain->imageCount; i++) {
        XWindowSwapchain_Image* swapchainImage = &swapchain->images[i];

        if (swapchain->presentMode != VK_PRESENT_MODE_IMMEDIATE_KHR) {
            if (swapchainImage->image) {
                vulkanWrapper.vkDestroyImage(device, swapchainImage->image, NULL);
                swapchainImage->image = VK_NULL_HANDLE;
            }

            if (swapchainImage->memory) {
                vulkanWrapper.vkFreeMemory(device, swapchainImage->memory, NULL);
                swapchainImage->memory = VK_NULL_HANDLE;
            }
        }

        if (swapchainImage->fence) {
            vulkanWrapper.vkDestroyFence(device, swapchainImage->fence, NULL);
            swapchainImage->fence = VK_NULL_HANDLE;
        }
    }

    MEMFREE(swapchain->images);
    MEMFREE(swapchain);
}

/** Pulse: the first image nobody uses, or -1. */
static int findIdleImage(XWindowSwapchain* swapchain) {
    for (int i = 0; i < swapchain->imageCount; i++) {
        XWindowSwapchain_Image* swapchainImage = &swapchain->images[i];
        if (swapchainImage->acquired || !waitForCopy(swapchain->device, swapchainImage, 0)) continue;
        swapchainImage->acquired = true;
        return i;
    }
    return -1;
}

static void finishAcquire(AcquireNextImageRequest* req, int imageIndex, VkResult result) {
    // Pulse: "suboptimal" is a success, so it needs an image as well
    if (result == VK_SUCCESS && RingBuffer_hasStatus(req->context->clientRing, SWAPCHAIN_STATUS_SUBOPTIMAL)) result = VK_SUBOPTIMAL_KHR;

    if (result >= 0 && imageIndex >= 0 && (req->signalSemaphore || req->fence)) {
        VkSubmitInfo submitInfo = {0};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        if (req->signalSemaphore) {
            submitInfo.pSignalSemaphores = &req->signalSemaphore;
            submitInfo.signalSemaphoreCount = 1;
        }

        pthread_mutex_lock(&req->context->queueMutex);
        VkResult submitResult = vulkanWrapper.vkQueueSubmit(req->swapchain->queue, 1, &submitInfo, req->fence);
        pthread_mutex_unlock(&req->context->queueMutex);
        LOG_IF_REFUSED("getting an image: vkQueueSubmit", submitResult);

        if (submitResult != VK_SUCCESS) {
            req->swapchain->images[imageIndex].acquired = false;
            imageIndex = -1;
            result = submitResult;
        }
    }

    char outputBuffer[8];
    *(int*)(outputBuffer + 0) = result;
    *(int*)(outputBuffer + 4) = imageIndex;
    RingBuffer_write(req->responseRing, outputBuffer, sizeof(outputBuffer));
}

static void acquireNextImageThread(void* param) {
    AcquireNextImageRequest* req = param;
    VkResult result = VK_SUCCESS;
    uint64_t endTime = nanoTime() + req->timeout;

    int imageIndex = -1;
    uint32_t busyWaitIter = 0;
    while (req->context->status >= 0) {
        imageIndex = findIdleImage(req->swapchain);
        if (imageIndex >= 0) break;

        if (req->timeout != UINT64_MAX && nanoTime() > endTime) {
            result = VK_TIMEOUT;
            break;
        }

        busyWaitIter = busyWait(busyWaitIter);
    }

    if (req->context->status < 0) result = req->context->status;

    finishAcquire(req, imageIndex, result);
    req->swapchain->pendingTasks--;
    free(req);
}

void XWindowSwapchain_acquireNextImage(XWindowSwapchain* swapchain, VkContext* context, uint64_t timeout, VkSemaphore signalSemaphore, VkFence fence, ringid_t ringId) {
    short windowSize[2];
    getWindowSize(swapchain->jmethods, swapchain->windowId, windowSize);

    if (swapchain->imageSize[0] != windowSize[0] || swapchain->imageSize[1] != windowSize[1]) {
        RingBuffer_setStatus(context->clientRing, SWAPCHAIN_STATUS_SUBOPTIMAL);
    }

    AcquireNextImageRequest request = {0};
    request.responseRing = context->ringPool[ringId].ring;
    request.context = context;
    request.swapchain = swapchain;
    request.signalSemaphore = signalSemaphore;
    request.fence = fence;
    request.timeout = timeout;

    // Pulse: there is nearly always an idle image, so answer right here. The thread pool is only for waiting.
    const int imageIndex = findIdleImage(swapchain);
    if (imageIndex >= 0 || timeout == 0) {
        finishAcquire(&request, imageIndex, imageIndex >= 0 ? VK_SUCCESS : VK_NOT_READY);
        return;
    }

    AcquireNextImageRequest* acquireNextImageRequest = calloc(1, sizeof(AcquireNextImageRequest));
    *acquireNextImageRequest = request;
    swapchain->pendingTasks++;
    ThreadPool_run(context->threadPool, acquireNextImageThread, acquireNextImageRequest);
}

/** Pulse: the window has changed size since the swapchain was made. Take its new buffer: a plug-in that draws only
    when something changes would otherwise leave the window empty until it is touched. */
static void followWindowSize(XWindowSwapchain* swapchain) {
    short windowSize[2];
    getWindowSize(swapchain->jmethods, swapchain->windowId, windowSize);
    if (windowSize[0] <= 0 || windowSize[1] <= 0) return;
    if (swapchain->windowImage && windowSize[0] == swapchain->windowSize[0] && windowSize[1] == swapchain->windowSize[1]) return;

    for (int i = 0; i < swapchain->imageCount; i++) {
        if (!waitForCopy(swapchain->device, &swapchain->images[i], FRAME_TIMEOUT_NS)) return;
    }
    destroyWindowImage(swapchain->device, swapchain);
    if (createWindowImage(swapchain, swapchain->imageFormat, swapchain->imageUsage) != VK_SUCCESS) destroyWindowImage(swapchain->device, swapchain);
}

static void changeWindowImageLayout(XWindowSwapchain* swapchain, VkCommandBuffer commandBuffer, VkImageLayout from, VkImageLayout to, bool handOver) {
    VkImageMemoryBarrier barrier = {0};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = from == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = handOver ? 0 : VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = handOver ? swapchain->graphicsQueueIndex : VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = handOver ? VK_QUEUE_FAMILY_FOREIGN_EXT : VK_QUEUE_FAMILY_IGNORED;
    barrier.image = swapchain->windowImage;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;

    vulkanWrapper.vkCmdPipelineBarrier(commandBuffer, from == VK_IMAGE_LAYOUT_UNDEFINED ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       handOver ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
}

void XWindowSwapchain_presentImage(XWindowSwapchain* swapchain, VkContext* context, uint32_t imageIndex, VkSemaphore* waitSemaphores, uint32_t waitSemaphoreCount) {
    if (swapchain->presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR) {
        (*swapchain->jmethods->env)->CallVoidMethod(swapchain->jmethods->env, swapchain->jmethods->obj,
                                                    swapchain->jmethods->updateWindowContent, swapchain->windowId);
        swapchain->images[imageIndex].acquired = false;
        return;
    }

    followWindowSize(swapchain);

    XWindowSwapchain_Image* swapchainImage = &swapchain->images[imageIndex];
    VkCommandBuffer commandBuffer = swapchain->commandBuffers[imageIndex];

    VkCommandBufferBeginInfo beginInfo = {0};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vulkanWrapper.vkBeginCommandBuffer(commandBuffer, &beginInfo);

    // Pulse: the layouts are the ones the driver is told (Mali skips tiles it believes unchanged), and the buffer is
    // handed over to the app's OpenGL screen. The swapchain image comes here as TRANSFER_SRC (see shownLayout).
    if (swapchain->windowImage) {
        changeWindowImageLayout(swapchain, commandBuffer, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, false);

        if (swapchain->windowSize[0] > swapchain->imageSize[0] || swapchain->windowSize[1] > swapchain->imageSize[1]) {
            const VkClearColorValue black = {.float32 = {0.0f, 0.0f, 0.0f, 1.0f}};
            const VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vulkanWrapper.vkCmdClearColorImage(commandBuffer, swapchain->windowImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
            changeWindowImageLayout(swapchain, commandBuffer, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, false);
        }

        VkImageCopy region = {0};
        region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.srcSubresource.layerCount = 1;
        region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.dstSubresource.layerCount = 1;
        region.extent.width = MIN(swapchain->imageSize[0], swapchain->windowSize[0]);
        region.extent.height = MIN(swapchain->imageSize[1], swapchain->windowSize[1]);
        region.extent.depth = 1;

        vulkanWrapper.vkCmdCopyImage(commandBuffer, swapchainImage->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, swapchain->windowImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        changeWindowImageLayout(swapchain, commandBuffer, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, true);
    }
    vulkanWrapper.vkEndCommandBuffer(commandBuffer);

    VkSubmitInfo submitInfo = {0};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;
    submitInfo.waitSemaphoreCount = waitSemaphoreCount;
    submitInfo.pWaitSemaphores = waitSemaphores;

    VkPipelineStageFlags waitDstStageMask[waitSemaphoreCount + 1];
    if (waitSemaphoreCount > 0) {
        // Pulse: what waits here is a copy, not drawing: waiting at COLOR_ATTACHMENT_OUTPUT let the copy run before the picture was drawn
        for (int i = 0; i < waitSemaphoreCount; i++) waitDstStageMask[i] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        submitInfo.pWaitDstStageMask = waitDstStageMask;
    }

    pthread_mutex_lock(&context->queueMutex);
    vulkanWrapper.vkResetFences(swapchain->device, 1, &swapchainImage->fence);
    VkResult result = vulkanWrapper.vkQueueSubmit(swapchain->queue, 1, &submitInfo, swapchainImage->fence);
    pthread_mutex_unlock(&context->queueMutex);
    LOG_IF_REFUSED("showing a frame: vkQueueSubmit", result);

    // Pulse: the app's screen reads the buffer as soon as it is told to, so tell it when the copy is done. Told earlier, it could
    // keep showing the frame before (or nothing), and a plug-in that draws only when something changes sends no other one.
    swapchainImage->pending = result == VK_SUCCESS;
    if (!waitForCopy(swapchain->device, swapchainImage, FRAME_TIMEOUT_NS)) logDriver("a frame took more than a second to reach the window");

    (*swapchain->jmethods->env)->CallVoidMethod(swapchain->jmethods->env, swapchain->jmethods->obj,
                                                swapchain->jmethods->updateWindowContent, swapchain->windowId);

    if (swapchain->presentMode == VK_PRESENT_MODE_FIFO_KHR) {
        SetIdleImageRequest* setIdleImageRequest = calloc(1, sizeof(SetIdleImageRequest));
        setIdleImageRequest->swapchain = swapchain;
        setIdleImageRequest->imageIndex = imageIndex;
        setIdleImageRequest->maxFramerate = context->maxFramerate;
        swapchain->pendingTasks++;
        ThreadPool_run(context->threadPool, setIdleImageThread, setIdleImageRequest);
    }
    else swapchainImage->acquired = false;
}
