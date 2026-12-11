using System;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
#if ENABLE_AMD_FSR
using AMD;
#endif

public class FSRPass : ScriptableRenderPass
{
    public string texColorName = "_CameraColorTexture";
    public string texDepthName = "_CameraDepthTexture";
    public string texMotionVectorsName = "_MotionVectorTexture";
    public string texOpaqueName = "_CameraOpaqueTexture";

    private int texColorID;
    private int texDepthID;
    private int texMotionVectorsID;
    private int texOpaqueID;

    public FSRPass()
    {

#if ENABLE_AMD_FSR
        fsr = new FSR(instanceID++);
#endif

        texColorID = Shader.PropertyToID(texColorName);
        texDepthID = Shader.PropertyToID(texDepthName);
        texMotionVectorsID = Shader.PropertyToID(texMotionVectorsName);
        texOpaqueID = Shader.PropertyToID(texOpaqueName);
    }

    public void Release()
    {
#if ENABLE_AMD_FSR
        fsr?.Release();

        if (texReactiveOut != null)
        {
            RenderTexture.ReleaseTemporary(texReactiveOut);
            texReactiveOut = null;
        }

        if (texFSROutput != null)
        {
            RenderTexture.ReleaseTemporary(texFSROutput);
            texFSROutput = null;
        }

        fsrOutputHandle?.Release();
        fsrOutputHandle = null;

        fsrPassControl = null;
#endif
    }

    public override void Configure(CommandBuffer cmd, RenderTextureDescriptor cameraTextureDescriptor)
    {
        ConfigureInput(ScriptableRenderPassInput.Motion | ScriptableRenderPassInput.Color | ScriptableRenderPassInput.Depth);
    }

#if ENABLE_AMD_FSR
    private FSR fsr = null;
    private FSRPassControl fsrPassControl = null;
	private bool reset = true;
    private static int instanceID = 0;

    private void Initialize(ref RenderingData renderingData)
    {
        ref var cameraData = ref renderingData.cameraData;
        var camera = cameraData.camera;
        for (UInt32 i = 4; i >= 2; i--)
        {
            bool supported = fsr.Query(i);
            Debug.Log("FSR" + i + ": " + supported);
        }
        reset = true;
        var flags = FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_AUTO_EXPOSURE | FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_DEPTH_INVERTED;
        if (cameraData.isHdrEnabled)
            flags |= FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_HIGH_DYNAMIC_RANGE;
        fsr.Initialize(camera, flags);
    }

    int index = 0;
    Matrix4x4 jitterMat = Matrix4x4.identity;
    private float[] jitterOffset = new float[2];
    public void Setup(FSRPassControl newFSRPassControl, ref RenderingData renderingData)
    {
        if (newFSRPassControl != null)
            fsrPassControl = newFSRPassControl;
        ref var cameraData = ref renderingData.cameraData;
        var camera = cameraData.camera;
        int renderSizeWidth = (int)(cameraData.camera.pixelWidth * cameraData.renderScale);
        int renderSizeHeight = (int)(camera.pixelHeight * cameraData.renderScale);
        fsr.GetProjectionMatrixJitterOffset(index++, renderSizeWidth, camera.pixelWidth, ref jitterOffset);
        jitterMat.m03 = 2.0f * jitterOffset[0] / renderSizeWidth;
        jitterMat.m13 = -2.0f * jitterOffset[1] / renderSizeHeight;
        var viewMat = cameraData.GetViewMatrix();
        var projMat = cameraData.GetProjectionMatrix();
        cameraData.SetViewProjectionAndJitterMatrix(viewMat, projMat, jitterMat);
    }

    private RenderTexture texReactiveOut;
    private int[] lastRenderSize = new int[2] { 0, 0 };
    public void ExecuteForReactiveMask(ScriptableRenderContext context, ref RenderingData renderingData)
    {
        var reactiveMaskParam = fsrPassControl ? fsrPassControl.reactiveMaskParameter : null;
        if (reactiveMaskParam != null && reactiveMaskParam.outputReactiveMask)
        {
            CommandBuffer cmdBuffer = CommandBufferPool.Get();

            cmdBuffer.SetRenderTarget(RenderTargetHandle.CameraTarget.id);
            context.ExecuteCommandBuffer(cmdBuffer);
            context.Submit();
            cmdBuffer.Clear();

            ref var cameraData = ref renderingData.cameraData;
            var camera = cameraData.camera;
            var initParam = fsr.GetInitParam();
            if (initParam.displaySizeWidth != camera.pixelWidth || initParam.displaySizeHeight != camera.pixelHeight)
                Initialize(ref renderingData);

            var texOpaque = Shader.GetGlobalTexture(texOpaqueID);
            var texColor = Shader.GetGlobalTexture(texColorID);
            if (texColor == null || texOpaque == null)
            {
                CommandBufferPool.Release(cmdBuffer);
                return;
            }

            // create uav for reactive
            int renderSizeWidth = (int)(camera.pixelWidth * cameraData.renderScale);
            int renderSizeHeight = (int)(camera.pixelHeight * cameraData.renderScale);
            if (texReactiveOut == null || lastRenderSize[0] != renderSizeWidth || lastRenderSize[1] != renderSizeHeight)
            {
                FSR.CreateUAVRes(renderSizeWidth, renderSizeHeight, RenderTextureFormat.R8, false, ref texReactiveOut);
                lastRenderSize[0] = renderSizeWidth;
                lastRenderSize[1] = renderSizeHeight;
            }

            // gen reactive mask
            var param = new FSR.FSRGenReactiveParam();
            param.colorOpaqueOnly = texOpaque;
            param.colorPreUpscale = texColor;
            param.outReactive = texReactiveOut;
            param.renderSizeWidth = (UInt32)renderSizeWidth;
            param.renderSizeHeight = (UInt32)renderSizeHeight;
            param.scale = reactiveMaskParam != null ? reactiveMaskParam.reactiveMaskScale : .3f;
            param.cutoffThreshold = reactiveMaskParam != null ? reactiveMaskParam.cutoffThreshold : .3f;
            param.binaryValue = reactiveMaskParam != null ? reactiveMaskParam.binaryValue : .3f;
            param.flags = reactiveMaskParam != null ? (UInt32)reactiveMaskParam.reactiveMaskFlags : 0;

            fsr.ExecuteGenReactiveMask(ref param, cmdBuffer);

            context.ExecuteCommandBuffer(cmdBuffer);
            context.Submit();
            CommandBufferPool.Release(cmdBuffer);
        }
    }

    private RTHandle fsrOutputHandle;
    private RenderTexture texFSROutput;
    private int[] lastDisplaySize = new int[2] { 0, 0 };
#endif
    public override void Execute(ScriptableRenderContext context, ref RenderingData renderingData)
    {
#if ENABLE_AMD_FSR
        CommandBuffer cmdBuffer = CommandBufferPool.Get();

        // texColor could still be used as render target, which will cause set resource failed later 
        cmdBuffer.SetRenderTarget(RenderTargetHandle.CameraTarget.id);
        context.ExecuteCommandBuffer(cmdBuffer);
        context.Submit();
        cmdBuffer.Clear();

        ref var cameraData = ref renderingData.cameraData;
        var camera = cameraData.camera;
        var initParam = fsr.GetInitParam();
        if (initParam.displaySizeWidth != camera.pixelWidth || initParam.displaySizeHeight != camera.pixelHeight)
            Initialize(ref renderingData);

        var texColor = Shader.GetGlobalTexture(texColorID) as RenderTexture;
        if ((texFSROutput == null || lastDisplaySize[0] != camera.pixelWidth || lastDisplaySize[1] != camera.pixelHeight) && texColor != null)
        {
            fsrOutputHandle?.Release();
            fsrOutputHandle = null;
            FSR.CreateUAVRes(camera.pixelWidth, camera.pixelHeight, cameraData.isHdrEnabled ? RenderTextureFormat.ARGBHalf : RenderTextureFormat.ARGB32, texColor.sRGB, ref texFSROutput);
            lastDisplaySize[0] = camera.pixelWidth;
            lastDisplaySize[1] = camera.pixelHeight;
            fsrOutputHandle = RTHandles.Alloc(texFSROutput, "fsrOutput");
        }
        var texDepth = Shader.GetGlobalTexture(texDepthID);
        var texMV = Shader.GetGlobalTexture(texMotionVectorsID);
        var texOpaque = Shader.GetGlobalTexture(texOpaqueID);
        if (texColor == null || texDepth == null || texMV == null || texOpaque == null)
        {
            CommandBufferPool.Release(cmdBuffer);
            return;
        }

        var reactiveMaskParam = fsrPassControl ? fsrPassControl.reactiveMaskParameter : null;
        int renderSizeWidth = (int)(camera.pixelWidth * cameraData.renderScale);
        int renderSizeHeight = (int)(camera.pixelHeight * cameraData.renderScale);
        RenderTexture reactive, transparencyAndComposition;
        if (reactiveMaskParam != null && reactiveMaskParam.outputReactiveMask)
        {
            reactive = texReactiveOut;
            transparencyAndComposition = null;
        }
        else
        {
            reactive = reactiveMaskParam != null ? reactiveMaskParam.optReactiveMaskTex : null;
            transparencyAndComposition = reactiveMaskParam != null ? reactiveMaskParam.optTransparencyAndCompositionTex : null;
        }

        var param = new FSR.FSRExecuteParam();
        param.color = texColor;
        param.depth = texDepth;
        param.motionVectors = texMV;
        param.reactive = reactive;
        param.transparencyAndComposition = transparencyAndComposition;
        param.output = texFSROutput;
        param.jitterOffsetX = jitterOffset[0];
        param.jitterOffsetY = -jitterOffset[1];
        param.motionVectorScaleX = -1 * renderSizeWidth;
        param.motionVectorScaleY = -1 * renderSizeHeight;
        param.renderSizeWidth = (UInt32)renderSizeWidth;
        param.renderSizeHeight = (UInt32)renderSizeHeight;
        param.enableSharpening = fsrPassControl ? fsrPassControl.enableSharpening : true;
        param.sharpness = fsrPassControl ? fsrPassControl.sharpness : .3f;
        param.frameTimeDelta = Time.deltaTime * 1000;
        param.preExposure = 1.0f ;
        param.reset = reset;
        param.cameraNear = camera.nearClipPlane;
        param.cameraFar = camera.farClipPlane;
        param.cameraFOV = camera.fieldOfView * Mathf.Deg2Rad;
        param.flags = 0;

        reset = false;

        fsr.Execute(param, cmdBuffer);

        context.ExecuteCommandBuffer(cmdBuffer);
        context.Submit();
        CommandBufferPool.Release(cmdBuffer);

        renderingData.cameraData.fsrOutput = fsrOutputHandle;
#endif
    }
}
