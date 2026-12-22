using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
#if ENABLE_AMD_FSR
using AMD;
#endif

public class FSRFeature : ScriptableRendererFeature
{
    FSRPass fsrPass;

    static bool isSupported = false;
    public static bool IsSupported()
    {
        return isSupported;
    }

#if ENABLE_AMD_FSR
    FSRQualityMode lastQualityMode = FSRQualityMode.Max;
#endif
    public override void AddRenderPasses(ScriptableRenderer renderer, ref RenderingData renderingData)
    {
#if ENABLE_AMD_FSR
        if (!isSupported)
            return;

        UniversalCameraData cameraData = renderingData.frameData.Get<UniversalCameraData>();
        if (cameraData.upscalingFilter != ImageUpscalingFilter.AMD_FSR)
            return;

        // As with URP's own temporal anti-aliasing: game cameras only, and no XR, camera stack or hardware dynamic
        // resolution. FSR changes the camera colour to the display size, which those don't allow for.
        var camera = cameraData.camera;
        var uaCameraData = camera.GetUniversalAdditionalCameraData();
        bool isStacked = cameraData.renderType == CameraRenderType.Overlay || uaCameraData.cameraStack.Count > 0;
        if (cameraData.cameraType != CameraType.Game || cameraData.xr.enabled || isStacked || camera.allowDynamicResolution)
            return;

        var fsrPassControl = camera.GetComponent<FSRPassControl>();
        if (fsrPassControl != null && lastQualityMode != fsrPassControl.fsrQualityMode)
        {
            lastQualityMode = fsrPassControl.fsrQualityMode;
        }
        if (lastQualityMode >= FSRQualityMode.NativeAA && lastQualityMode <= FSRQualityMode.UltraPerformance)
        {
            ref var currentModeData = ref FSRPassControl.qualityModeData[(int)lastQualityMode];
            uaCameraData.renderPostProcessing = true;
            camera.allowMSAA = false;
            uaCameraData.antialiasing = AntialiasingMode.None;
            var urpAsset = UniversalRenderPipeline.asset;
            if (urpAsset != null)
                urpAsset.renderScale = currentModeData.renderScale;
        }

        // FSR takes the place of URP's temporal anti-aliasing in this frame too. URP's mip bias already follows the
        // render scale.
        cameraData.antialiasing = AntialiasingMode.None;

        fsrPass.Setup(fsrPassControl, cameraData);
        renderer.EnqueuePass(fsrPass);
#endif
    }

    public override void Create()
    {
#if ENABLE_AMD_FSR
        isSupported = FSR.IsSupported();
#endif
        if (isSupported && fsrPass == null)
        {
            // Before post-processing, where URP runs its own temporal upscaler (STP), so post-processing works on the
            // upscaled image.
            fsrPass = new FSRPass
            {
                renderPassEvent = RenderPassEvent.BeforeRenderingPostProcessing
            };
        }
    }

    protected override void Dispose(bool disposing)
    {
        fsrPass?.Release();
        fsrPass = null;

        base.Dispose(disposing);
    }
}
