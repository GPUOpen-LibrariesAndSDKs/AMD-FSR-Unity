using System;
using UnityEngine;
using UnityEngine.Experimental.Rendering;
using UnityEngine.Rendering;
using UnityEngine.Rendering.RenderGraphModule;
using UnityEngine.Rendering.Universal;
#if ENABLE_AMD_FSR
using AMD;
#endif

public class FSRPass : ScriptableRenderPass
{
    const string k_OutputName = "_FSROutput";
    const string k_ReactiveMaskName = "_FSRReactiveMask";

    public FSRPass()
    {
#if ENABLE_AMD_FSR
        fsr = new FSR(instanceID++);
#endif
        profilingSampler = new ProfilingSampler("AMD FSR");

        // FSR reads the camera colour as a texture, so the camera can't render straight to the screen.
        requiresIntermediateTexture = true;
    }

    public void Release()
    {
#if ENABLE_AMD_FSR
        fsr?.Release();
        fsrPassControl = null;
#endif
    }

#if ENABLE_AMD_FSR
    private FSR fsr = null;
    private FSRPassControl fsrPassControl = null;
    private bool reset = true;
    private static int instanceID = 0;

    private uint initDisplayWidth;
    private uint initDisplayHeight;
    private bool initHdr;

    private void Initialize(uint displayWidth, uint displayHeight, bool hdr)
    {
        for (UInt32 i = 4; i >= 2; i--)
        {
            bool supported = fsr.Query(i);
            Debug.Log("FSR" + i + ": " + supported);
        }
        reset = true;
        var flags = FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_AUTO_EXPOSURE | FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_DEPTH_INVERTED;
        if (hdr)
            flags |= FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_HIGH_DYNAMIC_RANGE;
        fsr.Initialize(displayWidth, displayHeight, flags);
        initDisplayWidth = displayWidth;
        initDisplayHeight = displayHeight;
        initHdr = hdr;
    }

    int index = 0;
    Matrix4x4 jitterMat = Matrix4x4.identity;
    private float[] jitterOffset = new float[2];
    public void Setup(FSRPassControl newFSRPassControl, UniversalCameraData cameraData)
    {
        if (newFSRPassControl != null)
            fsrPassControl = newFSRPassControl;

        // The opaque colour is only needed to generate the reactive mask.
        var reactiveMaskParam = fsrPassControl ? fsrPassControl.reactiveMaskParameter : null;
        var input = ScriptableRenderPassInput.Motion | ScriptableRenderPassInput.Depth;
        if (reactiveMaskParam != null && reactiveMaskParam.outputReactiveMask)
            input |= ScriptableRenderPassInput.Color;
        ConfigureInput(input);

        int renderSizeWidth = cameraData.cameraTargetDescriptor.width;
        int renderSizeHeight = cameraData.cameraTargetDescriptor.height;
        fsr.GetProjectionMatrixJitterOffset(index++, renderSizeWidth, cameraData.pixelWidth, ref jitterOffset);
        jitterMat.m03 = 2.0f * jitterOffset[0] / renderSizeWidth;
        jitterMat.m13 = -2.0f * jitterOffset[1] / renderSizeHeight;
        var viewMat = cameraData.GetViewMatrix();
        var projMat = cameraData.GetProjectionMatrixNoJitter();
        cameraData.SetViewProjectionAndJitterMatrix(viewMat, projMat, jitterMat);
    }

    private class PassData
    {
        internal FSR fsr;
        internal TextureHandle color;
        internal TextureHandle depth;
        internal TextureHandle motionVectors;
        internal TextureHandle opaque;
        internal TextureHandle reactiveMask;
        internal TextureHandle output;
        internal bool generateReactiveMask;
        internal RenderTexture reactive;
        internal RenderTexture transparencyAndComposition;
        internal FSR.FSRGenReactiveParam genReactiveParam;
        internal FSR.FSRExecuteParam executeParam;
    }
#endif

    public override void RecordRenderGraph(RenderGraph renderGraph, ContextContainer frameData)
    {
#if ENABLE_AMD_FSR
        UniversalResourceData resourceData = frameData.Get<UniversalResourceData>();
        UniversalCameraData cameraData = frameData.Get<UniversalCameraData>();
        if (resourceData.isActiveTargetBackBuffer)
            return;

        TextureHandle color = resourceData.cameraColor;
        TextureHandle depth = resourceData.cameraDepthTexture;
        TextureHandle motionVectors = resourceData.motionVectorColor;
        if (!color.IsValid() || !depth.IsValid() || !motionVectors.IsValid())
            return;

        var camera = cameraData.camera;
        uint displayWidth = (uint)cameraData.pixelWidth;
        uint displayHeight = (uint)cameraData.pixelHeight;
        if (initDisplayWidth != displayWidth || initDisplayHeight != displayHeight || initHdr != cameraData.isHdrEnabled)
            Initialize(displayWidth, displayHeight, cameraData.isHdrEnabled);

        // The upscaled image, at the display size. FSR writes it from a compute shader, so it can't be sRGB (as with STP).
        var colorDesc = renderGraph.GetTextureDesc(color);
        int renderSizeWidth = colorDesc.width;
        int renderSizeHeight = colorDesc.height;
        var outputDesc = PostProcessUtils.GetCompatibleDescriptor(colorDesc, (int)displayWidth, (int)displayHeight, GraphicsFormatUtility.GetLinearFormat(colorDesc.format));
        outputDesc.enableRandomWrite = true;
        TextureHandle output = PostProcessUtils.CreateCompatibleTexture(renderGraph, outputDesc, k_OutputName, false, FilterMode.Bilinear);

        var reactiveMaskParam = fsrPassControl ? fsrPassControl.reactiveMaskParameter : null;
        bool generateReactiveMask = reactiveMaskParam != null && reactiveMaskParam.outputReactiveMask && resourceData.cameraOpaqueTexture.IsValid();
        TextureHandle reactiveMask = TextureHandle.nullHandle;
        if (generateReactiveMask)
        {
            var reactiveMaskDesc = PostProcessUtils.GetCompatibleDescriptor(colorDesc, renderSizeWidth, renderSizeHeight, GraphicsFormat.R8_UNorm);
            reactiveMaskDesc.enableRandomWrite = true;
            reactiveMask = PostProcessUtils.CreateCompatibleTexture(renderGraph, reactiveMaskDesc, k_ReactiveMaskName, false, FilterMode.Bilinear);
        }

        using (var builder = renderGraph.AddUnsafePass<PassData>("AMD FSR", out var passData, profilingSampler))
        {
            passData.fsr = fsr;
            passData.color = color;
            passData.depth = depth;
            passData.motionVectors = motionVectors;
            passData.output = output;
            passData.generateReactiveMask = generateReactiveMask;
            builder.UseTexture(color);
            builder.UseTexture(depth);
            builder.UseTexture(motionVectors);
            builder.UseTexture(output, AccessFlags.WriteAll);

            if (generateReactiveMask)
            {
                passData.opaque = resourceData.cameraOpaqueTexture;
                passData.reactiveMask = reactiveMask;
                builder.UseTexture(passData.opaque);
                builder.UseTexture(reactiveMask, AccessFlags.WriteAll);

                var genReactiveParam = new FSR.FSRGenReactiveParam();
                genReactiveParam.renderSizeWidth = (UInt32)renderSizeWidth;
                genReactiveParam.renderSizeHeight = (UInt32)renderSizeHeight;
                genReactiveParam.scale = reactiveMaskParam.reactiveMaskScale;
                genReactiveParam.cutoffThreshold = reactiveMaskParam.cutoffThreshold;
                genReactiveParam.binaryValue = reactiveMaskParam.binaryValue;
                genReactiveParam.flags = (UInt32)reactiveMaskParam.reactiveMaskFlags;
                passData.genReactiveParam = genReactiveParam;
            }
            else
            {
                passData.reactive = reactiveMaskParam != null ? reactiveMaskParam.optReactiveMaskTex : null;
                passData.transparencyAndComposition = reactiveMaskParam != null ? reactiveMaskParam.optTransparencyAndCompositionTex : null;
            }

            var param = new FSR.FSRExecuteParam();
            param.jitterOffsetX = jitterOffset[0];
            param.jitterOffsetY = -jitterOffset[1];
            param.motionVectorScaleX = -1 * renderSizeWidth;
            param.motionVectorScaleY = -1 * renderSizeHeight;
            param.renderSizeWidth = (UInt32)renderSizeWidth;
            param.renderSizeHeight = (UInt32)renderSizeHeight;
            param.enableSharpening = fsrPassControl ? fsrPassControl.enableSharpening : true;
            param.sharpness = fsrPassControl ? fsrPassControl.sharpness : .3f;
            param.frameTimeDelta = Time.deltaTime * 1000;
            param.preExposure = 1.0f;
            param.reset = reset || cameraData.resetHistory;
            param.cameraNear = camera.nearClipPlane;
            param.cameraFar = camera.farClipPlane;
            param.cameraFOV = camera.fieldOfView * Mathf.Deg2Rad;
            param.flags = 0;
            passData.executeParam = param;

            builder.AllowPassCulling(false);
            builder.SetRenderFunc(static (PassData data, UnsafeGraphContext context) =>
            {
                CommandBuffer cmd = CommandBufferHelpers.GetNativeCommandBuffer(context.cmd);
                RenderTexture color = ((RTHandle)data.color).rt;

                var param = data.executeParam;
                if (data.generateReactiveMask)
                {
                    var genReactiveParam = data.genReactiveParam;
                    genReactiveParam.colorOpaqueOnly = ((RTHandle)data.opaque).rt;
                    genReactiveParam.colorPreUpscale = color;
                    genReactiveParam.outReactive = ((RTHandle)data.reactiveMask).rt;
                    data.fsr.ExecuteGenReactiveMask(ref genReactiveParam, cmd);
                    param.reactive = genReactiveParam.outReactive;
                }
                else
                {
                    param.reactive = data.reactive;
                    param.transparencyAndComposition = data.transparencyAndComposition;
                }
                param.color = color;
                param.depth = ((RTHandle)data.depth).rt;
                param.motionVectors = ((RTHandle)data.motionVectors).rt;
                param.output = ((RTHandle)data.output).rt;
                data.fsr.Execute(param, cmd);
            });
        }

        reset = false;

        // Post-processing goes on at the display size, as after URP's STP.
        UpscalerPostProcessPass.UpdateCameraResolution(renderGraph, cameraData, new Vector2Int((int)displayWidth, (int)displayHeight));
        resourceData.cameraColor = output;
#endif
    }
}
