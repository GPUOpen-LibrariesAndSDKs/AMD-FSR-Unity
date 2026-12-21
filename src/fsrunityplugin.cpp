#include "fsrunityplugin.h"

#include <memory>

#include "IUnityRenderingExtensions.h"
#include "device.h"

#if defined(FSR_2)
#include "fsr2.h"
#define FSR_VERSION FSR2
#elif defined(FSR_3)
#include "fsr3.h"
#define FSR_VERSION FSR3
#elif defined(FSR_API)
#include "fsrapi.h"
#define FSR_VERSION FSRAPI
#else
#error unknown FSR version
#endif


IUnityInterfaces* FSRUnityPlugin::UnityInterfaces = nullptr;
IUnityGraphics* FSRUnityPlugin::UnityGraphics = nullptr;
IUnityLog* FSRUnityPlugin::UnityLog = nullptr;

void UNITY_INTERFACE_API OnGraphicsDeviceEvent(UnityGfxDeviceEventType eventType)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX11) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D11:
        break;
#endif
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        break;
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
        break;
#endif
    default:
        return;
    }

    switch (eventType) {
    case kUnityGfxDeviceEventInitialize:
        Device::GetInstance(renderer).Init(FSRUnityPlugin::UnityInterfaces);
        break;
    case kUnityGfxDeviceEventShutdown:
        Device::GetInstance().Destroy();
        break;
    }
}

#ifdef __cplusplus
extern "C" {
#endif

    UNITY_INTERFACE_EXPORT void UNITY_INTERFACE_API UnityPluginLoad(IUnityInterfaces* unityInterfaces)
    {
        FSRUnityPlugin::UnityInterfaces = unityInterfaces;
        FSRUnityPlugin::UnityLog = unityInterfaces->Get<IUnityLog>();
        FSRUnityPlugin::UnityGraphics = unityInterfaces->Get<IUnityGraphics>();
        FSRUnityPlugin::UnityGraphics->RegisterDeviceEventCallback(&OnGraphicsDeviceEvent);
        OnGraphicsDeviceEvent(kUnityGfxDeviceEventInitialize);
    }

    UNITY_INTERFACE_EXPORT void UNITY_INTERFACE_API UnityPluginUnload()
    {
        FSRUnityPlugin::UnityGraphics->UnregisterDeviceEventCallback(&OnGraphicsDeviceEvent);
    }

    UNITY_INTERFACE_EXPORT bool UNITY_INTERFACE_API FSRQuery(uint32_t fsrVersion)
    {
        return FSR_VERSION::Query(fsrVersion) != 0;
    }

    UNITY_INTERFACE_EXPORT uint32_t UNITY_INTERFACE_API FSRInit(uint32_t instanceID, const InitParam* initParam, uint32_t fsrVersion = 0)
    {
#if defined(FSR_API)
        return static_cast<uint32_t>(FSR_VERSION::GetInstance(instanceID).Init(*initParam, fsrVersion));
#else
        return static_cast<uint32_t>(FSR_VERSION::GetInstance(instanceID).Init(*initParam));
#endif
    }

    UNITY_INTERFACE_EXPORT void UNITY_INTERFACE_API FSRGetProjectionMatrixJitterOffset(int32_t index, int32_t renderWidth, int32_t displayWidth, float* outJitterOffset)
    {
        const auto& jitterOffset = FSR_VERSION::GetJitterOffset(index, renderWidth, displayWidth);
        if (outJitterOffset != nullptr) {
            outJitterOffset[0] = jitterOffset[0];
            outJitterOffset[1] = jitterOffset[1];
        }
    }

    UNITY_INTERFACE_EXPORT uint32_t UNITY_INTERFACE_API FSRGenerateReactiveMask(uint32_t instanceID, const GenReactiveParam* genReactiveParam)
    {
        return static_cast<uint32_t>(FSR_VERSION::GetInstance(instanceID).GenerateReactiveMask(*genReactiveParam));
    }

    UNITY_INTERFACE_EXPORT uint32_t UNITY_INTERFACE_API FSRDispatch(uint32_t instanceID, const DispatchParam* dispatchParam)
    {
        return static_cast<uint32_t>(FSR_VERSION::GetInstance(instanceID).Dispatch(*dispatchParam));
    }

    UNITY_INTERFACE_EXPORT void UNITY_INTERFACE_API FSRDestroy(uint32_t instanceID)
    {
        FSR_VERSION::GetInstance(instanceID).Destroy();
    }

    // Tells scripts that this plugin takes textures as Unity render buffers (see FSRUnityPlugin::RenderBufferFlags).
    UNITY_INTERFACE_EXPORT uint32_t UNITY_INTERFACE_API FSRTakesRenderBuffers()
    {
        return 1;
    }

    UNITY_INTERFACE_EXPORT void* UNITY_INTERFACE_API FSRCreateCallbackParam(int eventID)
    {
        switch (static_cast<FSRUnityPlugin::PassEvent>(eventID)) {
        case FSRUnityPlugin::PassEvent::INITIALIZE:
            return new InitParam;
        case FSRUnityPlugin::PassEvent::DISPATCH:
            return new DispatchParam;
        case FSRUnityPlugin::PassEvent::REACTIVEMASK:
            return new GenReactiveParam;
        case FSRUnityPlugin::PassEvent::DESTROY:
        default:
            return nullptr;
        }
    }

    UNITY_INTERFACE_EXPORT void UNITY_INTERFACE_API FSRCallback(int eventID, void* data)
    {
        uint32_t instanceID = static_cast<uint32_t>(eventID) >> 16;
        eventID &= 65535;
        if (data != nullptr || static_cast<FSRUnityPlugin::PassEvent>(eventID) == FSRUnityPlugin::PassEvent::DESTROY) {
            switch (static_cast<FSRUnityPlugin::PassEvent>(eventID)) {
            case FSRUnityPlugin::PassEvent::INITIALIZE: 
            {
                InitParam* param = static_cast<InitParam*>(data);
                FSRInit(instanceID, param);
                delete param;
                break;
            }
            case FSRUnityPlugin::PassEvent::DISPATCH: 
            {
                DispatchParam* param = static_cast<DispatchParam*>(data);
                FSRDispatch(instanceID, param);
                delete param;
                break;
            }
            case FSRUnityPlugin::PassEvent::REACTIVEMASK:
            {
                GenReactiveParam* param = static_cast<GenReactiveParam*>(data);
                FSRGenerateReactiveMask(instanceID, param);
                delete param;
                break;
            }
            case FSRUnityPlugin::PassEvent::DESTROY:
            {
                FSRDestroy(instanceID);
                break;
            }
            default:
                break;
            }
        } else
            FSR_ERROR("FSR Callback data is nullptr");
    }

    UNITY_INTERFACE_EXPORT UnityRenderingEventAndData UNITY_INTERFACE_API FSRGetCallback()
    {
        return FSRCallback;
    }

    UNITY_INTERFACE_EXPORT void UNITY_INTERFACE_API FSRTextureUpdateCallback(UnityRenderingExtEventType eventType, void* data)
    {
        if (eventType == kUnityRenderingExtEventUpdateTextureBeginV2) {
            const UnityRenderingExtTextureUpdateParamsV2* params = reinterpret_cast<UnityRenderingExtTextureUpdateParamsV2*>(data);
            uint32_t userData = params->userData;
            uint32_t instanceID = userData >> 16;
            userData &= 65535;
            FSR_VERSION::GetInstance(instanceID).SetTextureID(static_cast<TextureName>(userData), static_cast<uint32_t>(params->textureID));
        }
    }

    typedef void (UNITY_INTERFACE_API* UnityTextureUpdateCallback)(UnityRenderingExtEventType, void*);

    UNITY_INTERFACE_EXPORT UnityTextureUpdateCallback UNITY_INTERFACE_API FSRGetTextureUpdateCallback()
    {
        return FSRTextureUpdateCallback;
    }

#ifdef __cplusplus
}
#endif