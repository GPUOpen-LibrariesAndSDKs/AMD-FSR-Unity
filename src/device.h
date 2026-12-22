#pragma once

#include <cstdint>

#include "IUnityInterface.h"
#include "IUnityGraphics.h"


struct NativeResourceState
{
    union
    {
        uint32_t state;
        uint32_t layout;
    };
    uint32_t stage;
    uint32_t access;
};

class Device
{
public:
    static Device& GetInstance(UnityGfxRenderer deviceType = kUnityGfxRendererNull);

protected:
    Device() = default;

private:
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    Device(const Device&&) = delete;
    Device& operator=(const Device&&) = delete;

public:
    virtual ~Device() { Destroy(); }
    bool Init(IUnityInterfaces* unityInterfaces);
    void Destroy();
    virtual UnityGfxRenderer GetDeviceType() = 0;
    virtual void* GetGraphicsInterfaces() = 0;
    // resource is a native texture or buffer, or a Unity render buffer (RenderBuffer.GetNativeRenderBufferPtr) when
    // isRenderBuffer is set, which is looked up here, on the render thread.
    virtual void* GetNativeResource(void* resource, void* desc = nullptr, NativeResourceState state = {}, bool isBuffer = false, bool isRenderBuffer = false) = 0;
    virtual void* GetNativeResourceByID(UnityTextureID textureID, void* desc = nullptr, NativeResourceState state = {}) = 0;
    virtual void* GetNativeDevice() = 0;
    virtual void* GetNativeCommandList() = 0;
    virtual uint64_t ExecuteCommandList(void* commandList) { return 0; }
    // Forgets the resources asked for since the last ExecuteCommandList, when a dispatch is given up.
    virtual void DiscardResources() {}
    virtual void Wait() {}
    virtual void Wait(uint64_t fenceValue) {}

private:
    virtual bool InternalInit() = 0;
    virtual void InternalDestroy() = 0;

protected:
    bool m_Initialized = false;
    IUnityInterfaces* m_pUnityInterfaces = nullptr;
};