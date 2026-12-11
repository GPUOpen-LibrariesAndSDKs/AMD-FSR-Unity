using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
#if ENABLE_AMD_FSR
using AMD;
#endif

public class FSRFeature : ScriptableRendererFeature
{
    FSRPass fsrPass;
    FSRGenerateReactiveMaskPass fsrGenReactiveMaskPass;
    UniversalRenderPipelineAsset urpAsset;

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
        if (isSupported)
        {
            ref var cameraData = ref renderingData.cameraData;
            cameraData.upscalingFilter = ImageUpscalingFilter.AMD_FSR;
            var camera = renderingData.cameraData.camera;
            var fsrPassControl = camera.GetComponent<FSRPassControl>();
            if (fsrPassControl != null && lastQualityMode != fsrPassControl.fsrQualityMode)
            {
                lastQualityMode = fsrPassControl.fsrQualityMode;
            }
            if (lastQualityMode >= FSRQualityMode.NativeAA && lastQualityMode <= FSRQualityMode.UltraPerformance)
            {
                var uaCameraData = camera.GetUniversalAdditionalCameraData();
                if (uaCameraData == null)
                    Debug.LogError("No UniversalAdditionalCameraData found");

                ref var currentModeData = ref FSRPassControl.qualityModeData[(int)lastQualityMode];
                Shader.EnableKeyword("_AMD_FSR2");
                uaCameraData.renderPostProcessing = true;
                camera.allowMSAA = false;
                uaCameraData.antialiasing = AntialiasingMode.None;
                urpAsset.renderScale = currentModeData.renderScale;
                Shader.SetGlobalFloat("amd_fsr2_mipmap_bias", currentModeData.mipmapBias);

            }
            fsrPass.Setup(fsrPassControl, ref renderingData);
            renderer.EnqueuePass(fsrGenReactiveMaskPass);
            renderer.EnqueuePass(fsrPass);
        }
#endif
    }

    public override void Create()
    {
        urpAsset = GraphicsSettings.currentRenderPipeline as UniversalRenderPipelineAsset;
        if (urpAsset == null)
            Debug.LogError("no UniversalRenderPipelineAsset used in current pipeline");

#if ENABLE_AMD_FSR
        isSupported = FSR.IsSupported();
#endif
        if (isSupported)
        {
            if (fsrPass == null)
            {
                fsrPass = new FSRPass
                {
                    renderPassEvent = RenderPassEvent.AfterRenderingPostProcessing
                };
            }

            if (fsrGenReactiveMaskPass == null)
            {
                fsrGenReactiveMaskPass = new FSRGenerateReactiveMaskPass { FSRPass = fsrPass, renderPassEvent = RenderPassEvent.BeforeRenderingPostProcessing };
            }
        }
    }

    protected override void Dispose(bool disposing)
    {
        fsrPass?.Release();

        fsrPass = null;
        fsrGenReactiveMaskPass = null;
        urpAsset = null;

        base.Dispose(disposing);
    }
}
