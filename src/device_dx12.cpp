#include "device_dx12.h"

#include <limits>

#include "fsrunityplugin.h"


bool DeviceDX12::InternalInit()
{
    if (m_pUnityInterfaces != nullptr) {
        m_pUnityGraphicsD3D12 = m_pUnityInterfaces->Get<IUnityGraphicsD3D12v7>();
        // v8 lets FSR be recorded in the command list Unity is recording (see GetNativeCommandList).
        m_pUnityGraphicsD3D12v8 = m_pUnityInterfaces->Get<IUnityGraphicsD3D12v8>();
        if (m_pUnityGraphicsD3D12v8 != nullptr) {
            m_pD3D12Device = m_pUnityGraphicsD3D12v8->GetDevice();
            m_pD3D12Fence = m_pUnityGraphicsD3D12v8->GetFrameFence();
        } else if (m_pUnityGraphicsD3D12 != nullptr) {
            m_pD3D12Device = m_pUnityGraphicsD3D12->GetDevice();
            m_pD3D12Fence = m_pUnityGraphicsD3D12->GetFrameFence();
            FSR_LOG("AMD FSR: Unity has no IUnityGraphicsD3D12v8, so FSR is recorded in a command list of its own");
        }
        ConfigureEvents();
    }
    return m_pD3D12Device != nullptr;
}

// FSR's dispatch and reactive mask go in the command list Unity is recording (see GetNativeCommandList), so their events
// don't need the graphics queue: for an event that does (kUnityD3D12GraphicsQueueAccess_Allow), Unity keeps its worker
// threads off the queue, waiting for them first, and gives no access to that command list. FSR sets descriptor heaps, a
// root signature and pipeline states of its own, which Unity sets again after the event, and needs no render texture
// bound. Only the event IDs Unity reserved for this plugin are configured (see FSRGetEventID): the ones scripts issued
// before carry the instance in their upper bits, and could be another plugin's.
void DeviceDX12::ConfigureEvents()
{
    if (m_pUnityGraphicsD3D12v8 == nullptr) {
        return;
    }
    UnityD3D12PluginEventConfig config = {};
    config.graphicsQueueAccess = kUnityD3D12GraphicsQueueAccess_DontCare;
    config.flags = kUnityD3D12EventConfigFlag_ModifiesCommandBuffersState;
    config.ensureActiveRenderTextureIsBound = false;
    for (FSRUnityPlugin::PassEvent passEvent : {FSRUnityPlugin::PassEvent::DISPATCH, FSRUnityPlugin::PassEvent::REACTIVEMASK}) {
        int eventID = FSRUnityPlugin::EventID(passEvent);
        if (eventID >= 0) {
            m_pUnityGraphicsD3D12v8->ConfigureEvent(eventID, &config);
        }
    }
}

void DeviceDX12::InternalDestroy()
{
    Wait();
    for (auto& commandBuffer : m_CommandBufferList) {
        commandBuffer.d3d12CommandAllocator->Release();
        commandBuffer.d3d12CommandList->Release();
    }
    m_CommandBufferList.clear();
    m_pD3D12Device = nullptr;
    m_pD3D12Fence = nullptr;
    m_pUnityGraphicsD3D12 = nullptr;
    m_pUnityGraphicsD3D12v8 = nullptr;
    m_pUnityCommandList = nullptr;
}

void* DeviceDX12::GetNativeResource(void* resource, void* desc, NativeResourceState state, bool isBuffer, bool isRenderBuffer)
{
    if (resource && isRenderBuffer) {
        UnityRenderBuffer renderBuffer = static_cast<UnityRenderBuffer>(resource);
        if (m_pUnityGraphicsD3D12v8 != nullptr) {
            resource = m_pUnityGraphicsD3D12v8->TextureFromRenderBuffer(renderBuffer);
        } else if (m_pUnityGraphicsD3D12 != nullptr) {
            resource = m_pUnityGraphicsD3D12->TextureFromRenderBuffer(renderBuffer);
        } else {
            resource = nullptr;
        }
    }
    if (resource && desc) {
        *static_cast<D3D12_RESOURCE_DESC*>(desc) = static_cast<ID3D12Resource*>(resource)->GetDesc();
    }
    if (resource) {
        m_ResourceStates.push_back({static_cast<ID3D12Resource*>(resource),
            static_cast<D3D12_RESOURCE_STATES>(state.state),
            static_cast<D3D12_RESOURCE_STATES>(state.state)});
        RequestState(static_cast<ID3D12Resource*>(resource), static_cast<D3D12_RESOURCE_STATES>(state.state));
    }
    return resource;
}

void* DeviceDX12::GetNativeResourceByID(UnityTextureID textureID, void* desc, NativeResourceState state)
{
    ID3D12Resource* resource = nullptr;
    if (m_pUnityGraphicsD3D12 != nullptr) {
        resource = m_pUnityGraphicsD3D12->TextureFromNativeTexture(textureID);
    }
    if (resource && desc) {
        *static_cast<D3D12_RESOURCE_DESC*>(desc) = static_cast<ID3D12Resource*>(resource)->GetDesc();
    }
    if (resource) {
        m_ResourceStates.push_back({static_cast<ID3D12Resource*>(resource),
            static_cast<D3D12_RESOURCE_STATES>(state.state),
            static_cast<D3D12_RESOURCE_STATES>(state.state)});
        RequestState(resource, static_cast<D3D12_RESOURCE_STATES>(state.state));
    }
    return resource;
}

// When FSR is recorded in Unity's command list, Unity puts each resource in the state FSR uses it in, with a barrier
// in that command list. The resources are therefore looked up before the command list is, so the barriers come first.
void DeviceDX12::RequestState(ID3D12Resource* resource, D3D12_RESOURCE_STATES state)
{
    if (m_pUnityGraphicsD3D12v8 != nullptr) {
        m_pUnityGraphicsD3D12v8->RequestResourceState(resource, state);
    }
}

void* DeviceDX12::GetNativeCommandList()
{
    // FSR goes in the command list Unity is recording, so that the GPU runs it in its place in the frame. A command list
    // of its own, given to ExecuteCommandList, can run before work Unity has recorded but not yet submitted (such as
    // transparent objects drawn just before FSR), and costs a submission of its own every time.
    m_pUnityCommandList = nullptr;
    if (m_pUnityGraphicsD3D12v8 != nullptr) {
        UnityGraphicsD3D12RecordingState recordingState = {};
        if (m_pUnityGraphicsD3D12v8->CommandRecordingState(&recordingState) && recordingState.commandList != nullptr) {
            m_pUnityCommandList = recordingState.commandList;
            return m_pUnityCommandList;
        }
    }
    ID3D12CommandAllocator* d3d12CommandAllocator = nullptr;
    ID3D12GraphicsCommandList2* d3d12CommandList = nullptr;
    if (m_pD3D12Fence != nullptr) {
        for (auto& commandBuffer : m_CommandBufferList) {
            if (m_pD3D12Fence->GetCompletedValue() >= commandBuffer.fenceValue) {
                d3d12CommandAllocator = commandBuffer.d3d12CommandAllocator;
                d3d12CommandList = commandBuffer.d3d12CommandList;
                commandBuffer.fenceValue = (std::numeric_limits<uint64_t>::max)();
                break;
            }
        }
        if (d3d12CommandAllocator != nullptr && d3d12CommandList != nullptr) {
            HRESULT hr = d3d12CommandAllocator->Reset();
            if (FAILED(hr)) {
                FSR_ERROR("Failed to reset command allocator!");
            }
            hr = d3d12CommandList->Reset(d3d12CommandAllocator, nullptr);
            if (FAILED(hr)) {
                FSR_ERROR("Failed to reset command list!");
            }
        }
    }
    if (d3d12CommandList == nullptr) {
        if (m_pD3D12Device != nullptr) {
            HRESULT hr = m_pD3D12Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&d3d12CommandAllocator));
            if (FAILED(hr)) {
                FSR_ERROR("Failed to create command allocator!");
            }
            hr = m_pD3D12Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, d3d12CommandAllocator, nullptr, IID_PPV_ARGS(&d3d12CommandList));
            if (FAILED(hr)) {
                FSR_ERROR("Failed to create command list!");
            }
            m_CommandBufferList.push_back({d3d12CommandAllocator, d3d12CommandList, (std::numeric_limits<uint64_t>::max)()});
        }
    }
    return d3d12CommandList;
}

uint64_t DeviceDX12::ExecuteCommandList(void* commandList)
{
    if (commandList != nullptr && commandList == m_pUnityCommandList) {
        // Recorded in Unity's command list, which Unity submits with the rest of the frame. FSR leaves each resource in
        // the state it was given, which Unity is told (the output as written through an unordered access view). The
        // fence value is the one ExecuteCommandList would have returned: it's set once the current frame completes.
        for (auto& resourceState : m_ResourceStates) {
            m_pUnityGraphicsD3D12v8->NotifyResourceState(resourceState.resource, resourceState.current,
                resourceState.current == D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        }
        m_ResourceStates.clear();
        m_pUnityCommandList = nullptr;
        return m_pUnityGraphicsD3D12v8->GetNextFrameFenceValue();
    }
    uint64_t fenceValue = 0;
    static_cast<ID3D12GraphicsCommandList2*>(commandList)->Close();
    if (m_pUnityGraphicsD3D12v8 != nullptr) {
        fenceValue = m_pUnityGraphicsD3D12v8->ExecuteCommandList(static_cast<ID3D12GraphicsCommandList*>(commandList), static_cast<int>(m_ResourceStates.size()), m_ResourceStates.data());
        for (auto& commandBuffer : m_CommandBufferList) {
            if (commandList == commandBuffer.d3d12CommandList) {
                commandBuffer.fenceValue = fenceValue;
                break;
            }
        }
        m_ResourceStates.clear();
    } else if (m_pUnityGraphicsD3D12 != nullptr) {
        //m_pUnityGraphicsD3D12->GetCommandQueue()->ExecuteCommandLists(1, reinterpret_cast<ID3D12CommandList* const*>(&commandList));
        fenceValue = m_pUnityGraphicsD3D12->ExecuteCommandList(static_cast<ID3D12GraphicsCommandList*>(commandList), static_cast<int>(m_ResourceStates.size()), m_ResourceStates.data());
        for (auto& commandBuffer : m_CommandBufferList) {
            if (commandList == commandBuffer.d3d12CommandList) {
                commandBuffer.fenceValue = fenceValue;
                break;
            }
        }
        m_ResourceStates.clear();
    }
    return fenceValue;
}

void DeviceDX12::DiscardResources()
{
    m_ResourceStates.clear();
}

void DeviceDX12::Wait()
{
    if (m_pD3D12Fence != nullptr) {
        for (auto& commandBuffer : m_CommandBufferList) {
            if (commandBuffer.fenceValue != (std::numeric_limits<uint64_t>::max)() && m_pD3D12Fence->GetCompletedValue() < commandBuffer.fenceValue) {
                HANDLE hHandleFenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
                HRESULT hr = m_pD3D12Fence->SetEventOnCompletion(commandBuffer.fenceValue, hHandleFenceEvent);
                if (FAILED(hr)) {
                    FSR_ERROR("Failed to set event on completion!");
                    break;
                }
                WaitForSingleObject(hHandleFenceEvent, INFINITE);
                CloseHandle(hHandleFenceEvent);
            }
        }
    }
}

void DeviceDX12::Wait(uint64_t fenceValue)
{
    if (m_pD3D12Fence != nullptr) {
        if (m_pD3D12Fence->GetCompletedValue() < fenceValue) {
            HANDLE hHandleFenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
            HRESULT hr = m_pD3D12Fence->SetEventOnCompletion(fenceValue, hHandleFenceEvent);
            if (FAILED(hr)) {
                FSR_ERROR("Failed to set event on completion!");
                return;
            }
            WaitForSingleObject(hHandleFenceEvent, INFINITE);
            CloseHandle(hHandleFenceEvent);
        }
    }
}