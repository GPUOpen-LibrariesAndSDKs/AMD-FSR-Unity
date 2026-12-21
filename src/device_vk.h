#pragma once

#include <condition_variable>
#include <deque>
#include <mutex>
#include <unordered_map>

#include "IUnityGraphics.h"
#include "IUnityGraphicsVulkan.h"
#include "device.h"


class DeviceVK : public Device
{
private:
    DeviceVK() = default;
    friend class Device;

public:
    virtual UnityGfxRenderer GetDeviceType() override { return kUnityGfxRendererVulkan; }
    virtual void* GetGraphicsInterfaces() override { return m_pUnityGraphicsVulkan; }
    virtual void* GetNativeResource(void* resource, void* desc = nullptr, NativeResourceState state = {}, bool isBuffer = false, bool isRenderBuffer = false) override;
    virtual void* GetNativeResourceByID(UnityTextureID textureID, void* desc = nullptr, NativeResourceState state = {}) override;
    virtual void* GetNativeDevice() override { return m_VkDevice; }
    virtual void* GetNativeCommandList() override;
    virtual uint64_t ExecuteCommandList(void* commandList) override;
    virtual void Wait() override;
    virtual void Wait(uint64_t fenceValue) override;

private:
    virtual bool InternalInit() override;
    virtual void InternalDestroy() override;
    bool AccessTexture(void* resource, bool isRenderBuffer, VkImageLayout layout, VkPipelineStageFlags stages, VkAccessFlags access, UnityVulkanResourceAccessMode accessMode, UnityVulkanImage* outImage);

    static void UNITY_INTERFACE_API QueueSubmitCallback(int eventID, void* userData);

private:
    IUnityGraphicsVulkanV2* m_pUnityGraphicsVulkan = nullptr;

    VkDevice m_VkDevice = VK_NULL_HANDLE;
    VkQueue m_VkQueue = VK_NULL_HANDLE;
    //VkSemaphore m_VkSemaphore = VK_NULL_HANDLE;
    uint64_t m_SemaphoreValue = 0;

    struct CommandBuffer
    {
        VkCommandPool vkCommandPool;
        VkCommandBuffer vkCommandBuffer;
        uint64_t semaphoreValue;
        VkFence vkFence;
        bool submitPending;
        VkResult submitResult;
        std::mutex mutex;
        std::condition_variable condition;
    };
    std::deque<CommandBuffer> m_CommandBufferList = {};

    struct ImageViewEntry
    {
        VkImageView view;
        uint64_t lastUsedFrame;
    };
    std::unordered_map<VkImage, ImageViewEntry> m_ImageViews = {};
};