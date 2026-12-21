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
int FSRUnityPlugin::EventBase = -1;
std::atomic<bool> FSRUnityPlugin::EventIDsInUse{false};

// The data of an event issued with an event ID Unity reserved (FSRGetEventID), made by FSRCreateEventData: the pass's
// parameters first, which scripts write as before, then the instance they're for, which such an event ID doesn't carry.
template <typename Param>
struct EventData
{
    Param param;
    uint32_t instanceID;
};

// The parameters of DESTROY, which takes none.
struct NoParam
{
};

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
        // Event IDs of this plugin's own, which no other plugin issues or configures (see FSRGetEventID), reserved before
        // the device is set up, which configures them.
        FSRUnityPlugin::EventBase = FSRUnityPlugin::UnityGraphics->ReserveEventIDRange(FSRUnityPlugin::PassEvent::MAX);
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

    // The event ID to issue a pass event with in place of (instance << 16) + pass event: one Unity reserved for this
    // plugin, which the plugin configures as the pass needs (on DirectX 12, recorded in the command list Unity is
    // recording, with no wait for Unity's worker threads). The event's data, from FSRCreateEventData, carries the
    // instance. -1 when Unity reserved none.
    UNITY_INTERFACE_EXPORT int UNITY_INTERFACE_API FSRGetEventID(int passEvent)
    {
        int eventID = FSRUnityPlugin::EventID(static_cast<FSRUnityPlugin::PassEvent>(passEvent));
        if (eventID >= 0) {
            FSRUnityPlugin::EventIDsInUse = true;
        }
        return eventID;
    }

    // The data to issue an event from FSRGetEventID with: room for the pass's parameters at its start, which scripts
    // write as they write the ones from FSRCreateCallbackParam, and the instance after them.
    UNITY_INTERFACE_EXPORT void* UNITY_INTERFACE_API FSRCreateEventData(int eventID, uint32_t instanceID)
    {
        switch (FSRUnityPlugin::ReservedPassEvent(eventID)) {
        case FSRUnityPlugin::PassEvent::INITIALIZE:
            return new EventData<InitParam>{{}, instanceID};
        case FSRUnityPlugin::PassEvent::DISPATCH:
            return new EventData<DispatchParam>{{}, instanceID};
        case FSRUnityPlugin::PassEvent::REACTIVEMASK:
            return new EventData<GenReactiveParam>{{}, instanceID};
        case FSRUnityPlugin::PassEvent::DESTROY:
            return new EventData<NoParam>{{}, instanceID};
        default:
            return nullptr;
        }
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
        // An event ID from FSRGetEventID stands for the pass event alone: the instance comes with the data.
        FSRUnityPlugin::PassEvent reservedEvent = FSRUnityPlugin::ReservedPassEvent(eventID);
        if (reservedEvent != FSRUnityPlugin::PassEvent::INVALID) {
            if (data == nullptr) {
                FSR_ERROR("FSR Callback data is nullptr");
                return;
            }
            switch (reservedEvent) {
            case FSRUnityPlugin::PassEvent::INITIALIZE:
            {
                auto* eventData = static_cast<EventData<InitParam>*>(data);
                FSRInit(eventData->instanceID, &eventData->param);
                delete eventData;
                break;
            }
            case FSRUnityPlugin::PassEvent::DISPATCH:
            {
                auto* eventData = static_cast<EventData<DispatchParam>*>(data);
                FSRDispatch(eventData->instanceID, &eventData->param);
                delete eventData;
                break;
            }
            case FSRUnityPlugin::PassEvent::REACTIVEMASK:
            {
                auto* eventData = static_cast<EventData<GenReactiveParam>*>(data);
                FSRGenerateReactiveMask(eventData->instanceID, &eventData->param);
                delete eventData;
                break;
            }
            case FSRUnityPlugin::PassEvent::DESTROY:
            {
                auto* eventData = static_cast<EventData<NoParam>*>(data);
                FSRDestroy(eventData->instanceID);
                delete eventData;
                break;
            }
            default:
                break;
            }
            return;
        }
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