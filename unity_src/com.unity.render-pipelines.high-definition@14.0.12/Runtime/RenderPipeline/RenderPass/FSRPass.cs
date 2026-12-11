using System;
using System.Collections.Generic;
using UnityEngine.Experimental.Rendering;
using UnityEngine.Experimental.Rendering.RenderGraphModule;
#if ENABLE_AMD_FSR
using AMD;
#endif

namespace UnityEngine.Rendering.HighDefinition
{
    public class FSRPass
    {
        #region Render Graph Helper
        internal struct ViewResourceHandles
        {
            public TextureHandle source;
            public TextureHandle output;
            public TextureHandle depth;
            public TextureHandle motionVectors;
            public void WriteResources(RenderGraphBuilder builder)
            {
                source = builder.WriteTexture(source);
                output = builder.WriteTexture(output);
                depth = builder.WriteTexture(depth);
                motionVectors = builder.WriteTexture(motionVectors);
            }
        }

        internal struct CameraResourcesHandles
        {
            internal ViewResourceHandles resources;
        }

        internal static ViewResources GetViewResources(in ViewResourceHandles handles)
        {
            var resources = new ViewResources
            {
                source = (Texture)handles.source,
                output = (Texture)handles.output,
                depth = (Texture)handles.depth,
                motionVectors = (Texture)handles.motionVectors
            };

            return resources;
        }

        internal static CameraResourcesHandles CreateCameraResources(HDCamera hdCamera, RenderGraph renderGraph, RenderGraphBuilder builder, in ViewResourceHandles resources)
        {
            var camResources = new CameraResourcesHandles();
            camResources.resources = resources;
            return camResources;
        }

        internal static CameraResources GetCameraResources(in CameraResourcesHandles handles)
        {
            var camResources = new CameraResources
            {
                resources = GetViewResources(handles.resources),
            };

            return camResources;
        }
        #endregion

        #region public members, general engine code
        internal struct Parameters
        {
            public float preExposure;
            public HDCamera hdCamera;
            public GlobalDynamicResolutionSettings drsSettings;
        }

        internal struct ViewResources
        {
            public Texture source;
            public Texture output;
            public Texture depth;
            public Texture motionVectors;
        }

        internal struct CameraResources
        {
            internal ViewResources resources;
        }

        static internal FSRPass m_FSRPass = null;

        internal static bool SetupFeature()
        {
#if ENABLE_AMD_FSR
            return FSR.IsSupported();
#else
            return false;
#endif
        }

        internal static FSRPass Instance()
        {
#if ENABLE_AMD_FSR
            if (m_FSRPass == null && FSRPass.SetupFeature())
            {
                m_FSRPass = new FSRPass();
            }
#endif
            return m_FSRPass;
        }

        internal static void Destroy()
        {
#if ENABLE_AMD_FSR
            if (m_FSRPass != null)
            {
                m_FSRPass.Release();
                m_FSRPass = null;
            }
#endif
        }
        #endregion

#if ENABLE_AMD_FSR
        #region private members, AMD FSR specific code
        public class FSRContext
        {
            public FSR fsr = null;
            public FSRPassControl fsrPassControl = null;

            public RenderTexture texOpaque;
            public int[] lastOpaqueSize = new int[2] { 0, 0 };

            public RenderTexture texReactiveOut;
            public int[] lastReactiveSize = new int[2] { 0, 0 };

            public bool reset = true;

            public static int instanceID = 0;
            internal FSRContext()
            {
                fsr = new FSR(instanceID++);
            }
            internal void Initialize(HDCamera hdCamera)
            {
                for (UInt32 i = 4; i >= 2; i--)
                {
                    bool supported = fsr.Query(i);
                    Debug.Log("FSR" + i + ": " + supported);
                }
                reset = true;
                fsr.Initialize(hdCamera.camera, FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_AUTO_EXPOSURE | FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_DEPTH_INVERTED | FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_HIGH_DYNAMIC_RANGE);
            }
            internal void Release()
            {
                fsr?.Release();

                if (texReactiveOut != null)
                {
                    RenderTexture.ReleaseTemporary(texReactiveOut);
                    texReactiveOut = null;
                }

                if (texOpaque != null)
                {
                    RenderTexture.ReleaseTemporary(texOpaque);
                    texOpaque = null;
                }

                fsrPassControl = null;
            }
        };

        private Dictionary<int, FSRContext> m_FSRContexts = new Dictionary<int, FSRContext>();

        private FSRPass()
        {

        }

        private void Release()
        {
            foreach (var v in m_FSRContexts)
            {
                v.Value.Release();
            }
            m_FSRContexts.Clear();
        }

        internal void BeginFrame(HDCamera hdCamera)
        {
            int cameraID = hdCamera.camera.GetInstanceID();
            FSRContext context = null;
            if (!m_FSRContexts.TryGetValue(cameraID, out context))
            {
                context = new FSRContext();
                m_FSRContexts.Add(cameraID, context);
            }
        }

        internal void SetupDRSScaling(bool enableAutomaticSettings, Camera camera, HDAdditionalCameraData hdCam, XRPass xrPass, ref GlobalDynamicResolutionSettings dynamicResolutionSettings)
        {
            var nowQualityMode = (FSRQualityMode)(hdCam.fsrQualityMode);
            var fsrPassControl = camera.GetComponent<AMD.FSRPassControl>();
            if (fsrPassControl != null)
            {
                nowQualityMode = fsrPassControl.fsrQualityMode;
            }
            ref var currentModeData = ref FSRPassControl.qualityModeData[(int)nowQualityMode];

            // dynamic resolution settings
            dynamicResolutionSettings.enabled = true;
            dynamicResolutionSettings.useMipBias = true;
            dynamicResolutionSettings.dynResType = DynamicResolutionType.Hardware;
            if (enableAutomaticSettings)
            {
                dynamicResolutionSettings.forceResolution = true;
                dynamicResolutionSettings.forcedPercentage = currentModeData.renderScale * 100.0f;
            }
        }

        internal void CopyOpaqueTexture(HDCamera hdCamera, Texture opaqueTexture, CommandBuffer cmdBuffer)
        {
            int cameraID = hdCamera.camera.GetInstanceID();
            FSRContext context = null;
            if (!m_FSRContexts.TryGetValue(cameraID, out context))
                return;

            var fsrPassControl = hdCamera.camera.GetComponent<FSRPassControl>();
            if (fsrPassControl != null)
            {
                context.fsrPassControl = fsrPassControl;
            }
            var reactiveMaskParam = context.fsrPassControl ? context.fsrPassControl.reactiveMaskParameter : null;
            if (reactiveMaskParam != null && reactiveMaskParam.outputReactiveMask)
            {
                var opaque = opaqueTexture as RenderTexture;

                // create uav for opaque
                if (context.texOpaque == null || context.lastOpaqueSize[0] != hdCamera.actualWidth || context.lastOpaqueSize[1] != hdCamera.actualHeight)
                {
                    FSR.CreateUAVRes((int)hdCamera.actualWidth, (int)hdCamera.actualHeight, opaque.format, opaque.sRGB, ref context.texOpaque);
                    context.lastOpaqueSize[0] = (int)hdCamera.actualWidth;
                    context.lastOpaqueSize[1] = (int)hdCamera.actualHeight;
                }

                cmdBuffer.CopyTexture(opaque, 0, 0, 0, 0, context.lastOpaqueSize[0], context.lastOpaqueSize[1], context.texOpaque, 0, 0, 0, 0);
            }
        }

        internal void GenReactiveMask(Parameters parameters, CameraResources resources, CommandBuffer cmdBuffer)
        {
            var hdCamera = parameters.hdCamera;
            int cameraID = hdCamera.camera.GetInstanceID();
            FSRContext context = null;
            if (!m_FSRContexts.TryGetValue(cameraID, out context))
                return;

            var fsrPassControl = hdCamera.camera.GetComponent<FSRPassControl>();
            if (fsrPassControl != null)
            {
                context.fsrPassControl = fsrPassControl;
            }
            var reactiveMaskParam = context.fsrPassControl ? context.fsrPassControl.reactiveMaskParameter : null;
            if (reactiveMaskParam != null && reactiveMaskParam.outputReactiveMask)
            {
                var initParam = context.fsr.GetInitParam();
                if (initParam.displaySizeWidth != hdCamera.camera.pixelWidth || initParam.displaySizeHeight != hdCamera.camera.pixelHeight)
                    context.Initialize(hdCamera);

                if (resources.resources.source == null || context.texOpaque == null)
                    return;

                // create uav for reactive
                if (context.texReactiveOut == null || context.lastReactiveSize[0] != hdCamera.actualWidth || context.lastReactiveSize[1] != hdCamera.actualHeight)
                {
                    FSR.CreateUAVRes((int)hdCamera.actualWidth, (int)hdCamera.actualHeight, RenderTextureFormat.R8, false, ref context.texReactiveOut);
                    context.lastReactiveSize[0] = (int)hdCamera.actualWidth;
                    context.lastReactiveSize[1] = (int)hdCamera.actualHeight;
                }

                var param = new FSR.FSRGenReactiveParam();
                param.colorOpaqueOnly = context.texOpaque;
                param.colorPreUpscale = resources.resources.source;
                param.outReactive = context.texReactiveOut;
                param.renderSizeWidth = (UInt32)hdCamera.actualWidth;
                param.renderSizeHeight = (UInt32)hdCamera.actualHeight;
                param.scale = reactiveMaskParam != null ? reactiveMaskParam.reactiveMaskScale : .3f;
                param.cutoffThreshold = reactiveMaskParam != null ? reactiveMaskParam.cutoffThreshold : .3f;
                param.binaryValue = reactiveMaskParam != null ? reactiveMaskParam.binaryValue : .3f;
                param.flags = reactiveMaskParam != null ? (UInt32)reactiveMaskParam.reactiveMaskFlags : 0;

                context.fsr.ExecuteGenReactiveMask(ref param, cmdBuffer);
            }
        }

        internal void Render(Parameters parameters, CameraResources resources, CommandBuffer cmdBuffer)
        {
            var hdCamera = parameters.hdCamera;
            int cameraID = hdCamera.camera.GetInstanceID();
            FSRContext context = null;
            if (!m_FSRContexts.TryGetValue(cameraID, out context))
                return;

            var initParam = context.fsr.GetInitParam();
            if (initParam.displaySizeWidth != hdCamera.camera.pixelWidth || initParam.displaySizeHeight != hdCamera.camera.pixelHeight)
                context.Initialize(hdCamera);

            if (resources.resources.source == null || resources.resources.depth == null || resources.resources.motionVectors == null)
                return;

            var fsrPassControl = hdCamera.camera.GetComponent<FSRPassControl>();
            if (fsrPassControl != null)
            {
                context.fsrPassControl = fsrPassControl;
            }
            var reactiveMaskParam = context.fsrPassControl ? context.fsrPassControl.reactiveMaskParameter : null;
            RenderTexture reactive, transparencyAndComposition;
            if (reactiveMaskParam != null && reactiveMaskParam.outputReactiveMask)
            {
                reactive = context.texReactiveOut;
                transparencyAndComposition = null;
            }
            else
            {
                reactive = reactiveMaskParam != null ? reactiveMaskParam.optReactiveMaskTex : null;
                transparencyAndComposition = reactiveMaskParam != null ? reactiveMaskParam.optTransparencyAndCompositionTex : null;
            }

            var param = new FSR.FSRExecuteParam();
            param.color = resources.resources.source;
            param.depth = resources.resources.depth;
            param.motionVectors = resources.resources.motionVectors;
            param.reactive = reactive;
            param.transparencyAndComposition = transparencyAndComposition;
            param.output = resources.resources.output;
            param.jitterOffsetX = -hdCamera.taaJitter.x;
            param.jitterOffsetY = -hdCamera.taaJitter.y;
            param.motionVectorScaleX = -1 * hdCamera.actualWidth;
            param.motionVectorScaleY = -1 * hdCamera.actualHeight;
            param.renderSizeWidth = (UInt32)hdCamera.actualWidth;
            param.renderSizeHeight = (UInt32)hdCamera.actualHeight;
            param.enableSharpening = context.fsrPassControl ? context.fsrPassControl.enableSharpening : true;
            param.sharpness = context.fsrPassControl ? context.fsrPassControl.sharpness : .3f;
            param.frameTimeDelta = Time.deltaTime * 1000;
            param.preExposure = parameters.preExposure;
            param.reset = context.reset;
            param.cameraNear = hdCamera.camera.nearClipPlane;
            param.cameraFar = hdCamera.camera.farClipPlane;
            param.cameraFOV = hdCamera.camera.fieldOfView * Mathf.Deg2Rad;
            param.flags = 0;

            context.reset = false;
            context.fsr.Execute(param, cmdBuffer);
        }
        #endregion
#endif
    }
}