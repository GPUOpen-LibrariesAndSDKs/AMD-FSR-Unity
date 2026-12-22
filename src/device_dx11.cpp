#include "device_dx11.h"


bool DeviceDX11::InternalInit()
{
    if (m_pUnityInterfaces != nullptr) {
        m_pUnityGraphicsD3D11 = m_pUnityInterfaces->Get<IUnityGraphicsD3D11>();
        if (m_pUnityGraphicsD3D11 != nullptr) {
            m_pD3D11Device = m_pUnityGraphicsD3D11->GetDevice();
        }
        if (m_pD3D11Device != nullptr) {
            m_pD3D11Device->GetImmediateContext(&m_pD3D11DeviceContext);
        }
    }
    return m_pD3D11Device != nullptr;
}

void DeviceDX11::InternalDestroy()
{
    m_pD3D11DeviceContext->Release();
    m_pD3D11Device = nullptr;
    m_pUnityGraphicsD3D11 = nullptr;
}

void* DeviceDX11::GetNativeResource(void* resource, void* desc, NativeResourceState state, bool isBuffer, bool isRenderBuffer)
{
    if (resource && isRenderBuffer) {
        resource = m_pUnityGraphicsD3D11 != nullptr ? m_pUnityGraphicsD3D11->TextureFromRenderBuffer(static_cast<UnityRenderBuffer>(resource)) : nullptr;
    }
    if (resource && desc) {
        D3D11_RESOURCE_DIMENSION resourceDimension;
        static_cast<ID3D11Resource*>(resource)->GetType(&resourceDimension);
        switch (resourceDimension)
        {
        case D3D11_RESOURCE_DIMENSION_BUFFER:
        {
            ID3D11Buffer* pBuffer = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Buffer, (void**)&pBuffer);
            if (pBuffer) {
                pBuffer->GetDesc(static_cast<D3D11_BUFFER_DESC*>(desc));
                pBuffer->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
        {
            ID3D11Texture1D* pTexture1D = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Texture1D, (void**)&pTexture1D);
            if (pTexture1D) {
                pTexture1D->GetDesc(static_cast<D3D11_TEXTURE1D_DESC*>(desc));
                pTexture1D->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE2D:
        {
            ID3D11Texture2D* pTexture2D = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Texture2D, (void**)&pTexture2D);
            if (pTexture2D) {
                pTexture2D->GetDesc(static_cast<D3D11_TEXTURE2D_DESC*>(desc));
                pTexture2D->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
        {
            ID3D11Texture3D* pTexture3D = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Texture3D, (void**)&pTexture3D);
            if (pTexture3D) {
                pTexture3D->GetDesc(static_cast<D3D11_TEXTURE3D_DESC*>(desc));
                pTexture3D->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_UNKNOWN:
        default:
            break;
        }
    }
    return resource;
}

void* DeviceDX11::GetNativeResourceByID(UnityTextureID textureID, void* desc, NativeResourceState state)
{
    ID3D11Resource* resource = nullptr;
    if (m_pUnityGraphicsD3D11 != nullptr) {
        resource = m_pUnityGraphicsD3D11->TextureFromNativeTexture(textureID);
    }
    if (resource && desc) {
        D3D11_RESOURCE_DIMENSION resourceDimension;
        static_cast<ID3D11Resource*>(resource)->GetType(&resourceDimension);
        switch (resourceDimension)
        {
        case D3D11_RESOURCE_DIMENSION_BUFFER:
        {
            ID3D11Buffer* pBuffer = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Buffer, (void**)&pBuffer);
            if (pBuffer) {
                pBuffer->GetDesc(static_cast<D3D11_BUFFER_DESC*>(desc));
                pBuffer->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
        {
            ID3D11Texture1D* pTexture1D = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Texture1D, (void**)&pTexture1D);
            if (pTexture1D) {
                pTexture1D->GetDesc(static_cast<D3D11_TEXTURE1D_DESC*>(desc));
                pTexture1D->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE2D:
        {
            ID3D11Texture2D* pTexture2D = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Texture2D, (void**)&pTexture2D);
            if (pTexture2D) {
                pTexture2D->GetDesc(static_cast<D3D11_TEXTURE2D_DESC*>(desc));
                pTexture2D->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
        {
            ID3D11Texture3D* pTexture3D = nullptr;
            static_cast<ID3D11Resource*>(resource)->QueryInterface(IID_ID3D11Texture3D, (void**)&pTexture3D);
            if (pTexture3D) {
                pTexture3D->GetDesc(static_cast<D3D11_TEXTURE3D_DESC*>(desc));
                pTexture3D->Release();
            }
            break;
        }
        case D3D11_RESOURCE_DIMENSION_UNKNOWN:
        default:
            break;
        }
    }
    return resource;
}