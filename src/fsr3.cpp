#include "fsr3.h"

#include <memory>
#include <unordered_map>

#include "fsrunityplugin.h"
#include "device.h"

#if defined(FSR_BACKEND_ALL)
#include "dllloader.h"
#endif

#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
#include "FidelityFX/host/backends/dx12/ffx_dx12.h"
#endif


static size_t GetScratchMemorySize(size_t maxContexts);
static FfxErrorCode GetInterface(void* device, void* scratchBuffer, size_t scratchBufferSize, FfxInterface* ffxInterface, uint32_t maxContexts);
static FfxResource GetResource(void* resource, const wchar_t* name = nullptr, FfxResourceStates state = FFX_RESOURCE_STATE_COMPUTE_READ, uint32_t additionalUsages = 0, bool isBuffer = false, bool isRenderBuffer = false);
static FfxResource GetResourceByID(UnityTextureID textureID, const wchar_t* name = nullptr, FfxResourceStates state = FFX_RESOURCE_STATE_COMPUTE_READ, uint32_t additionalUsages = 0);

FSR3& FSR3::GetInstance(uint32_t id)
{
    static std::unordered_map<uint32_t, std::unique_ptr<FSR3>> instancesMap;
    auto it = instancesMap.find(id);
    if (it == instancesMap.end()) {
        instancesMap[id] = std::make_unique<FSR3>();
    }
    return *instancesMap[id];
}

uint64_t FSR3::Query(uint32_t fsrVersion)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer)
    {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        return fsrVersion == 3 ? 3 : 0;
#endif
    default:
        return 0;
    }
}

FfxErrorCode FSR3::Init(const InitParam& initParam)
{
    Destroy();
    FfxFsr3ContextDescription contextDesc{};
    contextDesc.flags = initParam.flags;
    contextDesc.flags |= FFX_FSR3_ENABLE_UPSCALING_ONLY;
    contextDesc.maxRenderSize.width = initParam.displaySizeWidth;
    contextDesc.maxRenderSize.height = initParam.displaySizeHeight;
    contextDesc.upscaleOutputSize.width = initParam.displaySizeWidth;
    contextDesc.upscaleOutputSize.height = initParam.displaySizeHeight;
    contextDesc.displaySize.width = initParam.displaySizeWidth;
    contextDesc.displaySize.height = initParam.displaySizeHeight;
    m_ScratchBuffer.resize(GetScratchMemorySize(FFX_FSR3_CONTEXT_COUNT));
    GetInterface(Device::GetInstance().GetNativeDevice(), m_ScratchBuffer.data(), m_ScratchBuffer.size(), &(contextDesc.backendInterfaceUpscaling), FFX_FSR3_CONTEXT_COUNT);

    const auto errorCode = ffxFsr3ContextCreate(&m_Context, &contextDesc);
    if (errorCode == FFX_OK) {
        m_ContextCreated = true;
    } else {
        FSR_ERROR("FFXFSR3 Init failed");
    }
    return errorCode;
}

void FSR3::Destroy()
{
    if (m_ContextCreated) {
        Device::GetInstance().Wait(m_FenceValue);
        ffxFsr3ContextDestroy(&m_Context);
        m_ContextCreated = false;
    }
}

std::array<float, 2> FSR3::GetJitterOffset(int32_t index, int32_t renderWidth, int32_t displayWidth)
{
    std::array<float, 2> jitterOffset{};
    ffxFsr3GetJitterOffset(&(jitterOffset[0]), &(jitterOffset[1]), index, ffxFsr3GetJitterPhaseCount(renderWidth, displayWidth));
    return jitterOffset;
}

FfxErrorCode FSR3::GenerateReactiveMask(const GenReactiveParam& genReactiveParam)
{
    if (m_ContextCreated) {
        // The textures are looked up before the command list is (see DeviceDX12::RequestState).
        const uint32_t flags = genReactiveParam.flags;
        FfxFsr3GenerateReactiveDescription genReactiveDesc{};
        genReactiveDesc.colorOpaqueOnly = GetResource(genReactiveParam.colorOpaqueOnly, nullptr, FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR_OPAQUE_ONLY) != 0);
        //genReactiveDesc.colorOpaqueOnly = GetResourceByID(m_TextureIDs[TextureName::COLOR_OPAQUE_ONLY]);
        genReactiveDesc.colorPreUpscale = GetResource(genReactiveParam.colorPreUpscale, nullptr, FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR_PRE_UPSCALE) != 0);
        //genReactiveDesc.colorPreUpscale = GetResourceByID(m_TextureIDs[TextureName::COLOR_PRE_UPSCALE]);
        genReactiveDesc.outReactive = GetResource(genReactiveParam.outReactive, L"FSR3_InputReactiveMap", FFX_RESOURCE_STATE_UNORDERED_ACCESS, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_OUT_REACTIVE) != 0);
        //genReactiveDesc.outReactive = GetResourceByID(m_TextureIDs[TextureName::REACTIVE], L"FSR3_InputReactiveMap", FFX_RESOURCE_STATE_UNORDERED_ACCESS);
        std::string missing;
        FSRUnityPlugin::CheckTexture(missing, "colorOpaqueOnly", genReactiveParam.colorOpaqueOnly, genReactiveDesc.colorOpaqueOnly.resource);
        FSRUnityPlugin::CheckTexture(missing, "colorPreUpscale", genReactiveParam.colorPreUpscale, genReactiveDesc.colorPreUpscale.resource);
        FSRUnityPlugin::CheckTexture(missing, "outReactive", genReactiveParam.outReactive, genReactiveDesc.outReactive.resource);
        if (!missing.empty()) {
            Device::GetInstance().DiscardResources();
            FSR_ERROR(("AMD FSR: Skipped generating the reactive mask. Missing: " + missing).c_str());
            return FFX_ERROR_INVALID_POINTER;
        }
        FfxCommandList commandList = Device::GetInstance().GetNativeCommandList();
        genReactiveDesc.commandList = commandList;
        genReactiveDesc.renderSize.width = genReactiveParam.renderSizeWidth;
        genReactiveDesc.renderSize.height = genReactiveParam.renderSizeHeight;
        genReactiveDesc.scale = genReactiveParam.scale;
        genReactiveDesc.cutoffThreshold = genReactiveParam.cutoffThreshold;
        genReactiveDesc.binaryValue = genReactiveParam.binaryValue;
        genReactiveDesc.flags = flags & ~FSRUnityPlugin::RENDER_BUFFER_ALL;
        const auto errorCode = ffxFsr3ContextGenerateReactiveMask(&m_Context, &genReactiveDesc);
        if (errorCode != FFX_OK) {
            FSR_ERROR("FFXFSR3 GenerateReactiveMask failed");
        }
        m_FenceValue = Device::GetInstance().ExecuteCommandList(commandList);
        return errorCode;
    } else
        return !FFX_OK;
}

FfxErrorCode FSR3::Dispatch(const DispatchParam& dispatchParam)
{
    if (m_ContextCreated) {
        // The textures are looked up before the command list is (see DeviceDX12::RequestState).
        const uint32_t flags = dispatchParam.flags;
        FfxFsr3DispatchUpscaleDescription dispatchDesc{};
        dispatchDesc.color = GetResource(dispatchParam.color, L"FSR3_InputColor", FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR) != 0);
        //dispatchDesc.color = GetResourceByID(m_TextureIDs[TextureName::COLOR], L"FSR3_InputColor");
        dispatchDesc.depth = GetResource(dispatchParam.depth, L"FSR3_InputDepth", FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_DEPTH) != 0);
        //dispatchDesc.depth = GetResourceByID(m_TextureIDs[TextureName::DEPTH], L"FSR3_InputDepth");
        dispatchDesc.motionVectors = GetResource(dispatchParam.motionVectors, L"FSR3_InputMotionVectors", FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_MOTION_VECTORS) != 0);
        //dispatchDesc.motionVectors = GetResourceByID(m_TextureIDs[TextureName::MOTION_VECTORS], L"FSR3_InputMotionVectors");
        dispatchDesc.exposure = GetResource(dispatchParam.exposure, L"FSR3_InputExposure", FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_EXPOSURE) != 0);
        //dispatchDesc.exposure = GetResourceByID(m_TextureIDs[TextureName::EXPOSURE], L"FSR3_InputExposure");
        dispatchDesc.reactive = GetResource(dispatchParam.reactive, L"FSR3_InputReactiveMap", FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_REACTIVE) != 0);
        //dispatchDesc.reactive = GetResourceByID(m_TextureIDs[TextureName::REACTIVE], L"FSR3_InputReactiveMap");
        dispatchDesc.transparencyAndComposition = GetResource(dispatchParam.transparencyAndComposition, L"FSR3_TransparencyAndCompositionMap", FFX_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_TRANSPARENCY_AND_COMPOSITION) != 0);
        //dispatchDesc.transparencyAndComposition = GetResourceByID(m_TextureIDs[TextureName::TRANSPARENT_AND_COMPOSITION], L"FSR3_TransparencyAndCompositionMap");
        dispatchDesc.upscaleOutput = GetResource(dispatchParam.output, L"FSR3_OutputUpscaledColor", FFX_RESOURCE_STATE_UNORDERED_ACCESS, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_OUTPUT) != 0);
        //dispatchDesc.upscaleOutput = GetResourceByID(m_TextureIDs[TextureName::OUTPUT], L"FSR3_OutputUpscaledColor", FFX_RESOURCE_STATE_UNORDERED_ACCESS);
        std::string missing;
        FSRUnityPlugin::CheckTexture(missing, "color", dispatchParam.color, dispatchDesc.color.resource);
        FSRUnityPlugin::CheckTexture(missing, "depth", dispatchParam.depth, dispatchDesc.depth.resource);
        FSRUnityPlugin::CheckTexture(missing, "motionVectors", dispatchParam.motionVectors, dispatchDesc.motionVectors.resource);
        FSRUnityPlugin::CheckTexture(missing, "output", dispatchParam.output, dispatchDesc.upscaleOutput.resource);
        if (!missing.empty()) {
            Device::GetInstance().DiscardResources();
            FSR_ERROR(("AMD FSR: Skipped upscaling a frame. Missing: " + missing).c_str());
            return FFX_ERROR_INVALID_POINTER;
        }
        FfxCommandList commandList = Device::GetInstance().GetNativeCommandList();
        dispatchDesc.commandList = commandList;
        dispatchDesc.jitterOffset.x = dispatchParam.jitterOffsetX;
        dispatchDesc.jitterOffset.y = dispatchParam.jitterOffsetY;
        dispatchDesc.motionVectorScale.x = dispatchParam.motionVectorScaleX;
        dispatchDesc.motionVectorScale.y = dispatchParam.motionVectorScaleY;
        dispatchDesc.renderSize.width = dispatchParam.renderSizeWidth;
        dispatchDesc.renderSize.height = dispatchParam.renderSizeHeight;
        dispatchDesc.enableSharpening = dispatchParam.enableSharpening;
        dispatchDesc.sharpness = dispatchParam.sharpness;
        dispatchDesc.frameTimeDelta = dispatchParam.frameTimeDelta;
        dispatchDesc.preExposure = dispatchParam.preExposure;
        dispatchDesc.reset = dispatchParam.reset;
        dispatchDesc.cameraNear = dispatchParam.cameraNear;
        dispatchDesc.cameraFar = dispatchParam.cameraFar;
        dispatchDesc.cameraFovAngleVertical = dispatchParam.cameraFovAngleVertical;

        const auto errorCode = ffxFsr3ContextDispatchUpscale(&m_Context, &dispatchDesc);
        if (errorCode != FFX_OK) {
            FSR_ERROR("FFXFSR3 Dispatch failed");
        }
        m_FenceValue = Device::GetInstance().ExecuteCommandList(commandList);
        return errorCode;
    } else
        return !FFX_OK;
}

void FSR3::SetTextureID(TextureName textureName, UnityTextureID textureID)
{
    if (textureName > TextureName::INVALID && textureName < TextureName::MAX) {
        m_TextureIDs[textureName] = textureID;
    }
}

static size_t GetScratchMemorySize(size_t maxContexts)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        return ffxGetScratchMemorySizeDX12(maxContexts);
#endif
    default:
        FSR_ERROR("Unsupported fsr3 backend");
        return 0;
    }
}

static FfxErrorCode GetInterface(void* device, void* scratchBuffer, size_t scratchBufferSize, FfxInterface* ffxInterface, uint32_t maxContexts)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        return ffxGetInterfaceDX12(ffxInterface, static_cast<ID3D12Device*>(device), scratchBuffer, scratchBufferSize, maxContexts);
#endif
    default:
        FSR_ERROR("Unsupported fsr3 backend");
        return FFX_ERROR_NULL_DEVICE;
    }
}

static FfxResource GetResource(void* resource, const wchar_t* name, FfxResourceStates state, uint32_t additionalUsages, bool isBuffer, bool isRenderBuffer)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_RESOURCE_STATE_UNORDERED_ACCESS:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                break;
            case FFX_RESOURCE_STATE_COMPUTE_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            case FFX_RESOURCE_STATE_COPY_SRC:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            case FFX_RESOURCE_STATE_COPY_DEST:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_DEST);
                break;
            case FFX_RESOURCE_STATE_GENERIC_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            default:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            }
            return result;
        };
        void* nativeResource = Device::GetInstance().GetNativeResource(resource, nullptr, getResourceState(state), false, isRenderBuffer);
        FfxResource res = ffxGetResourceDX12(static_cast<ID3D12Resource*>(nativeResource), GetFfxResourceDescriptionDX12(static_cast<ID3D12Resource*>(nativeResource)), const_cast<wchar_t*>(name), state);
        res.description.usage = (FfxResourceUsage)(res.description.usage | additionalUsages);
        return res;
    }
#endif
    default:
        FSR_ERROR("Unsupported fsr3 backend");
        return FfxResource{};
    }
}

static FfxResource GetResourceByID(UnityTextureID textureID, const wchar_t* name, FfxResourceStates state, uint32_t additionalUsages)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_RESOURCE_STATE_UNORDERED_ACCESS:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                break;
            case FFX_RESOURCE_STATE_COMPUTE_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            case FFX_RESOURCE_STATE_COPY_SRC:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            case FFX_RESOURCE_STATE_COPY_DEST:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_DEST);
                break;
            case FFX_RESOURCE_STATE_GENERIC_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            default:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            }
            return result;
        };
        void* nativeResource = Device::GetInstance().GetNativeResourceByID(textureID, nullptr, getResourceState(state));
        FfxResource res =  ffxGetResourceDX12(static_cast<ID3D12Resource*>(nativeResource), GetFfxResourceDescriptionDX12(static_cast<ID3D12Resource*>(nativeResource)), const_cast<wchar_t*>(name), state);
        res.description.usage = (FfxResourceUsage)(res.description.usage | additionalUsages);
        return res;
    }
#endif
    default:
        FSR_ERROR("Unsupported fsr3 backend");
        return FfxResource{};
    }
}

#if defined(FSR_BACKEND_ALL)
static std::wstring GetDllName()
{
#if defined(_DEBUG)
    return L"ffx_fsr3_x64d.dll";
#else
    return L"ffx_fsr3_x64.dll";
#endif
}

static std::wstring GetBackendDllName()
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
    case kUnityGfxRendererD3D12:
#if defined(_DEBUG)
        return L"ffx_backend_dx12_x64d.dll";
#else
        return L"ffx_backend_dx12_x64.dll";
#endif
    default:
        FSR_ERROR("Unsupported fsr3 backend");
        return L"";
    }
}

typedef size_t(*PfnFfxGetScratchMemorySizeDX12)(size_t maxContexts);
size_t ffxGetScratchMemorySizeDX12(size_t maxContexts)
{
    static PfnFfxGetScratchMemorySizeDX12 getScratchMemorySizeDX12 = reinterpret_cast<PfnFfxGetScratchMemorySizeDX12>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxGetScratchMemorySizeDX12"));
    return getScratchMemorySizeDX12 ? getScratchMemorySizeDX12(maxContexts) : 0;
}

typedef FfxErrorCode(*PfnFfxGetInterfaceDX12)(FfxInterface* backendInterface, FfxDevice device, void* scratchBuffer, size_t scratchBufferSize, uint32_t maxContexts);
FfxErrorCode ffxGetInterfaceDX12(FfxInterface* backendInterface, FfxDevice device, void* scratchBuffer, size_t scratchBufferSize, uint32_t maxContexts)
{
    static PfnFfxGetInterfaceDX12 getInterfaceDX12 = reinterpret_cast<PfnFfxGetInterfaceDX12>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxGetInterfaceDX12"));
    return getInterfaceDX12 ? getInterfaceDX12(backendInterface, device, scratchBuffer, scratchBufferSize, maxContexts) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxResource(*PfnFfxGetResourceDX12)(const ID3D12Resource* dx12Resource, FfxResourceDescription ffxResDescription, wchar_t* ffxResName, FfxResourceStates state);
FfxResource ffxGetResourceDX12(const ID3D12Resource* dx12Resource, FfxResourceDescription ffxResDescription, wchar_t* ffxResName, FfxResourceStates state)
{
    static PfnFfxGetResourceDX12 getResourceDX12 = reinterpret_cast<PfnFfxGetResourceDX12>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxGetResourceDX12"));
    return getResourceDX12 ? getResourceDX12(dx12Resource, ffxResDescription, ffxResName, state) : FfxResource{};
}

typedef FfxResourceDescription(*PfnGetFfxResourceDescriptionDX12)(ID3D12Resource* pResource);
FfxResourceDescription GetFfxResourceDescriptionDX12(ID3D12Resource* pResource)
{
    static PfnGetFfxResourceDescriptionDX12 getFfxResourceDescriptionDX12 = reinterpret_cast<PfnGetFfxResourceDescriptionDX12>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("GetFfxResourceDescriptionDX12"));
    return getFfxResourceDescriptionDX12 ? getFfxResourceDescriptionDX12(pResource) : FfxResourceDescription{};
}

typedef FfxErrorCode(*PfnFfxFsr3ContextCreate)(FfxFsr3Context* context, FfxFsr3ContextDescription* contextDescription);
FfxErrorCode ffxFsr3ContextCreate(FfxFsr3Context* context, FfxFsr3ContextDescription* contextDescription)
{
    static PfnFfxFsr3ContextCreate fsr3ContextCreate = reinterpret_cast<PfnFfxFsr3ContextCreate>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr3ContextCreate"));
    return fsr3ContextCreate ? fsr3ContextCreate(context, contextDescription) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr3ContextDestroy)(FfxFsr3Context* context);
FfxErrorCode ffxFsr3ContextDestroy(FfxFsr3Context* context)
{
    static PfnFfxFsr3ContextDestroy fsr3ContextDestroy = reinterpret_cast<PfnFfxFsr3ContextDestroy>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr3ContextDestroy"));
    return fsr3ContextDestroy ? fsr3ContextDestroy(context) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr3GetJitterOffset)(float* outX, float* outY, int32_t index, int32_t phaseCount);
FfxErrorCode ffxFsr3GetJitterOffset(float* outX, float* outY, int32_t index, int32_t phaseCount)
{
    static PfnFfxFsr3GetJitterOffset fsr3GetJitterOffset = reinterpret_cast<PfnFfxFsr3GetJitterOffset>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr3GetJitterOffset"));
    return fsr3GetJitterOffset ? fsr3GetJitterOffset(outX, outY, index, phaseCount) : FFX_ERROR_INVALID_POINTER;
}

typedef int32_t(*PfnFfxFsr3GetJitterPhaseCount)(int32_t renderWidth, int32_t displayWidth);
int32_t ffxFsr3GetJitterPhaseCount(int32_t renderWidth, int32_t displayWidth)
{
    static PfnFfxFsr3GetJitterPhaseCount fsr3GetJitterPhaseCount = reinterpret_cast<PfnFfxFsr3GetJitterPhaseCount>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr3GetJitterPhaseCount"));
    return fsr3GetJitterPhaseCount ? fsr3GetJitterPhaseCount(renderWidth, displayWidth) : 0;
}

typedef FfxErrorCode(*PfnFfxFsr3ContextGenerateReactiveMask)(FfxFsr3Context* context, const FfxFsr3GenerateReactiveDescription* params);
FfxErrorCode ffxFsr3ContextGenerateReactiveMask(FfxFsr3Context* context, const FfxFsr3GenerateReactiveDescription* params)
{
    static PfnFfxFsr3ContextGenerateReactiveMask fsr3ContextGenerateReactiveMask = reinterpret_cast<PfnFfxFsr3ContextGenerateReactiveMask>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr3ContextGenerateReactiveMask"));
    return fsr3ContextGenerateReactiveMask ? fsr3ContextGenerateReactiveMask(context, params) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr3ContextDispatchUpscale)(FfxFsr3Context* context, const FfxFsr3DispatchUpscaleDescription* dispatchParams);
FfxErrorCode ffxFsr3ContextDispatchUpscale(FfxFsr3Context* context, const FfxFsr3DispatchUpscaleDescription* dispatchParams)
{
    static PfnFfxFsr3ContextDispatchUpscale fsr3ContextDispatchUpscale = reinterpret_cast<PfnFfxFsr3ContextDispatchUpscale>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr3ContextDispatchUpscale"));
    return fsr3ContextDispatchUpscale ? fsr3ContextDispatchUpscale(context, dispatchParams) : FFX_ERROR_INVALID_POINTER;
}
#endif