#pragma once

#include <array>
#include <vector>

#include "IUnityInterface.h"
#include "FidelityFX/host/ffx_fsr3.h"


enum TextureName
{
    INVALID = 0,
    COLOR = 1,
    DEPTH,
    MOTION_VECTORS,
    EXPOSURE,
    REACTIVE,
    TRANSPARENT_AND_COMPOSITION,
    OUTPUT,
    COLOR_OPAQUE_ONLY,
    COLOR_PRE_UPSCALE,
    MAX
};

struct InitParam
{
    uint32_t flags;
    uint32_t displaySizeWidth;
    uint32_t displaySizeHeight;
};

struct GenReactiveParam
{
    void* colorOpaqueOnly;
    void* colorPreUpscale;
    void* outReactive;
    uint32_t renderSizeWidth;
    uint32_t renderSizeHeight;
    float scale;
    float cutoffThreshold;
    float binaryValue;
    uint32_t flags;
};

struct DispatchParam
{
    void* color;
    void* depth;
    void* motionVectors;
    void* exposure;
    void* reactive;
    void* transparencyAndComposition;
    void* output;
    float jitterOffsetX;
    float jitterOffsetY;
    float motionVectorScaleX;
    float motionVectorScaleY;
    uint32_t renderSizeWidth;
    uint32_t renderSizeHeight;
    bool enableSharpening;
    float sharpness;
    float frameTimeDelta;
    float preExposure;
    bool reset;
    float cameraNear;
    float cameraFar;
    float cameraFovAngleVertical;
    uint32_t flags;
};

class FSR3
{
public:
    static FSR3& GetInstance(uint32_t id);

    ~FSR3() { Destroy(); }
    static uint64_t Query(uint32_t fsrVersion);
    FfxErrorCode Init(const InitParam& initParam);
    void Destroy();
    static std::array<float, 2> GetJitterOffset(int32_t index, int32_t renderWidth, int32_t displayWidth);
    FfxErrorCode GenerateReactiveMask(const GenReactiveParam& genReactiveParam);
    FfxErrorCode Dispatch(const DispatchParam& dispatchParam);
    void SetTextureID(TextureName textureName, UnityTextureID textureID);

private:
    FfxFsr3Context m_Context;
    bool m_ContextCreated = false;
    std::vector<char> m_ScratchBuffer = {};
    uint64_t m_FenceValue = 0;

    std::array<uint32_t, TextureName::MAX> m_TextureIDs = {};
};