#include "device_vk.h"

#include <limits>
#include <vector>

#include "fsrunityplugin.h"


bool DeviceVK::InternalInit()
{
    if (m_pUnityInterfaces != nullptr) {
        m_pUnityGraphicsVulkan = m_pUnityInterfaces->Get<IUnityGraphicsVulkanV2>();
        if (m_pUnityGraphicsVulkan != nullptr) {
            m_VkDevice = m_pUnityGraphicsVulkan->Instance().device;
            m_VkQueue = m_pUnityGraphicsVulkan->Instance().graphicsQueue;

            //VkSemaphoreTypeCreateInfo typeCreateInfo = {};
            //typeCreateInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
            //typeCreateInfo.pNext = nullptr;
            //typeCreateInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
            //typeCreateInfo.initialValue = m_SemaphoreValue;

            //VkSemaphoreCreateInfo createInfo = {};
            //createInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            //createInfo.pNext = &typeCreateInfo;
            //createInfo.flags = 0;
            //VkResult res = vkCreateSemaphore(m_VkDevice, &createInfo, nullptr, &m_VkSemaphore);
            //if (res != VK_SUCCESS) {
            //    FSR_ERROR("Failed to create queue semaphore!");
            //}
        }
    }
    return m_VkDevice != VK_NULL_HANDLE;
}

void DeviceVK::InternalDestroy()
{
    Wait();
    for (auto& commandBuffer : m_CommandBufferList) {
        vkFreeCommandBuffers(m_VkDevice, commandBuffer.vkCommandPool, 1, &commandBuffer.vkCommandBuffer);
        vkDestroyCommandPool(m_VkDevice, commandBuffer.vkCommandPool, nullptr);
        vkDestroyFence(m_VkDevice, commandBuffer.vkFence, nullptr);
    }
    m_CommandBufferList.clear();
    //if (m_VkSemaphore != VK_NULL_HANDLE) {
    //    vkDestroySemaphore(m_VkDevice, m_VkSemaphore, nullptr);
    //}
    for (auto& pair : m_ImageViews) {
        vkDestroyImageView(m_VkDevice, pair.second.view, nullptr);
    }
    m_ImageViews.clear();
    m_VkDevice = VK_NULL_HANDLE;
    m_VkQueue = VK_NULL_HANDLE;
    m_pUnityGraphicsVulkan = nullptr;
}

// A Unity render buffer is accessed through AccessRenderBufferTexture, and a native texture through AccessTexture.
bool DeviceVK::AccessTexture(void* resource, bool isRenderBuffer, VkImageLayout layout, VkPipelineStageFlags stages, VkAccessFlags access, UnityVulkanResourceAccessMode accessMode, UnityVulkanImage* outImage)
{
    if (isRenderBuffer) {
        return m_pUnityGraphicsVulkan->AccessRenderBufferTexture(static_cast<UnityRenderBuffer>(resource), UnityVulkanWholeImage, layout, stages, access, accessMode, outImage);
    }
    return m_pUnityGraphicsVulkan->AccessTexture(resource, UnityVulkanWholeImage, layout, stages, access, accessMode, outImage);
}

void* DeviceVK::GetNativeResource(void* resource, void* desc, NativeResourceState state, bool isBuffer, bool isRenderBuffer)
{
    if (resource) {
        if (isBuffer) {
            UnityVulkanBuffer vulkanBuffer = {};
            if (m_pUnityGraphicsVulkan != nullptr) {
                bool success = m_pUnityGraphicsVulkan->AccessBuffer(
                    resource,
                    static_cast<VkPipelineStageFlags>(state.stage),
                    static_cast<VkAccessFlags>(state.access),
                    kUnityVulkanResourceAccess_PipelineBarrier,
                    &vulkanBuffer
                );
            }
            if (desc) {
                *static_cast<UnityVulkanBuffer*>(desc) = vulkanBuffer;
            }
            return vulkanBuffer.buffer;
        } else {
            UnityVulkanImage vulkanImage = {};
            if (m_pUnityGraphicsVulkan != nullptr) {
                UnityVulkanImage observedImage = {};
                bool success = AccessTexture(
                    resource,
                    isRenderBuffer,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    0,
                    0,
                    kUnityVulkanResourceAccess_ObserveOnly,
                    &observedImage
                );
                VkImageAspectFlags imageAspect = 0;
                if (success) {
                    if ((observedImage.aspect & VK_IMAGE_ASPECT_COLOR_BIT) != 0) {
                        imageAspect = VK_IMAGE_ASPECT_COLOR_BIT;
                    } else if ((observedImage.aspect & VK_IMAGE_ASPECT_DEPTH_BIT) != 0) {
                        imageAspect = VK_IMAGE_ASPECT_DEPTH_BIT;
                    } else if ((observedImage.aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0) {
                        imageAspect = VK_IMAGE_ASPECT_STENCIL_BIT;
                    }
                }
                if (imageAspect != 0) {
                    const VkImageLayout imageLayout = static_cast<VkImageLayout>(state.layout);
                    success = AccessTexture(
                        resource,
                        isRenderBuffer,
                        imageLayout,
                        static_cast<VkPipelineStageFlags>(state.stage),
                        static_cast<VkAccessFlags>(state.access),
                        kUnityVulkanResourceAccess_PipelineBarrier,
                        &vulkanImage
                    );
                } else {
                    success = false;
                }
                UnityVulkanRecordingState recordingState = {};
                if (success) {
                    success = m_pUnityGraphicsVulkan->CommandRecordingState(
                        &recordingState,
                        kUnityVulkanGraphicsQueueAccess_DontCare
                    );
                    if (success) {
                        for (auto it = m_ImageViews.begin(); it != m_ImageViews.end();) {
                            if (it->second.lastUsedFrame <= recordingState.safeFrameNumber && it->second.lastUsedFrame < recordingState.currentFrameNumber) {
                                vkDestroyImageView(m_VkDevice, it->second.view, nullptr);
                                it = m_ImageViews.erase(it);
                            } else {
                                ++it;
                            }
                        }
                    }
                }
                if (success) {
                    auto it = m_ImageViews.find(vulkanImage.image);
                    if (it == m_ImageViews.end()) {
                        VkImageViewCreateInfo viewInfo = {};
                        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                        viewInfo.image = vulkanImage.image;
                        viewInfo.viewType = vulkanImage.type == VK_IMAGE_TYPE_1D
                            ? (vulkanImage.layers > 1 ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_1D)
                            : vulkanImage.type == VK_IMAGE_TYPE_3D
                                ? VK_IMAGE_VIEW_TYPE_3D
                                : (vulkanImage.layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D);
                        viewInfo.format = vulkanImage.format;
                        viewInfo.subresourceRange.aspectMask = imageAspect;
                        viewInfo.subresourceRange.baseMipLevel = 0;
                        viewInfo.subresourceRange.levelCount = vulkanImage.mipCount;
                        viewInfo.subresourceRange.baseArrayLayer = 0;
                        viewInfo.subresourceRange.layerCount = vulkanImage.layers;

                        ImageViewEntry entry = {};
                        VkResult result = vkCreateImageView(m_VkDevice, &viewInfo, nullptr, &entry.view);
                        if (result == VK_SUCCESS) {
                            entry.lastUsedFrame = recordingState.currentFrameNumber;
                            it = m_ImageViews.emplace(vulkanImage.image, entry).first;
                        } else {
                            FSR_ERROR("Failed to create Vulkan image view");
                        }
                    } else {
                        it->second.lastUsedFrame = recordingState.currentFrameNumber;
                    }
                    if (it != m_ImageViews.end()) {
                        vulkanImage.reserved[0] = it->second.view;
                    }
                }

            }
            if (desc) {
                *static_cast<UnityVulkanImage*>(desc) = vulkanImage;
            }
            return vulkanImage.image;
        }
    }
    return nullptr;
}

void* DeviceVK::GetNativeResourceByID(UnityTextureID textureID, void* desc, NativeResourceState state)
{
    UnityVulkanImage vulkanImage = {};
    if (m_pUnityGraphicsVulkan != nullptr) {
        UnityVulkanImage observedImage = {};
        bool success = m_pUnityGraphicsVulkan->AccessTextureByID(
            textureID,
            UnityVulkanWholeImage,
            VK_IMAGE_LAYOUT_UNDEFINED,
            0,
            0,
            kUnityVulkanResourceAccess_ObserveOnly,
            &observedImage
        );
        VkImageAspectFlags imageAspect = 0;
        if (success) {
            if ((observedImage.aspect & VK_IMAGE_ASPECT_COLOR_BIT) != 0) {
                imageAspect = VK_IMAGE_ASPECT_COLOR_BIT;
            } else if ((observedImage.aspect & VK_IMAGE_ASPECT_DEPTH_BIT) != 0) {
                imageAspect = VK_IMAGE_ASPECT_DEPTH_BIT;
            } else if ((observedImage.aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0) {
                imageAspect = VK_IMAGE_ASPECT_STENCIL_BIT;
            }
        }
        if (imageAspect != 0) {
            const VkImageLayout imageLayout = static_cast<VkImageLayout>(state.layout);
            success = m_pUnityGraphicsVulkan->AccessTextureByID(
                textureID,
                UnityVulkanWholeImage,
                imageLayout,
                static_cast<VkPipelineStageFlags>(state.stage),
                static_cast<VkAccessFlags>(state.access),
                kUnityVulkanResourceAccess_PipelineBarrier,
                &vulkanImage
            );
        } else {
            success = false;
        }
        UnityVulkanRecordingState recordingState = {};
        if (success) {
            success = m_pUnityGraphicsVulkan->CommandRecordingState(
                &recordingState,
                kUnityVulkanGraphicsQueueAccess_DontCare
            );
            if (success) {
                for (auto it = m_ImageViews.begin(); it != m_ImageViews.end();) {
                    if (it->second.lastUsedFrame <= recordingState.safeFrameNumber && it->second.lastUsedFrame < recordingState.currentFrameNumber) {
                        vkDestroyImageView(m_VkDevice, it->second.view, nullptr);
                        it = m_ImageViews.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
        }
        if (success) {
            auto it = m_ImageViews.find(vulkanImage.image);
            if (it == m_ImageViews.end()) {
                VkImageViewCreateInfo viewInfo = {};
                viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                viewInfo.image = vulkanImage.image;
                viewInfo.viewType = vulkanImage.type == VK_IMAGE_TYPE_1D
                    ? (vulkanImage.layers > 1 ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_1D)
                    : vulkanImage.type == VK_IMAGE_TYPE_3D
                        ? VK_IMAGE_VIEW_TYPE_3D
                        : (vulkanImage.layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D);
                viewInfo.format = vulkanImage.format;
                viewInfo.subresourceRange.aspectMask = imageAspect;
                viewInfo.subresourceRange.baseMipLevel = 0;
                viewInfo.subresourceRange.levelCount = vulkanImage.mipCount;
                viewInfo.subresourceRange.baseArrayLayer = 0;
                viewInfo.subresourceRange.layerCount = vulkanImage.layers;

                ImageViewEntry entry = {};
                VkResult result = vkCreateImageView(m_VkDevice, &viewInfo, nullptr, &entry.view);
                if (result == VK_SUCCESS) {
                    entry.lastUsedFrame = recordingState.currentFrameNumber;
                    it = m_ImageViews.emplace(vulkanImage.image, entry).first;
                } else {
                    FSR_ERROR("Failed to create Vulkan image view");
                }
            } else {
                it->second.lastUsedFrame = recordingState.currentFrameNumber;
            }
            if (it != m_ImageViews.end()) {
                vulkanImage.reserved[0] = it->second.view;
            }
        }
    }
    if (desc) {
        *static_cast<UnityVulkanImage*>(desc) = vulkanImage;
    }
    return vulkanImage.image;
}

void* DeviceVK::GetNativeCommandList()
{
    VkCommandPool vkCommandPool = VK_NULL_HANDLE;
    VkCommandBuffer vkCommandBuffer = VK_NULL_HANDLE;
    if (m_VkDevice != VK_NULL_HANDLE) {
        //if (m_VkSemaphore != VK_NULL_HANDLE) {
        //    uint64_t semaphoreValue = 0;
        //    vkGetSemaphoreCounterValue(m_VkDevice, m_VkSemaphore, &semaphoreValue);
        //    for (auto& commandBuffer : m_CommandBufferList) {
        //        if (semaphoreValue >= commandBuffer.semaphoreValue) {
        //            vkCommandPool = commandBuffer.vkCommandPool;
        //            vkCommandBuffer = commandBuffer.vkCommandBuffer;
        //            commandBuffer.semaphoreValue = (std::numeric_limits<uint64_t>::max)();
        //            break;
        //        }
        //    }
        //}

        for (auto& commandBuffer : m_CommandBufferList) {
            VkResult res = vkGetFenceStatus(m_VkDevice, commandBuffer.vkFence);
            if (res == VK_SUCCESS) {
                vkCommandPool = commandBuffer.vkCommandPool;
                vkCommandBuffer = commandBuffer.vkCommandBuffer;
                commandBuffer.semaphoreValue = (std::numeric_limits<uint64_t>::max)();
                break;
            }
        }
    }
    if (vkCommandBuffer == VK_NULL_HANDLE) {
        if (m_VkDevice != VK_NULL_HANDLE) {
            if (m_pUnityGraphicsVulkan != nullptr) {
                VkCommandPoolCreateInfo poolInfo = {};
                poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
                poolInfo.pNext = nullptr;
                poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
                poolInfo.queueFamilyIndex = m_pUnityGraphicsVulkan->Instance().queueFamilyIndex;

                VkResult res = vkCreateCommandPool(m_VkDevice, &poolInfo, nullptr, &vkCommandPool);
                if (res != VK_SUCCESS) {
                    FSR_ERROR("Failed to create queue command pool!");
                }

                VkCommandBufferAllocateInfo allocInfo = {};
                allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
                allocInfo.pNext = nullptr;
                allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                allocInfo.commandPool = vkCommandPool;
                allocInfo.commandBufferCount = 1;

                res = vkAllocateCommandBuffers(m_VkDevice, &allocInfo, &vkCommandBuffer);
                if (res != VK_SUCCESS) {
                    FSR_ERROR("Failed to allocate a command buffer");
                }

                VkFenceCreateInfo fenceInfo = {};
                fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
                fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

                VkFence fence = VK_NULL_HANDLE;
                res = vkCreateFence(m_VkDevice, &fenceInfo, nullptr, &fence);
                if (res != VK_SUCCESS) {
                    FSR_ERROR("Failed to create a fence");
                }

                m_CommandBufferList.emplace_back();
                CommandBuffer& commandBuffer = m_CommandBufferList.back();
                commandBuffer.vkCommandPool = vkCommandPool;
                commandBuffer.vkCommandBuffer = vkCommandBuffer;
                commandBuffer.semaphoreValue = (std::numeric_limits<uint64_t>::max)();
                commandBuffer.vkFence = fence;
                commandBuffer.submitPending = false;
                commandBuffer.submitResult = VK_SUCCESS;
            }
        }
    } else {
        vkResetCommandPool(m_VkDevice, vkCommandPool, 0);
        //vkResetCommandBuffer(vkCommandBuffer, 0);
    }

    if (vkCommandBuffer != VK_NULL_HANDLE) {
        VkCommandBufferBeginInfo beginInfo = {};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.pNext = nullptr;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        beginInfo.pInheritanceInfo = nullptr;

        VkResult res = vkBeginCommandBuffer(vkCommandBuffer, &beginInfo);
        if (res != VK_SUCCESS) {
            FSR_ERROR("Failed to begin a command buffer");
        }
    }
    return vkCommandBuffer;
}

void UNITY_INTERFACE_API DeviceVK::QueueSubmitCallback(int eventID, void* userData)
{
    CommandBuffer* commandBuffer = static_cast<CommandBuffer*>(userData);
    if (commandBuffer != nullptr) {
        VkCommandBuffer nativeCommandBuffer = commandBuffer->vkCommandBuffer;
        VkSubmitInfo submitInfo = {};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &nativeCommandBuffer;

        VkResult result = vkQueueSubmit(static_cast<DeviceVK*>(&Device::GetInstance())->m_VkQueue, 1, &submitInfo, commandBuffer->vkFence);
        {
            std::lock_guard<std::mutex> lock(commandBuffer->mutex);
            commandBuffer->submitResult = result;
            commandBuffer->submitPending = false;
        }
        commandBuffer->condition.notify_all();

        if (result != VK_SUCCESS) {
            FSR_ERROR("Failed to submit Vulkan command buffer");
        }
    }
}

uint64_t DeviceVK::ExecuteCommandList(void* commandList)
{
    if (m_pUnityGraphicsVulkan != nullptr) {
        vkEndCommandBuffer(static_cast<VkCommandBuffer>(commandList));

        ++m_SemaphoreValue;

        CommandBuffer* pCommandBuffer = nullptr;
        VkFence fence = VK_NULL_HANDLE;
        for (auto& commandBuffer : m_CommandBufferList) {
            if (commandList == commandBuffer.vkCommandBuffer) {
                commandBuffer.semaphoreValue = m_SemaphoreValue;

                VkResult res = vkResetFences(m_VkDevice, 1, &commandBuffer.vkFence);
                if (res != VK_SUCCESS) {
                    FSR_ERROR("Failed to reset fence");
                }

                fence = commandBuffer.vkFence;

                std::lock_guard<std::mutex> lock(commandBuffer.mutex);
                commandBuffer.semaphoreValue = m_SemaphoreValue;
                commandBuffer.submitResult = VK_SUCCESS;
                commandBuffer.submitPending = true;

                pCommandBuffer = &commandBuffer;

                break;
            }
        }

        /*
        VkSubmitInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        info.pNext = nullptr;
        info.waitSemaphoreCount = 0;
        info.pWaitSemaphores = nullptr;
        info.pWaitDstStageMask = nullptr;
        info.pCommandBuffers = reinterpret_cast<VkCommandBuffer*>(&commandList);
        info.commandBufferCount = 1;
        //info.signalSemaphoreCount = 1;
        //info.pSignalSemaphores = &m_VkSemaphore;

        //VkTimelineSemaphoreSubmitInfo semaphoreSubmitInfo = {};
        //semaphoreSubmitInfo.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        //semaphoreSubmitInfo.pNext = nullptr;
        //semaphoreSubmitInfo.waitSemaphoreValueCount = 0;
        //semaphoreSubmitInfo.pWaitSemaphoreValues = nullptr;
        //semaphoreSubmitInfo.signalSemaphoreValueCount = 1;
        //semaphoreSubmitInfo.pSignalSemaphoreValues = &m_SemaphoreValue;

        //info.pNext = &semaphoreSubmitInfo;

        //VkResult res = vkQueueSubmit(m_VkQueue, 1, &info, VK_NULL_HANDLE);
        VkResult res = vkQueueSubmit(m_VkQueue, 1, &info, fence);
        if (res != VK_SUCCESS) {
            FSR_ERROR("Failed to submit queue");
        }
        */

        if (pCommandBuffer != nullptr) {
            m_pUnityGraphicsVulkan->AccessQueue(&DeviceVK::QueueSubmitCallback, 0, pCommandBuffer, true);
        }
    }
    return m_SemaphoreValue;
}

void DeviceVK::Wait()
{
    if (m_VkDevice != VK_NULL_HANDLE) {
        //if (m_VkSemaphore != VK_NULL_HANDLE) {
        //    for (auto& commandBuffer : m_CommandBufferList) {
        //        VkSemaphoreWaitInfo waitInfo = {};
        //        waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        //        waitInfo.pNext = nullptr;
        //        waitInfo.flags = 0;
        //        waitInfo.semaphoreCount = 1;
        //        waitInfo.pSemaphores = &m_VkSemaphore;
        //        waitInfo.pValues = &commandBuffer.semaphoreValue;
        //        VkResult res = vkWaitSemaphores(m_VkDevice, &waitInfo, UINT64_MAX);
        //        if (res != VK_SUCCESS) {
        //            FSR_ERROR("Failed to wait on the queue semaphore.");
        //        }
        //    }
        //}

        auto waitForCommandBuffer = [](CommandBuffer& commandBuffer)
        {
            std::unique_lock<std::mutex> lock(commandBuffer.mutex);
            commandBuffer.condition.wait(lock, [&commandBuffer]() { return !commandBuffer.submitPending; });
            return commandBuffer.submitResult == VK_SUCCESS;
        };

        std::vector<VkFence> fences = {};
        for (auto& commandBuffer : m_CommandBufferList) {
            if (waitForCommandBuffer(commandBuffer)) {
                fences.push_back(commandBuffer.vkFence);
            }
        }
        if (!fences.empty()) {
            VkResult res = vkWaitForFences(m_VkDevice, static_cast<uint32_t>(fences.size()), fences.data(), VK_TRUE, UINT64_MAX);
            if (res != VK_SUCCESS) {
                FSR_ERROR("Failed to wait for fences.");
            }
        }
    }
}

void DeviceVK::Wait(uint64_t fenceValue)
{
    if (m_VkDevice != VK_NULL_HANDLE) {
        //if (m_VkSemaphore != VK_NULL_HANDLE) {
        //    VkSemaphoreWaitInfo waitInfo = {};
        //    waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        //    waitInfo.pNext = nullptr;
        //    waitInfo.flags = 0;
        //    waitInfo.semaphoreCount = 1;
        //    waitInfo.pSemaphores = &m_VkSemaphore;
        //    waitInfo.pValues = &fenceValue;
        //    VkResult res = vkWaitSemaphores(m_VkDevice, &waitInfo, UINT64_MAX);
        //    if (res != VK_SUCCESS) {
        //        FSR_ERROR("Failed to wait on the queue semaphore.");
        //    }
        //}

        auto waitForCommandBuffer = [](CommandBuffer& commandBuffer)
        {
            std::unique_lock<std::mutex> lock(commandBuffer.mutex);
            commandBuffer.condition.wait(lock, [&commandBuffer]() { return !commandBuffer.submitPending; });
            return commandBuffer.submitResult == VK_SUCCESS;
        };

        std::vector<VkFence> fences = {};
        for (auto& commandBuffer : m_CommandBufferList) {
            if (commandBuffer.semaphoreValue <= fenceValue && waitForCommandBuffer(commandBuffer)) {
                fences.push_back(commandBuffer.vkFence);
            }
        }
        if (!fences.empty()) {
            VkResult res = vkWaitForFences(m_VkDevice, static_cast<uint32_t>(fences.size()), fences.data(), VK_TRUE, UINT64_MAX);
            if (res != VK_SUCCESS) {
                FSR_ERROR("Failed to wait for fences.");
            }
        }
    }
}
