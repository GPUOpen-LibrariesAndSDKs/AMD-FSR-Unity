#include "fsr2.h"

#include <memory>
#include <unordered_map>

#include "fsrunityplugin.h"
#include "device.h"

#if defined(FSR_BACKEND_ALL)
#include "dllloader.h"
#endif

#if defined(FSR_BACKEND_DX11) || defined(FSR_BACKEND_ALL)
#include "dx11/ffx_fsr2_dx11.h"
#endif
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
#include "dx12/ffx_fsr2_dx12.h"
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
#include "vk/ffx_fsr2_vk.h"
#include "IUnityGraphicsVulkan.h"
#endif


static size_t GetScratchMemorySize();
static FfxErrorCode GetInterface(void* device, void* scratchBuffer, size_t scratchBufferSize, FfxFsr2Interface* fsr2Interface);
static FfxResource GetResource(FfxFsr2Context* context, void* resource, const wchar_t* name = nullptr, FfxResourceStates state = FFX_RESOURCE_STATE_COMPUTE_READ, bool isBuffer = false, bool isRenderBuffer = false);
static FfxResource GetResourceByID(FfxFsr2Context* context, UnityTextureID textureID, const wchar_t* name = nullptr, FfxResourceStates state = FFX_RESOURCE_STATE_COMPUTE_READ);

FSR2& FSR2::GetInstance(uint32_t id)
{
    static std::unordered_map<uint32_t, std::unique_ptr<FSR2>> instancesMap;
    auto it = instancesMap.find(id);
    if (it == instancesMap.end()) {
        instancesMap[id] = std::make_unique<FSR2>();
    }
    return *instancesMap[id];
}

uint64_t FSR2::Query(uint32_t fsrVersion)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer)
    {
#if defined(FSR_BACKEND_DX11) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D11:
        return fsrVersion == 2 ? 2 : 0;
#endif
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        return fsrVersion == 2 ? 2 : 0;
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
        return fsrVersion == 2 ? 2 : 0;
#endif
    default:
        return 0;
    }
}

FfxErrorCode FSR2::Init(const InitParam& initParam)
{
    Destroy();
    FfxFsr2ContextDescription contextDesc{};
    contextDesc.flags = initParam.flags;
    contextDesc.maxRenderSize.width = initParam.displaySizeWidth;
    contextDesc.maxRenderSize.height = initParam.displaySizeHeight;
    contextDesc.displaySize.width = initParam.displaySizeWidth;
    contextDesc.displaySize.height = initParam.displaySizeHeight;
    contextDesc.device = Device::GetInstance().GetNativeDevice();
    m_ScratchBuffer.resize(GetScratchMemorySize());
    GetInterface(Device::GetInstance().GetNativeDevice(), m_ScratchBuffer.data(), m_ScratchBuffer.size(), &(contextDesc.callbacks));

    const auto errorCode = ffxFsr2ContextCreate(&m_Context, &contextDesc);
    if (errorCode == FFX_OK) {
        m_ContextCreated = true;
    } else {
        FSR_ERROR("FFXFSR2 Init failed");
    }
    return errorCode;
}

void FSR2::Destroy()
{
    if (m_ContextCreated) {
        Device::GetInstance().Wait(m_FenceValue);
        ffxFsr2ContextDestroy(&m_Context);
        m_ContextCreated = false;
    }
}

std::array<float, 2> FSR2::GetJitterOffset(int32_t index, int32_t renderWidth, int32_t displayWidth)
{
    std::array<float, 2> jitterOffset{};
    ffxFsr2GetJitterOffset(&(jitterOffset[0]), &(jitterOffset[1]), index, ffxFsr2GetJitterPhaseCount(renderWidth, displayWidth));
    return jitterOffset;
}

FfxErrorCode FSR2::GenerateReactiveMask(const GenReactiveParam& genReactiveParam)
{
    if (m_ContextCreated) {
        // The textures are looked up before the command list is (see DeviceDX12::RequestState).
        const uint32_t flags = genReactiveParam.flags;
        FfxFsr2GenerateReactiveDescription genReactiveDesc{};
        genReactiveDesc.colorOpaqueOnly = GetResource(&m_Context, genReactiveParam.colorOpaqueOnly, nullptr, FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR_OPAQUE_ONLY) != 0);
        //genReactiveDesc.colorOpaqueOnly = GetResourceByID(&m_Context, m_TextureIDs[TextureName::COLOR_OPAQUE_ONLY]);
        genReactiveDesc.colorPreUpscale = GetResource(&m_Context, genReactiveParam.colorPreUpscale, nullptr, FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR_PRE_UPSCALE) != 0);
        //genReactiveDesc.colorPreUpscale = GetResourceByID(&m_Context, m_TextureIDs[TextureName::COLOR_PRE_UPSCALE]);
        genReactiveDesc.outReactive = GetResource(&m_Context, genReactiveParam.outReactive, L"FSR2_InputReactiveMap", FFX_RESOURCE_STATE_UNORDERED_ACCESS, false, (flags & FSRUnityPlugin::RENDER_BUFFER_OUT_REACTIVE) != 0);
        //genReactiveDesc.outReactive = GetResourceByID(&m_Context, m_TextureIDs[TextureName::REACTIVE], L"FSR2_InputReactiveMap", FFX_RESOURCE_STATE_UNORDERED_ACCESS);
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
        const auto errorCode = ffxFsr2ContextGenerateReactiveMask(&m_Context, &genReactiveDesc);
        if (errorCode != FFX_OK) {
            FSR_ERROR("FFXFSR2 GenerateReactiveMask failed");
        }
        m_FenceValue = Device::GetInstance().ExecuteCommandList(commandList);
        return errorCode;
    } else
        return !FFX_OK;
}

FfxErrorCode FSR2::Dispatch(const DispatchParam& dispatchParam)
{
    if (m_ContextCreated) {
        // The textures are looked up before the command list is (see DeviceDX12::RequestState).
        const uint32_t flags = dispatchParam.flags;
        FfxFsr2DispatchDescription dispatchDesc{};
        dispatchDesc.color = GetResource(&m_Context, dispatchParam.color, L"FSR2_InputColor", FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR) != 0);
        //dispatchDesc.color = GetResourceByID(&m_Context, m_TextureIDs[TextureName::COLOR], L"FSR2_InputColor");
        dispatchDesc.depth = GetResource(&m_Context, dispatchParam.depth, L"FSR2_InputDepth", FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_DEPTH) != 0);
        //dispatchDesc.depth = GetResourceByID(&m_Context, m_TextureIDs[TextureName::DEPTH], L"FSR2_InputDepth");
        dispatchDesc.motionVectors = GetResource(&m_Context, dispatchParam.motionVectors, L"FSR2_InputMotionVectors", FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_MOTION_VECTORS) != 0);
        //dispatchDesc.motionVectors = GetResourceByID(&m_Context, m_TextureIDs[TextureName::MOTION_VECTORS], L"FSR2_InputMotionVectors");
        dispatchDesc.exposure = GetResource(&m_Context, dispatchParam.exposure, L"FSR2_InputExposure", FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_EXPOSURE) != 0);
        //dispatchDesc.exposure = GetResourceByID(&m_Context, m_TextureIDs[TextureName::EXPOSURE], L"FSR2_InputExposure");
        dispatchDesc.reactive = GetResource(&m_Context, dispatchParam.reactive, L"FSR2_InputReactiveMap", FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_REACTIVE) != 0);
        //dispatchDesc.reactive = GetResourceByID(&m_Context, m_TextureIDs[TextureName::REACTIVE], L"FSR2_InputReactiveMap");
        dispatchDesc.transparencyAndComposition = GetResource(&m_Context, dispatchParam.transparencyAndComposition, L"FSR2_TransparencyAndCompositionMap", FFX_RESOURCE_STATE_COMPUTE_READ, false, (flags & FSRUnityPlugin::RENDER_BUFFER_TRANSPARENCY_AND_COMPOSITION) != 0);
        //dispatchDesc.transparencyAndComposition = GetResourceByID(&m_Context, m_TextureIDs[TextureName::TRANSPARENT_AND_COMPOSITION], L"FSR2_TransparencyAndCompositionMap");
        dispatchDesc.output = GetResource(&m_Context, dispatchParam.output, L"FSR2_OutputUpscaledColor", FFX_RESOURCE_STATE_UNORDERED_ACCESS, false, (flags & FSRUnityPlugin::RENDER_BUFFER_OUTPUT) != 0);
        //dispatchDesc.output = GetResourceByID(&m_Context, m_TextureIDs[TextureName::OUTPUT], L"FSR2_OutputUpscaledColor", FFX_RESOURCE_STATE_UNORDERED_ACCESS);
        std::string missing;
        FSRUnityPlugin::CheckTexture(missing, "color", dispatchParam.color, dispatchDesc.color.resource);
        FSRUnityPlugin::CheckTexture(missing, "depth", dispatchParam.depth, dispatchDesc.depth.resource);
        FSRUnityPlugin::CheckTexture(missing, "motionVectors", dispatchParam.motionVectors, dispatchDesc.motionVectors.resource);
        FSRUnityPlugin::CheckTexture(missing, "output", dispatchParam.output, dispatchDesc.output.resource);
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

        const auto errorCode = ffxFsr2ContextDispatch(&m_Context, &dispatchDesc);
        if (errorCode != FFX_OK) {
            FSR_ERROR("FFXFSR2 Dispatch failed");
        }
        m_FenceValue = Device::GetInstance().ExecuteCommandList(commandList);
        return errorCode;
    } else
        return !FFX_OK;
}

void FSR2::SetTextureID(TextureName textureName, UnityTextureID textureID)
{
    if (textureName > TextureName::INVALID && textureName < TextureName::MAX) {
        m_TextureIDs[textureName] = textureID;
    }
}

static size_t GetScratchMemorySize()
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX11) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D11:
        return ffxFsr2GetScratchMemorySizeDX11();
#endif
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        return ffxFsr2GetScratchMemorySizeDX12();
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
    {
        VkPhysicalDevice physicalDevice = static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().physicalDevice;
        return ffxFsr2GetScratchMemorySizeVK(physicalDevice);
    }
#endif
    default:
        FSR_ERROR("Unsupported fsr2 backend");
        return 0;
    }
}

static FfxErrorCode GetInterface(void* device, void* scratchBuffer, size_t scratchBufferSize, FfxFsr2Interface* fsr2Interface)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX11) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D11:
        return ffxFsr2GetInterfaceDX11(fsr2Interface, static_cast<ID3D11Device*>(device), scratchBuffer, scratchBufferSize);
#endif
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        return ffxFsr2GetInterfaceDX12(fsr2Interface, static_cast<ID3D12Device*>(device), scratchBuffer, scratchBufferSize);
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
    {
        VkPhysicalDevice physicalDevice = static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().physicalDevice;
        PFN_vkGetDeviceProcAddr getDeviceProcAddr = vkGetDeviceProcAddr;
        return ffxFsr2GetInterfaceVK(fsr2Interface, scratchBuffer, scratchBufferSize, physicalDevice, getDeviceProcAddr);
    }
#endif
    default:
        FSR_ERROR("Unsupported fsr2 backend");
        return FFX_ERROR_NULL_DEVICE;
    }
}

static FfxResource GetResource(FfxFsr2Context* context, void* resource, const wchar_t* name, FfxResourceStates state, bool isBuffer, bool isRenderBuffer)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX11) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D11:
    {
        void* nativeResource = Device::GetInstance().GetNativeResource(resource, nullptr, {}, false, isRenderBuffer);
        return ffxGetResourceDX11(context, static_cast<ID3D11Resource*>(nativeResource), name, state);
    }
#endif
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
        return ffxGetResourceDX12(context, static_cast<ID3D12Resource*>(nativeResource), name, state);
    }
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_RESOURCE_STATE_UNORDERED_ACCESS:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_GENERAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
                break;
            case FFX_RESOURCE_STATE_COMPUTE_READ:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT);
                break;
            case FFX_RESOURCE_STATE_COPY_SRC:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_READ_BIT);
                break;
            case FFX_RESOURCE_STATE_COPY_DEST:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_WRITE_BIT);
                break;
            case FFX_RESOURCE_STATE_GENERIC_READ:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_GENERAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
                break;
            default:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT);
                break;
            }
            return result;
        };
        if (isBuffer) {
            UnityVulkanBuffer vulkanBuffer = {};
            void* nativeResource = Device::GetInstance().GetNativeResource(resource, &vulkanBuffer, getResourceState(state), true);
            return ffxGetBufferResourceVK(context, vulkanBuffer.buffer, vulkanBuffer.sizeInBytes, name, state);
        } else {
            UnityVulkanImage vulkanImage = {};
            void* nativeResource = Device::GetInstance().GetNativeResource(resource, &vulkanImage, getResourceState(state), false, isRenderBuffer);
            return ffxGetTextureResourceVK(context, vulkanImage.image, static_cast<VkImageView>(vulkanImage.reserved[0]), vulkanImage.extent.width, vulkanImage.extent.height, vulkanImage.format, name, state);
        }
    }
#endif
    default:
        FSR_ERROR("Unsupported fsr2 backend");
        return FfxResource{};
    }
}

static FfxResource GetResourceByID(FfxFsr2Context* context, UnityTextureID textureID, const wchar_t* name, FfxResourceStates state)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX11) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D11:
    {
        void* nativeResource = Device::GetInstance().GetNativeResourceByID(textureID);
        return ffxGetResourceDX11(context, static_cast<ID3D11Resource*>(nativeResource), name, state);
    }
#endif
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
        return ffxGetResourceDX12(context, static_cast<ID3D12Resource*>(nativeResource), name, state);
    }
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_RESOURCE_STATE_UNORDERED_ACCESS:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_GENERAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
                break;
            case FFX_RESOURCE_STATE_COMPUTE_READ:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT);
                break;
            case FFX_RESOURCE_STATE_COPY_SRC:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_READ_BIT);
                break;
            case FFX_RESOURCE_STATE_COPY_DEST:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_WRITE_BIT);
                break;
            case FFX_RESOURCE_STATE_GENERIC_READ:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_GENERAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
                break;
            default:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT);
                break;
            }
            return result;
        };
        UnityVulkanImage vulkanImage = {};
        void* nativeResource = Device::GetInstance().GetNativeResourceByID(textureID, &vulkanImage, getResourceState(state));
        return ffxGetTextureResourceVK(context, vulkanImage.image, static_cast<VkImageView>(vulkanImage.reserved[0]), vulkanImage.extent.width, vulkanImage.extent.height, vulkanImage.format, name, state);
    }
#endif
    default:
        FSR_ERROR("Unsupported fsr2 backend");
        return FfxResource{};
    }
}

#if defined(FSR_BACKEND_ALL)
static std::wstring GetDllName()
{
#if defined(_DEBUG)
    return L"ffx_fsr2_api_x64d.dll";
#else
    return L"ffx_fsr2_api_x64.dll";
#endif
}

static std::wstring GetBackendDllName()
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
    case kUnityGfxRendererD3D11:
#if defined(_DEBUG)
        return L"ffx_fsr2_api_dx11_x64d.dll";
#else
        return L"ffx_fsr2_api_dx11_x64.dll";
#endif
    case kUnityGfxRendererD3D12:
#if defined(_DEBUG)
        return L"ffx_fsr2_api_dx12_x64d.dll";
#else
        return L"ffx_fsr2_api_dx12_x64.dll";
#endif
    case kUnityGfxRendererVulkan:
#if defined(_DEBUG)
        return L"ffx_fsr2_api_vk_x64d.dll";
#else
        return L"ffx_fsr2_api_vk_x64.dll";
#endif
    default:
        FSR_ERROR("Unsupported fsr2 backend");
        return L"";
    }
}

typedef size_t(*PfnFfxFsr2GetScratchMemorySizeDX11)();
size_t ffxFsr2GetScratchMemorySizeDX11()
{
    static PfnFfxFsr2GetScratchMemorySizeDX11 getScratchMemorySizeDX11 = reinterpret_cast<PfnFfxFsr2GetScratchMemorySizeDX11>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxFsr2GetScratchMemorySizeDX11"));
    return getScratchMemorySizeDX11 ? getScratchMemorySizeDX11() : 0;
}

typedef size_t(*PfnFfxFsr2GetScratchMemorySizeDX12)();
size_t ffxFsr2GetScratchMemorySizeDX12()
{
    static PfnFfxFsr2GetScratchMemorySizeDX12 getScratchMemorySizeDX12 = reinterpret_cast<PfnFfxFsr2GetScratchMemorySizeDX12>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxFsr2GetScratchMemorySizeDX12"));
    return getScratchMemorySizeDX12 ? getScratchMemorySizeDX12() : 0;
}

typedef size_t(*PfnFfxFsr2GetScratchMemorySizeVK)(VkPhysicalDevice physicalDevice);
size_t ffxFsr2GetScratchMemorySizeVK(VkPhysicalDevice physicalDevice)
{
    static PfnFfxFsr2GetScratchMemorySizeVK getScratchMemorySizeVK = reinterpret_cast<PfnFfxFsr2GetScratchMemorySizeVK>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxFsr2GetScratchMemorySizeVK"));
    return getScratchMemorySizeVK ? getScratchMemorySizeVK(physicalDevice) : 0;
}

typedef FfxErrorCode(*PfnFfxFsr2GetInterfaceDX11)(FfxFsr2Interface* fsr2Interface, ID3D11Device* device, void* scratchBuffer, size_t scratchBufferSize);
FfxErrorCode ffxFsr2GetInterfaceDX11(FfxFsr2Interface* fsr2Interface, ID3D11Device* device, void* scratchBuffer, size_t scratchBufferSize)
{
    static PfnFfxFsr2GetInterfaceDX11 getInterfaceDX11 = reinterpret_cast<PfnFfxFsr2GetInterfaceDX11>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxFsr2GetInterfaceDX11"));
    return getInterfaceDX11 ? getInterfaceDX11(fsr2Interface, device, scratchBuffer, scratchBufferSize) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr2GetInterfaceDX12)(FfxFsr2Interface* fsr2Interface, ID3D12Device* device, void* scratchBuffer, size_t scratchBufferSize);
FfxErrorCode ffxFsr2GetInterfaceDX12(FfxFsr2Interface* fsr2Interface, ID3D12Device* device, void* scratchBuffer, size_t scratchBufferSize)
{
    static PfnFfxFsr2GetInterfaceDX12 getInterfaceDX12 = reinterpret_cast<PfnFfxFsr2GetInterfaceDX12>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxFsr2GetInterfaceDX12"));
    return getInterfaceDX12 ? getInterfaceDX12(fsr2Interface, device, scratchBuffer, scratchBufferSize) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr2GetInterfaceVK)(FfxFsr2Interface* outInterface, void* scratchBuffer, size_t scratchBufferSize, VkPhysicalDevice physicalDevice, PFN_vkGetDeviceProcAddr getDeviceProcAddr);
FfxErrorCode ffxFsr2GetInterfaceVK(FfxFsr2Interface* outInterface, void* scratchBuffer, size_t scratchBufferSize, VkPhysicalDevice physicalDevice, PFN_vkGetDeviceProcAddr getDeviceProcAddr)
{
    static PfnFfxFsr2GetInterfaceVK getInterfaceVK = reinterpret_cast<PfnFfxFsr2GetInterfaceVK>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxFsr2GetInterfaceVK"));
    return getInterfaceVK ? getInterfaceVK(outInterface, scratchBuffer, scratchBufferSize, physicalDevice, getDeviceProcAddr) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxResource(*PfnFfxGetResourceDX11)(FfxFsr2Context* context, ID3D11Resource* resDx11, const wchar_t* name, FfxResourceStates state);
FfxResource ffxGetResourceDX11(FfxFsr2Context* context, ID3D11Resource* resDx11, const wchar_t* name, FfxResourceStates state)
{
    static PfnFfxGetResourceDX11 getResourceDX11 = reinterpret_cast<PfnFfxGetResourceDX11>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxGetResourceDX11"));
    return getResourceDX11 ? getResourceDX11(context, resDx11, name, state) : FfxResource{};
}

typedef FfxResource(*PfnFfxGetResourceDX12)(FfxFsr2Context* context, ID3D12Resource* resDx12, const wchar_t* name, FfxResourceStates state, UINT shaderComponentMapping);
FfxResource ffxGetResourceDX12(FfxFsr2Context* context, ID3D12Resource* resDx12, const wchar_t* name, FfxResourceStates state, UINT shaderComponentMapping)
{
    static PfnFfxGetResourceDX12 getResourceDX12 = reinterpret_cast<PfnFfxGetResourceDX12>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxGetResourceDX12"));
    return getResourceDX12 ? getResourceDX12(context, resDx12, name, state, shaderComponentMapping) : FfxResource{};
}

typedef FfxResource(*PfnFfxGetTextureResourceVK)(FfxFsr2Context* context, VkImage imgVk, VkImageView imageView, uint32_t width, uint32_t height, VkFormat imgFormat, const wchar_t* name, FfxResourceStates state);
FfxResource ffxGetTextureResourceVK(FfxFsr2Context* context, VkImage imgVk, VkImageView imageView, uint32_t width, uint32_t height, VkFormat imgFormat, const wchar_t* name, FfxResourceStates state)
{
    static PfnFfxGetTextureResourceVK getTextureResourceVK = reinterpret_cast<PfnFfxGetTextureResourceVK>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxGetTextureResourceVK"));
    return getTextureResourceVK ? getTextureResourceVK(context, imgVk, imageView, width, height, imgFormat, name, state) : FfxResource{};
}

typedef FfxResource(*PfnFfxGetBufferResourceVK)(FfxFsr2Context* context, VkBuffer bufVk, uint32_t size, const wchar_t* name, FfxResourceStates state);
FfxResource ffxGetBufferResourceVK(FfxFsr2Context* context, VkBuffer bufVk, uint32_t size, const wchar_t* name, FfxResourceStates state)
{
    static PfnFfxGetBufferResourceVK getBufferResourceVK = reinterpret_cast<PfnFfxGetBufferResourceVK>(DllLoader::GetInstance(GetBackendDllName().c_str()).GetProcAddress("ffxGetBufferResourceVK"));
    return getBufferResourceVK ? getBufferResourceVK(context, bufVk, size, name, state) : FfxResource{};
}

typedef FfxErrorCode(*PfnFfxFsr2ContextCreate)(FfxFsr2Context* context, const FfxFsr2ContextDescription* contextDescription);
FfxErrorCode ffxFsr2ContextCreate(FfxFsr2Context* context, const FfxFsr2ContextDescription* contextDescription)
{
    static PfnFfxFsr2ContextCreate fsr2ContextCreate = reinterpret_cast<PfnFfxFsr2ContextCreate>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr2ContextCreate"));
    return fsr2ContextCreate ? fsr2ContextCreate(context, contextDescription) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr2ContextDestroy)(FfxFsr2Context* context);
FfxErrorCode ffxFsr2ContextDestroy(FfxFsr2Context* context)
{
    static PfnFfxFsr2ContextDestroy fsr2ContextDestroy = reinterpret_cast<PfnFfxFsr2ContextDestroy>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr2ContextDestroy"));
    return fsr2ContextDestroy ? fsr2ContextDestroy(context) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr2GetJitterOffset)(float* outX, float* outY, int32_t index, int32_t phaseCount);
FfxErrorCode ffxFsr2GetJitterOffset(float* outX, float* outY, int32_t index, int32_t phaseCount)
{
    static PfnFfxFsr2GetJitterOffset fsr2GetJitterOffset = reinterpret_cast<PfnFfxFsr2GetJitterOffset>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr2GetJitterOffset"));
    return fsr2GetJitterOffset ? fsr2GetJitterOffset(outX, outY, index, phaseCount) : FFX_ERROR_INVALID_POINTER;
}

typedef int32_t(*PfnFfxFsr2GetJitterPhaseCount)(int32_t renderWidth, int32_t displayWidth);
int32_t ffxFsr2GetJitterPhaseCount(int32_t renderWidth, int32_t displayWidth)
{
    static PfnFfxFsr2GetJitterPhaseCount fsr2GetJitterPhaseCount = reinterpret_cast<PfnFfxFsr2GetJitterPhaseCount>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr2GetJitterPhaseCount"));
    return fsr2GetJitterPhaseCount ? fsr2GetJitterPhaseCount(renderWidth, displayWidth) : 0;
}

typedef FfxErrorCode(*PfnFfxFsr2ContextGenerateReactiveMask)(FfxFsr2Context* context, const FfxFsr2GenerateReactiveDescription* params);
FfxErrorCode ffxFsr2ContextGenerateReactiveMask(FfxFsr2Context* context, const FfxFsr2GenerateReactiveDescription* params)
{
    static PfnFfxFsr2ContextGenerateReactiveMask fsr2ContextGenerateReactiveMask = reinterpret_cast<PfnFfxFsr2ContextGenerateReactiveMask>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr2ContextGenerateReactiveMask"));
    return fsr2ContextGenerateReactiveMask ? fsr2ContextGenerateReactiveMask(context, params) : FFX_ERROR_INVALID_POINTER;
}

typedef FfxErrorCode(*PfnFfxFsr2ContextDispatch)(FfxFsr2Context* context, const FfxFsr2DispatchDescription* dispatchDescription);
FfxErrorCode ffxFsr2ContextDispatch(FfxFsr2Context* context, const FfxFsr2DispatchDescription* dispatchDescription)
{
    static PfnFfxFsr2ContextDispatch fsr2ContextDispatch = reinterpret_cast<PfnFfxFsr2ContextDispatch>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxFsr2ContextDispatch"));
    return fsr2ContextDispatch ? fsr2ContextDispatch(context, dispatchDescription) : FFX_ERROR_INVALID_POINTER;
}
#endif