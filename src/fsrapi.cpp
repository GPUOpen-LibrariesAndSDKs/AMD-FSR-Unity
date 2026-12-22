#include "fsrapi.h"

#include <fstream>
#include <memory>
#include <unordered_map>

#include "fsrunityplugin.h"
#include "device.h"

#include "ffx_api.hpp"

#if defined(FSR_BACKEND_ALL)
#include "dllloader.h"
#endif

#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
#define FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_WAITCALLBACK      FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_WAITCALLBACK_DX12
#define FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING_DX12
#define PfnFfxResourceAllocatorFunc   PfnFfxResourceAllocatorFuncDX12
#define PfnFfxResourceDeallocatorFunc PfnFfxResourceDeallocatorFuncDX12
#include "dx12/ffx_api_dx12.hpp"
#undef PfnFfxResourceDeallocatorFunc
#undef PfnFfxResourceAllocatorFunc
#undef FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING
#undef FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_WAITCALLBACK
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
#define FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_WAITCALLBACK      FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_WAITCALLBACK_VK
#define FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING_VK
#define PfnFfxResourceAllocatorFunc   PfnFfxResourceAllocatorFuncVK
#define PfnFfxResourceDeallocatorFunc PfnFfxResourceDeallocatorFuncVK
#include "vk/ffx_api_vk.hpp"
#undef PfnFfxResourceDeallocatorFunc
#undef PfnFfxResourceAllocatorFunc
#undef FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING
#undef FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_WAITCALLBACK
#include "IUnityGraphicsVulkan.h"
#endif


static FfxApiResource ffxApiGetResource(void* resource, uint32_t state = FFX_API_RESOURCE_STATE_COMPUTE_READ, uint32_t additionalUsages = 0, bool isBuffer = false, bool isRenderBuffer = false);
static FfxApiResource ffxApiGetResourceByID(UnityTextureID textureID, uint32_t state = FFX_API_RESOURCE_STATE_COMPUTE_READ, uint32_t additionalUsages = 0);

FSRAPI& FSRAPI::GetInstance(uint32_t id)
{
    static std::unordered_map<uint32_t, std::unique_ptr<FSRAPI>> instancesMap;
    auto it = instancesMap.find(id);
    if (it == instancesMap.end()) {
        instancesMap[id] = std::make_unique<FSRAPI>();
    }
    return *instancesMap[id];
}

uint64_t FSRAPI::Query(uint32_t fsrVersion)
{
    uint64_t versionId = 0;
    ffx::QueryDescGetVersions versionQuery{};
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
#if defined(FFX_UPSCALER_VERSION) && (FFX_UPSCALER_VERSION >= ((4u << 22) | (1u << 12) | 2u))
    VkDeviceContext deviceContext{};
#endif
#endif
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer)
    {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
        versionQuery.device = Device::GetInstance().GetNativeDevice();
        break;
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
#if defined(FFX_UPSCALER_VERSION) && (FFX_UPSCALER_VERSION >= ((4u << 22) | (1u << 12) | 2u))
        deviceContext.vkDevice = static_cast<VkDevice>(Device::GetInstance().GetNativeDevice());
        deviceContext.vkPhysicalDevice = static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().physicalDevice;
        deviceContext.vkDeviceProcAddr = vkGetDeviceProcAddr;
        versionQuery.device = &deviceContext;
#endif
        break;
#endif
    default:
        return 0;
    }
    versionQuery.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    uint64_t versionCount = 0;
    versionQuery.outputCount = &versionCount;
    ffxQuery(nullptr, &versionQuery.header);

    std::vector<const char*> versionNames;
    std::vector<uint64_t> versionIds;
    versionIds.resize(versionCount);
    versionNames.resize(versionCount);
    versionQuery.versionIds = versionIds.data();
    versionQuery.versionNames = versionNames.data();
    ffxQuery(nullptr, &versionQuery.header);

    for (size_t i = 0; i < versionCount; ++i) {
        if (static_cast<uint32_t>(versionNames[i][0] - '0') == fsrVersion) {
            versionId = versionIds[i];
            break;
        }
    }
    return versionId;
}

ffx::ReturnCode FSRAPI::Init(const InitParam& initParam, uint32_t fsrVersion)
{
    Destroy();

    ffx::CreateContextDescOverrideVersion versionOverride{};
    if (fsrVersion != 0) {
        versionOverride.versionId = Query(fsrVersion);
        if (versionOverride.versionId == 0) {
            return ffx::ReturnCode::ErrorNoProvider;
        }
    }

    ffx::CreateContextDescUpscale createFsr{};
    createFsr.maxUpscaleSize = {initParam.displaySizeWidth, initParam.displaySizeHeight};
    createFsr.maxRenderSize = {initParam.displaySizeWidth, initParam.displaySizeHeight};
    createFsr.flags = initParam.flags;

    ffx::ReturnCode retCode = ffx::ReturnCode::Error;
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
    {
        ffx::CreateBackendDX12Desc backendDesc{};
        backendDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        backendDesc.device = static_cast<ID3D12Device*>(Device::GetInstance().GetNativeDevice());
        if (fsrVersion != 0) {
            retCode = ffx::CreateContext(m_Context, nullptr, createFsr, backendDesc, versionOverride);
        } else {
            retCode = ffx::CreateContext(m_Context, nullptr, createFsr, backendDesc);
        }
        break;
    }
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
    {
        ffx::CreateBackendVKDesc backendDesc{};
        backendDesc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
#if defined(FFX_UPSCALER_VERSION) && (FFX_UPSCALER_VERSION >= ((4u << 22) | (1u << 12) | 2u))
        backendDesc.deviceContext.vkDevice = static_cast<VkDevice>(Device::GetInstance().GetNativeDevice());
        backendDesc.deviceContext.vkPhysicalDevice = static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().physicalDevice;
        backendDesc.deviceContext.vkDeviceProcAddr = vkGetDeviceProcAddr;
#else
        backendDesc.vkDevice = static_cast<VkDevice>(Device::GetInstance().GetNativeDevice());
        backendDesc.vkPhysicalDevice = static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().physicalDevice;
        backendDesc.vkDeviceProcAddr = vkGetDeviceProcAddr;
#endif
        if (fsrVersion != 0) {
            retCode = ffx::CreateContext(m_Context, nullptr, createFsr, backendDesc, versionOverride);
        } else {
            retCode = ffx::CreateContext(m_Context, nullptr, createFsr, backendDesc);
        }
        break;
    }
#endif
    default:
        FSR_ERROR("Unsupported fsrapi backend");
        break;
    }

    if (retCode == ffx::ReturnCode::Ok) {
        m_ContextCreated = true;
    } else {
        FSR_ERROR("ffxCreateContext Init failed");
    }
    return retCode;
}

void FSRAPI::Destroy()
{
    if (m_ContextCreated) {
        Device::GetInstance().Wait(m_FenceValue);
        ffx::DestroyContext(m_Context);
        m_ContextCreated = false;
    }
}

std::array<float, 2> FSRAPI::GetJitterOffset(int32_t index, int32_t renderWidth, int32_t displayWidth)
{
    std::array<float, 2> jitterOffset{};

    ffxReturnCode_t retCode;
    int32_t jitterPhaseCount;
    ffx::QueryDescUpscaleGetJitterPhaseCount getJitterPhaseDesc{};
    getJitterPhaseDesc.displayWidth = displayWidth;
    getJitterPhaseDesc.renderWidth = renderWidth;
    getJitterPhaseDesc.pOutPhaseCount = &jitterPhaseCount;

    retCode = ffxQuery(nullptr, &getJitterPhaseDesc.header);
    if (retCode != FFX_API_RETURN_OK) {
        FSR_ERROR("ffxQuery GetJitterPhaseCount failed");
    }

    ffx::QueryDescUpscaleGetJitterOffset getJitterOffsetDesc{};
    getJitterOffsetDesc.index = index;
    getJitterOffsetDesc.phaseCount = jitterPhaseCount;
    getJitterOffsetDesc.pOutX = &jitterOffset[0];
    getJitterOffsetDesc.pOutY = &jitterOffset[1];

    retCode = ffxQuery(nullptr, &getJitterOffsetDesc.header);
    if (retCode != FFX_API_RETURN_OK) {
        FSR_ERROR("ffxQuery GetJitterOffset failed");
    }

    return jitterOffset;
}

ffx::ReturnCode FSRAPI::GenerateReactiveMask(const GenReactiveParam& genReactiveParam)
{
    if (m_ContextCreated) {
        // The textures are looked up before the command list is (see DeviceDX12::RequestState).
        const uint32_t flags = genReactiveParam.flags;
        ffx::DispatchDescUpscaleGenerateReactiveMask genReactiveDesc{};
        genReactiveDesc.colorOpaqueOnly = ffxApiGetResource(genReactiveParam.colorOpaqueOnly, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR_OPAQUE_ONLY) != 0);
        //genReactiveDesc.colorOpaqueOnly = ffxApiGetResourceByID(m_TextureIDs[TextureName::COLOR_OPAQUE_ONLY]);
        genReactiveDesc.colorPreUpscale = ffxApiGetResource(genReactiveParam.colorPreUpscale, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR_PRE_UPSCALE) != 0);
        //genReactiveDesc.colorPreUpscale = ffxApiGetResourceByID(m_TextureIDs[TextureName::COLOR_PRE_UPSCALE]);
        genReactiveDesc.outReactive = ffxApiGetResource(genReactiveParam.outReactive, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_OUT_REACTIVE) != 0);
        //genReactiveDesc.outReactive = ffxApiGetResourceByID(m_TextureIDs[TextureName::REACTIVE], FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        std::string missing;
        FSRUnityPlugin::CheckTexture(missing, "colorOpaqueOnly", genReactiveParam.colorOpaqueOnly, genReactiveDesc.colorOpaqueOnly.resource);
        FSRUnityPlugin::CheckTexture(missing, "colorPreUpscale", genReactiveParam.colorPreUpscale, genReactiveDesc.colorPreUpscale.resource);
        FSRUnityPlugin::CheckTexture(missing, "outReactive", genReactiveParam.outReactive, genReactiveDesc.outReactive.resource);
        if (!missing.empty()) {
            Device::GetInstance().DiscardResources();
            FSR_ERROR(("AMD FSR: Skipped generating the reactive mask. Missing: " + missing).c_str());
            return ffx::ReturnCode::ErrorParameter;
        }

        void* commandList = Device::GetInstance().GetNativeCommandList();
        genReactiveDesc.commandList = commandList;
        genReactiveDesc.renderSize.width = genReactiveParam.renderSizeWidth;
        genReactiveDesc.renderSize.height = genReactiveParam.renderSizeHeight;
        genReactiveDesc.scale = genReactiveParam.scale;
        genReactiveDesc.cutoffThreshold = genReactiveParam.cutoffThreshold;
        genReactiveDesc.binaryValue = genReactiveParam.binaryValue;
        genReactiveDesc.flags = flags & ~FSRUnityPlugin::RENDER_BUFFER_ALL;
        ffx::ReturnCode retCode = ffx::Dispatch(m_Context, genReactiveDesc);
        if (retCode != ffx::ReturnCode::Ok) {
            FSR_ERROR("ffxDispatch GenerateReactiveMask failed");
        }
        m_FenceValue = Device::GetInstance().ExecuteCommandList(commandList);
        return retCode;
    } else
        return ffx::ReturnCode::Error;
}

ffx::ReturnCode FSRAPI::Dispatch(const DispatchParam& dispatchParam)
{
    if (m_ContextCreated) {
        // The textures are looked up before the command list is (see DeviceDX12::RequestState).
        const uint32_t flags = dispatchParam.flags;
        ffx::DispatchDescUpscale dispatchDesc{};
        dispatchDesc.color = ffxApiGetResource(dispatchParam.color, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_COLOR) != 0);
        //dispatchDesc.color = ffxApiGetResourceByID(m_TextureIDs[TextureName::COLOR]);
        dispatchDesc.depth = ffxApiGetResource(dispatchParam.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_DEPTH) != 0);
        //dispatchDesc.depth = ffxApiGetResourceByID(m_TextureIDs[TextureName::DEPTH]);
        dispatchDesc.motionVectors = ffxApiGetResource(dispatchParam.motionVectors, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_MOTION_VECTORS) != 0);
        //dispatchDesc.motionVectors = ffxApiGetResourceByID(m_TextureIDs[TextureName::MOTION_VECTORS]);
        dispatchDesc.exposure = ffxApiGetResource(dispatchParam.exposure, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_EXPOSURE) != 0);
        //dispatchDesc.exposure = ffxApiGetResourceByID(m_TextureIDs[TextureName::EXPOSURE]);
        dispatchDesc.reactive = ffxApiGetResource(dispatchParam.reactive, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_REACTIVE) != 0);
        //dispatchDesc.reactive = ffxApiGetResourceByID(m_TextureIDs[TextureName::REACTIVE]);
        dispatchDesc.transparencyAndComposition = ffxApiGetResource(dispatchParam.transparencyAndComposition, FFX_API_RESOURCE_STATE_COMPUTE_READ, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_TRANSPARENCY_AND_COMPOSITION) != 0);
        //dispatchDesc.transparencyAndComposition = ffxApiGetResourceByID(m_TextureIDs[TextureName::TRANSPARENT_AND_COMPOSITION]);
        dispatchDesc.output = ffxApiGetResource(dispatchParam.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, 0, false, (flags & FSRUnityPlugin::RENDER_BUFFER_OUTPUT) != 0);
        //dispatchDesc.output = ffxApiGetResourceByID(m_TextureIDs[TextureName::OUTPUT], FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        std::string missing;
        FSRUnityPlugin::CheckTexture(missing, "color", dispatchParam.color, dispatchDesc.color.resource);
        FSRUnityPlugin::CheckTexture(missing, "depth", dispatchParam.depth, dispatchDesc.depth.resource);
        FSRUnityPlugin::CheckTexture(missing, "motionVectors", dispatchParam.motionVectors, dispatchDesc.motionVectors.resource);
        FSRUnityPlugin::CheckTexture(missing, "output", dispatchParam.output, dispatchDesc.output.resource);
        if (!missing.empty()) {
            Device::GetInstance().DiscardResources();
            FSR_ERROR(("AMD FSR: Skipped upscaling a frame. Missing: " + missing).c_str());
            return ffx::ReturnCode::ErrorParameter;
        }

        void* commandList = Device::GetInstance().GetNativeCommandList();
        dispatchDesc.commandList = commandList;
        dispatchDesc.jitterOffset.x = dispatchParam.jitterOffsetX;
        dispatchDesc.jitterOffset.y = dispatchParam.jitterOffsetY;
        dispatchDesc.motionVectorScale.x = dispatchParam.motionVectorScaleX;
        dispatchDesc.motionVectorScale.y = dispatchParam.motionVectorScaleY;
        dispatchDesc.reset = dispatchParam.reset;
        dispatchDesc.enableSharpening = dispatchParam.enableSharpening;
        dispatchDesc.sharpness = dispatchParam.sharpness;
        dispatchDesc.frameTimeDelta = dispatchParam.frameTimeDelta;
        dispatchDesc.preExposure = dispatchParam.preExposure;
        dispatchDesc.renderSize.width = dispatchParam.renderSizeWidth;
        dispatchDesc.renderSize.height = dispatchParam.renderSizeHeight;
        dispatchDesc.cameraFovAngleVertical = dispatchParam.cameraFovAngleVertical;
        dispatchDesc.cameraFar = dispatchParam.cameraFar;
        dispatchDesc.cameraNear = dispatchParam.cameraNear;
        dispatchDesc.flags = flags & ~FSRUnityPlugin::RENDER_BUFFER_ALL;

        ffx::ReturnCode retCode = ffx::Dispatch(m_Context, dispatchDesc);
        if (retCode != ffx::ReturnCode::Ok) {
            FSR_ERROR("ffxDispatch Dispatch failed");
        }
        m_FenceValue = Device::GetInstance().ExecuteCommandList(commandList);
        return retCode;
    } else
        return ffx::ReturnCode::Error;
}

void FSRAPI::SetTextureID(TextureName textureName, UnityTextureID textureID)
{
    if (textureName > TextureName::INVALID && textureName < TextureName::MAX) {
        m_TextureIDs[textureName] = textureID;
    }
}

static FfxApiResource ffxApiGetResource(void* resource, uint32_t state, uint32_t additionalUsages, bool isBuffer, bool isRenderBuffer)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_API_RESOURCE_STATE_UNORDERED_ACCESS:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                break;
            case FFX_API_RESOURCE_STATE_COMPUTE_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            case FFX_API_RESOURCE_STATE_COPY_SRC:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            case FFX_API_RESOURCE_STATE_COPY_DEST:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_DEST);
                break;
            case FFX_API_RESOURCE_STATE_GENERIC_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            default:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            }
            return result;
        };
        void* nativeResource = Device::GetInstance().GetNativeResource(resource, nullptr, getResourceState(state), false, isRenderBuffer);
        FfxApiResource res = ffxApiGetResourceDX12(static_cast<ID3D12Resource*>(nativeResource), state);
        res.description.usage |= additionalUsages;
        return res;
    }
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_API_RESOURCE_STATE_UNORDERED_ACCESS:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_GENERAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
                break;
            case FFX_API_RESOURCE_STATE_COMPUTE_READ:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT);
                break;
            case FFX_API_RESOURCE_STATE_COPY_SRC:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_READ_BIT);
                break;
            case FFX_API_RESOURCE_STATE_COPY_DEST:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_WRITE_BIT);
                break;
            case FFX_API_RESOURCE_STATE_GENERIC_READ:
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
            VkBufferCreateInfo bufferCreateInfo = {};
            bufferCreateInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            bufferCreateInfo.size = vulkanBuffer.sizeInBytes;
            bufferCreateInfo.usage = vulkanBuffer.usage;
            bufferCreateInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            bufferCreateInfo.queueFamilyIndexCount = 1;
            bufferCreateInfo.pQueueFamilyIndices = &static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().queueFamilyIndex;
            return ffxApiGetResourceVK(nativeResource, ffxApiGetBufferResourceDescriptionVK(vulkanBuffer.buffer, bufferCreateInfo, additionalUsages), state);
        } else {
            UnityVulkanImage vulkanImage = {};
            void* nativeResource = Device::GetInstance().GetNativeResource(resource, &vulkanImage, getResourceState(state), false, isRenderBuffer);
            VkImageCreateInfo createInfo = {};
            createInfo.imageType = vulkanImage.type;
            createInfo.format = vulkanImage.format;
            createInfo.extent = vulkanImage.extent;
            createInfo.mipLevels = vulkanImage.mipCount;
            createInfo.arrayLayers = vulkanImage.layers;
            createInfo.samples = vulkanImage.samples;
            createInfo.tiling = vulkanImage.tiling;
            createInfo.usage = vulkanImage.usage;
            createInfo.queueFamilyIndexCount = static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().queueFamilyIndex;
            createInfo.initialLayout = vulkanImage.layout;
            createInfo.pNext = vulkanImage.image;
            return ffxApiGetResourceVK(nativeResource, ffxApiGetImageResourceDescriptionVK(vulkanImage.image, createInfo, additionalUsages), state);
        }
    }
#endif
    default:
        FSR_ERROR("Unsupported fsrapi backend");
        return FfxApiResource{};
    }
}

static FfxApiResource ffxApiGetResourceByID(UnityTextureID textureID, uint32_t state, uint32_t additionalUsages)
{
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
#if defined(FSR_BACKEND_DX12) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererD3D12:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_API_RESOURCE_STATE_UNORDERED_ACCESS:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                break;
            case FFX_API_RESOURCE_STATE_COMPUTE_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            case FFX_API_RESOURCE_STATE_COPY_SRC:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            case FFX_API_RESOURCE_STATE_COPY_DEST:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_COPY_DEST);
                break;
            case FFX_API_RESOURCE_STATE_GENERIC_READ:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE);
                break;
            default:
                result.state = static_cast<uint32_t>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                break;
            }
            return result;
        };
        void* nativeResource = Device::GetInstance().GetNativeResourceByID(textureID, nullptr, getResourceState(state));
        FfxApiResource res = ffxApiGetResourceDX12(static_cast<ID3D12Resource*>(nativeResource), state);
        res.description.usage |= additionalUsages;
        return res;
    }
#endif
#if defined(FSR_BACKEND_VK) || defined(FSR_BACKEND_ALL)
    case kUnityGfxRendererVulkan:
    {
        auto getResourceState = [](uint32_t ffxState) {
            NativeResourceState result{};
            switch (ffxState) {
            case FFX_API_RESOURCE_STATE_UNORDERED_ACCESS:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_GENERAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
                break;
            case FFX_API_RESOURCE_STATE_COMPUTE_READ:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_SHADER_READ_BIT);
                break;
            case FFX_API_RESOURCE_STATE_COPY_SRC:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_READ_BIT);
                break;
            case FFX_API_RESOURCE_STATE_COPY_DEST:
                result.layout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                result.stage = static_cast<uint32_t>(VK_PIPELINE_STAGE_TRANSFER_BIT);
                result.access = static_cast<uint32_t>(VK_ACCESS_TRANSFER_WRITE_BIT);
                break;
            case FFX_API_RESOURCE_STATE_GENERIC_READ:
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
        VkImageCreateInfo createInfo = {};
        createInfo.imageType = vulkanImage.type;
        createInfo.format = vulkanImage.format;
        createInfo.extent = vulkanImage.extent;
        createInfo.mipLevels = vulkanImage.mipCount;
        createInfo.arrayLayers = vulkanImage.layers;
        createInfo.samples = vulkanImage.samples;
        createInfo.tiling = vulkanImage.tiling;
        createInfo.usage = vulkanImage.usage;
        createInfo.queueFamilyIndexCount = static_cast<IUnityGraphicsVulkanV2*>(Device::GetInstance().GetGraphicsInterfaces())->Instance().queueFamilyIndex;
        createInfo.initialLayout = vulkanImage.layout;
        createInfo.pNext = vulkanImage.image;
        return ffxApiGetResourceVK(nativeResource, ffxApiGetImageResourceDescriptionVK(vulkanImage.image, createInfo, additionalUsages), state);
    }
#endif
    default:
        FSR_ERROR("Unsupported fsrapi backend");
        return FfxApiResource{};
    }
}

#if defined(FSR_BACKEND_ALL)
static std::wstring GetDllName()
{
    auto checkDllExists = [](const wchar_t* dllName) {
        HMODULE hModule = NULL;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&GetDllName), &hModule)) {
            wchar_t szPath[MAX_PATH] = {};
            if (GetModuleFileNameW(hModule, szPath, MAX_PATH) > 0) {
                std::wstring fullPath = szPath;
                size_t pos = fullPath.find_last_of(L'\\');
                if (pos != std::wstring::npos) {
                    fullPath = fullPath.substr(0, pos + 1);
                    std::ifstream file(fullPath + dllName);
                    return file.good();
                }
            }
        }
        return false;
    };
    UnityGfxRenderer renderer = FSRUnityPlugin::UnityGraphics->GetRenderer();
    switch (renderer) {
    case kUnityGfxRendererD3D12:
#if defined(_DEBUG)
        return checkDllExists(L"amd_fidelityfx_upscaler_dx12.dll") ? L"amd_fidelityfx_upscaler_dx12.dll" : L"amd_fidelityfx_dx12d.dll";
#else
        return checkDllExists(L"amd_fidelityfx_upscaler_dx12.dll") ? L"amd_fidelityfx_upscaler_dx12.dll" : L"amd_fidelityfx_dx12.dll";
#endif
    case kUnityGfxRendererVulkan:
#if defined(_DEBUG)
        return checkDllExists(L"amd_fidelityfx_upscaler_vk.dll") ? L"amd_fidelityfx_upscaler_vk.dll" : L"amd_fidelityfx_vkd.dll";
#else
        return checkDllExists(L"amd_fidelityfx_upscaler_vk.dll") ? L"amd_fidelityfx_upscaler_vk.dll" : L"amd_fidelityfx_vk.dll";
#endif
    default:
        FSR_ERROR("Unsupported fsrapi backend");
        return L"";
    }
}

ffxReturnCode_t ffxCreateContext(ffxContext* context, ffxCreateContextDescHeader* desc, const ffxAllocationCallbacks* memCb)
{
    static PfnFfxCreateContext createContext = reinterpret_cast<PfnFfxCreateContext>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxCreateContext"));
    return createContext ? createContext(context, desc, memCb) : FFX_API_RETURN_NO_PROVIDER;
}

ffxReturnCode_t ffxDestroyContext(ffxContext* context, const ffxAllocationCallbacks* memCb)
{
    static PfnFfxDestroyContext destroyContext = reinterpret_cast<PfnFfxDestroyContext>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxDestroyContext"));
    return destroyContext ? destroyContext(context, memCb) : FFX_API_RETURN_NO_PROVIDER;
}

ffxReturnCode_t ffxConfigure(ffxContext* context, const ffxConfigureDescHeader* desc)
{
    static PfnFfxConfigure configure = reinterpret_cast<PfnFfxConfigure>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxConfigure"));
    return configure ? configure(context, desc) : FFX_API_RETURN_NO_PROVIDER;
}

ffxReturnCode_t ffxQuery(ffxContext* context, ffxQueryDescHeader* desc)
{
    static PfnFfxQuery query = reinterpret_cast<PfnFfxQuery>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxQuery"));
    return query ? query(context, desc) : FFX_API_RETURN_NO_PROVIDER;
}

ffxReturnCode_t ffxDispatch(ffxContext* context, const ffxDispatchDescHeader* desc)
{
    static PfnFfxDispatch dispatch = reinterpret_cast<PfnFfxDispatch>(DllLoader::GetInstance(GetDllName().c_str()).GetProcAddress("ffxDispatch"));
    return dispatch ? dispatch(context, desc) : FFX_API_RETURN_NO_PROVIDER;
}
#endif