using System;
using System.Runtime.InteropServices;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Experimental.Rendering;

namespace AMD
{
    public class FSR
    {
        public struct FSRGenReactiveParam
        {
            [System.Flags]
            public enum FlagBits
            {
                FFX_FSR_AUTOREACTIVEFLAGS_APPLY_TONEMAP = (1 << 0),
                FFX_FSR_AUTOREACTIVEFLAGS_APPLY_INVERSETONEMAP = (1 << 1),
                FFX_FSR_AUTOREACTIVEFLAGS_APPLY_THRESHOLD = (1 << 2),
                FFX_FSR_AUTOREACTIVEFLAGS_USE_COMPONENTS_MAX = (1 << 3)
            }
            public Texture colorOpaqueOnly;
            public Texture colorPreUpscale;
            public Texture outReactive;
            public UInt32 renderSizeWidth;
            public UInt32 renderSizeHeight;
            public float scale;
            public float cutoffThreshold;
            public float binaryValue;
            public UInt32 flags;
        }

        public struct FSRExecuteParam
        {
            [System.Flags]
            public enum FlagBits
            {
                FFX_FSR_FLAG_DRAW_DEBUG_VIEW = (1 << 0),
                FFX_FSR_FLAG_NON_LINEAR_COLOR_SRGB = (1 << 1),
                FFX_FSR_FLAG_NON_LINEAR_COLOR_PQ = (1 << 2)
            }
            public Texture color;
            public Texture depth;
            public Texture motionVectors;
            public Texture exposure;
            public Texture reactive;
            public Texture transparencyAndComposition;
            public Texture output;
            public float jitterOffsetX;
            public float jitterOffsetY;
            public float motionVectorScaleX;
            public float motionVectorScaleY;
            public UInt32 renderSizeWidth;
            public UInt32 renderSizeHeight;
            public bool enableSharpening;
            public float sharpness;
            public float frameTimeDelta;
            public float preExposure;
            public bool reset;
            public float cameraNear;
            public float cameraFar;
            public float cameraFOV;
            public UInt32 flags;
        }

        private enum TextureName
        {
            INVALID = 0,
            FSR_COLOR = 1,
            FSR_DEPTH,
            FSR_MOTION_VECTORS,
            FSR_EXPOSURE,
            FSR_REACTIVE,
            FSR_TRANSPARENT_AND_COMPOSITION,
            FSR_OUTPUT,
            FSR_COLOR_OPAQUE_ONLY,
            FSR_COLOR_PRE_UPSCALE,
            MAX
        }
        [System.Flags]
        private enum PassEvent
        {
            INVALID = 0,
            INITIALIZE = 1,
            DISPATCH,
            REACTIVEMASK,
            DESTROY,
            MAX
        };

        public struct FSRInitParam
        {
            [System.Flags]
            public enum FlagBits
            {
                FFX_FSR_ENABLE_HIGH_DYNAMIC_RANGE = (1 << 0),
                FFX_FSR_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS = (1 << 1),
                FFX_FSR_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION = (1 << 2),
                FFX_FSR_ENABLE_DEPTH_INVERTED = (1 << 3),
                FFX_FSR_ENABLE_DEPTH_INFINITE = (1 << 4),
                FFX_FSR_ENABLE_AUTO_EXPOSURE = (1 << 5),
                FFX_FSR_ENABLE_DYNAMIC_RESOLUTION = (1 << 6),
                FFX_FSR_ENABLE_DEBUG_CHECKING = (1 << 7),
                FFX_FSR_ENABLE_NON_LINEAR_COLORSPACE = (1 << 8)
            }
            public UInt32 flags;
            public UInt32 displaySizeWidth;
            public UInt32 displaySizeHeight;
        }
        private FSRInitParam m_InitParam = new()
        {
            flags = 0,
            displaySizeWidth = 0,
            displaySizeHeight = 0
        };
        private int m_InstanceID;

#if !FSR_ADAPTER
#if UNITY_EDITOR
        const String fsrUnityPluginName = "fsrapi_unity_plugind";
#else
        const String fsrUnityPluginName = "fsrapi_unity_plugin";
#endif

        [DllImport(fsrUnityPluginName)]
        static extern bool FSRQuery(UInt32 fsrVersion);

        [DllImport(fsrUnityPluginName)]
        static extern UInt32 FSRInit(UInt32 instanceID, FSRInitParam initParam, UInt32 fsrVersion);

        [DllImport(fsrUnityPluginName)]
        static extern void FSRGetProjectionMatrixJitterOffset(Int32 index, Int32 renderWidth, Int32 displayWidth, [MarshalAs(UnmanagedType.LPArray, SizeConst = 2)] float[] jitterOffset);

        [DllImport(fsrUnityPluginName)]
        static extern UInt32 FSRGenerateReactiveMask(UInt32 instanceID, GenReactiveParam genReactiveParam);

        [DllImport(fsrUnityPluginName)]
        static extern UInt32 FSRDispatch(UInt32 instanceID, DispatchParam dispatchParam);

        [DllImport(fsrUnityPluginName)]
        static extern void FSRDestroy(UInt32 instanceID);

        [DllImport(fsrUnityPluginName)]
        static extern IntPtr FSRCreateCallbackParam(Int32 eventID);

        [DllImport(fsrUnityPluginName)]
        static extern IntPtr FSRGetCallback();

        [DllImport(fsrUnityPluginName)]
        static extern IntPtr FSRGetTextureUpdateCallback();

        // Exported by plugins that take textures as render buffers (see TakesRenderBuffers).
        [DllImport(fsrUnityPluginName)]
        static extern UInt32 FSRTakesRenderBuffers();

        // Exported by plugins that have Unity reserve their event IDs (see EventID).
        [DllImport(fsrUnityPluginName)]
        static extern Int32 FSRGetEventID(Int32 passEvent);

        [DllImport(fsrUnityPluginName)]
        static extern IntPtr FSRCreateEventData(Int32 eventID, UInt32 instanceID);
#else
#if UNITY_EDITOR
        const String fsrapiUnityPluginName = "fsrapi_unity_plugind";
#else
        const String fsrapiUnityPluginName = "fsrapi_unity_plugin";
#endif

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRQuery")]
        static extern bool FSRAPIQuery(UInt32 fsrVersion);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRInit")]
        static extern UInt32 FSRAPIInit(UInt32 instanceID, FSRInitParam initParam, UInt32 fsrVersion);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRGetProjectionMatrixJitterOffset")]
        static extern void FSRAPIGetProjectionMatrixJitterOffset(Int32 index, Int32 renderWidth, Int32 displayWidth, [MarshalAs(UnmanagedType.LPArray, SizeConst = 2)] float[] jitterOffset);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRGenerateReactiveMask")]
        static extern UInt32 FSRAPIGenerateReactiveMask(UInt32 instanceID, GenReactiveParam genReactiveParam);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRDispatch")]
        static extern UInt32 FSRAPIDispatch(UInt32 instanceID, DispatchParam dispatchParam);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRDestroy")]
        static extern void FSRAPIDestroy(UInt32 instanceID);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRCreateCallbackParam")]
        static extern IntPtr FSRAPICreateCallbackParam(Int32 eventID);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRGetCallback")]
        static extern IntPtr FSRAPIGetCallback();

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRGetTextureUpdateCallback")]
        static extern IntPtr FSRAPIGetTextureUpdateCallback();

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRTakesRenderBuffers")]
        static extern UInt32 FSRAPITakesRenderBuffers();

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRGetEventID")]
        static extern Int32 FSRAPIGetEventID(Int32 passEvent);

        [DllImport(fsrapiUnityPluginName, EntryPoint = "FSRCreateEventData")]
        static extern IntPtr FSRAPICreateEventData(Int32 eventID, UInt32 instanceID);

#if UNITY_EDITOR
        const String fsr3UnityPluginName = "fsr3_unity_plugind";
#else
        const String fsr3UnityPluginName = "fsr3_unity_plugin";
#endif

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRQuery")]
        static extern bool FSR3Query(UInt32 fsrVersion);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRInit")]
        static extern UInt32 FSR3Init(UInt32 instanceID, FSRInitParam initParam, UInt32 fsrVersion);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRGetProjectionMatrixJitterOffset")]
        static extern void FSR3GetProjectionMatrixJitterOffset(Int32 index, Int32 renderWidth, Int32 displayWidth, [MarshalAs(UnmanagedType.LPArray, SizeConst = 2)] float[] jitterOffset);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRGenerateReactiveMask")]
        static extern UInt32 FSR3GenerateReactiveMask(UInt32 instanceID, GenReactiveParam genReactiveParam);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRDispatch")]
        static extern UInt32 FSR3Dispatch(UInt32 instanceID, DispatchParam dispatchParam);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRDestroy")]
        static extern void FSR3Destroy(UInt32 instanceID);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRCreateCallbackParam")]
        static extern IntPtr FSR3CreateCallbackParam(Int32 eventID);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRGetCallback")]
        static extern IntPtr FSR3GetCallback();

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRGetTextureUpdateCallback")]
        static extern IntPtr FSR3GetTextureUpdateCallback();

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRTakesRenderBuffers")]
        static extern UInt32 FSR3TakesRenderBuffers();

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRGetEventID")]
        static extern Int32 FSR3GetEventID(Int32 passEvent);

        [DllImport(fsr3UnityPluginName, EntryPoint = "FSRCreateEventData")]
        static extern IntPtr FSR3CreateEventData(Int32 eventID, UInt32 instanceID);

#if UNITY_EDITOR
        const String fsr2UnityPluginName = "fsr2_unity_plugind";
#else
        const String fsr2UnityPluginName = "fsr2_unity_plugin";
#endif

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRQuery")]
        static extern bool FSR2Query(UInt32 fsrVersion);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRInit")]
        static extern UInt32 FSR2Init(UInt32 instanceID, FSRInitParam initParam, UInt32 fsrVersion);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRGetProjectionMatrixJitterOffset")]
        static extern void FSR2GetProjectionMatrixJitterOffset(Int32 index, Int32 renderWidth, Int32 displayWidth, [MarshalAs(UnmanagedType.LPArray, SizeConst = 2)] float[] jitterOffset);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRGenerateReactiveMask")]
        static extern UInt32 FSR2GenerateReactiveMask(UInt32 instanceID, GenReactiveParam genReactiveParam);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRDispatch")]
        static extern UInt32 FSR2Dispatch(UInt32 instanceID, DispatchParam dispatchParam);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRDestroy")]
        static extern void FSR2Destroy(UInt32 instanceID);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRCreateCallbackParam")]
        static extern IntPtr FSR2CreateCallbackParam(Int32 eventID);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRGetCallback")]
        static extern IntPtr FSR2GetCallback();

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRGetTextureUpdateCallback")]
        static extern IntPtr FSR2GetTextureUpdateCallback();

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRTakesRenderBuffers")]
        static extern UInt32 FSR2TakesRenderBuffers();

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRGetEventID")]
        static extern Int32 FSR2GetEventID(Int32 passEvent);

        [DllImport(fsr2UnityPluginName, EntryPoint = "FSRCreateEventData")]
        static extern IntPtr FSR2CreateEventData(Int32 eventID, UInt32 instanceID);

        private enum FSRVersion
        {
            INVALID = 0,
            FSRAPI = 1,
            FSR3,
            FSR2,
            MAX
        }
        private FSRVersion m_FSRVersion = FSRVersion.INVALID;

        static FSRVersion GetFSRVersion()
        {
            for (UInt32 i = 4; i >= 2; i--)
            {
                try
                {
                    if (FSRAPIQuery(i))
                        return FSRVersion.FSRAPI;
                }
                catch { }
                try
                {
                    if (FSR3Query(i))
                        return FSRVersion.FSR3;
                }
                catch { }
                try
                {
                    if (FSR2Query(i))
                        return FSRVersion.FSR2;
                }
                catch { }
            }
            return FSRVersion.INVALID;
        }

        bool FSRQuery(UInt32 fsrVersion)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPIQuery(fsrVersion);
                case FSRVersion.FSR3:
                    return FSR3Query(fsrVersion);
                case FSRVersion.FSR2:
                    return FSR2Query(fsrVersion);
                default:
                    Debug.LogError("No FSR available");
                    return false;
            }
        }

        UInt32 FSRInit(UInt32 instanceID, FSRInitParam initParam, UInt32 fsrVersion)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPIInit(instanceID, initParam, fsrVersion);
                case FSRVersion.FSR3:
                    return FSR3Init(instanceID, initParam, fsrVersion);
                case FSRVersion.FSR2:
                    return FSR2Init(instanceID, initParam, fsrVersion);
                default:
                    Debug.LogError("No FSR available");
                    return 0;
            }
        }

        void FSRGetProjectionMatrixJitterOffset(Int32 index, Int32 renderWidth, Int32 displayWidth, float[] jitterOffset)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    FSRAPIGetProjectionMatrixJitterOffset(index, renderWidth, displayWidth, jitterOffset);
                    break;
                case FSRVersion.FSR3:
                    FSR3GetProjectionMatrixJitterOffset(index, renderWidth, displayWidth, jitterOffset);
                    break;
                case FSRVersion.FSR2:
                    FSR2GetProjectionMatrixJitterOffset(index, renderWidth, displayWidth, jitterOffset);
                    break;
                default:
                    Debug.LogError("No FSR available");
                    return;
            }
        }

        UInt32 FSRGenerateReactiveMask(UInt32 instanceID, GenReactiveParam genReactiveParam)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPIGenerateReactiveMask(instanceID, genReactiveParam);
                case FSRVersion.FSR3:
                    return FSR3GenerateReactiveMask(instanceID, genReactiveParam);
                case FSRVersion.FSR2:
                    return FSR2GenerateReactiveMask(instanceID, genReactiveParam);
                default:
                    Debug.LogError("No FSR available");
                    return 0;
            }
        }

        UInt32 FSRDispatch(UInt32 instanceID, DispatchParam dispatchParam)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPIDispatch(instanceID, dispatchParam);
                case FSRVersion.FSR3:
                    return FSR3Dispatch(instanceID, dispatchParam);
                case FSRVersion.FSR2:
                    return FSR2Dispatch(instanceID, dispatchParam);
                default:
                    Debug.LogError("No FSR available");
                    return 0;
            }
        }

        void FSRDestroy(UInt32 instanceID)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    FSRAPIDestroy(instanceID);
                    break;
                case FSRVersion.FSR3:
                    FSR3Destroy(instanceID);
                    break;
                case FSRVersion.FSR2:
                    FSR2Destroy(instanceID);
                    break;
                default:
                    Debug.LogError("No FSR available");
                    return;
            }
        }

        IntPtr FSRCreateCallbackParam(Int32 eventID)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPICreateCallbackParam(eventID);
                case FSRVersion.FSR3:
                    return FSR3CreateCallbackParam(eventID);
                case FSRVersion.FSR2:
                    return FSR2CreateCallbackParam(eventID);
                default:
                    Debug.LogError("No FSR available");
                    return IntPtr.Zero;
            }
        }

        IntPtr FSRGetCallback()
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPIGetCallback();
                case FSRVersion.FSR3:
                    return FSR3GetCallback();
                case FSRVersion.FSR2:
                    return FSR2GetCallback();
                default:
                    Debug.LogError("No FSR available");
                    return IntPtr.Zero;
            }
        }

        IntPtr FSRGetTextureUpdateCallback()
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPIGetTextureUpdateCallback();
                case FSRVersion.FSR3:
                    return FSR3GetTextureUpdateCallback();
                case FSRVersion.FSR2:
                    return FSR2GetTextureUpdateCallback();
                default:
                    Debug.LogError("No FSR available");
                    return IntPtr.Zero;
            }
        }

        UInt32 FSRTakesRenderBuffers()
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPITakesRenderBuffers();
                case FSRVersion.FSR3:
                    return FSR3TakesRenderBuffers();
                case FSRVersion.FSR2:
                    return FSR2TakesRenderBuffers();
                default:
                    return 0;
            }
        }

        Int32 FSRGetEventID(Int32 passEvent)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPIGetEventID(passEvent);
                case FSRVersion.FSR3:
                    return FSR3GetEventID(passEvent);
                case FSRVersion.FSR2:
                    return FSR2GetEventID(passEvent);
                default:
                    return -1;
            }
        }

        IntPtr FSRCreateEventData(Int32 eventID, UInt32 instanceID)
        {
            switch (m_FSRVersion)
            {
                case FSRVersion.FSRAPI:
                    return FSRAPICreateEventData(eventID, instanceID);
                case FSRVersion.FSR3:
                    return FSR3CreateEventData(eventID, instanceID);
                case FSRVersion.FSR2:
                    return FSR2CreateEventData(eventID, instanceID);
                default:
                    Debug.LogError("No FSR available");
                    return IntPtr.Zero;
            }
        }
#endif

        public FSR(int instanceID = 0)
        {
            m_InstanceID = instanceID;
#if FSR_ADAPTER
            m_FSRVersion = GetFSRVersion();
#endif
        }

        public static bool IsSupported()
        {
#if !FSR_ADAPTER
            for (UInt32 i = 4; i >= 2; i--)
            {
                try
                {
                    if (FSRQuery(i))
                        return true;
                }
                catch 
                {
                    return false;
                }
            }
            return false;
#else
            return GetFSRVersion() != FSRVersion.INVALID;
#endif
        }

        public bool Query(uint fsrVersion)
        {
            return FSRQuery(fsrVersion);
        }

        public FSRInitParam GetInitParam()
        {
            return m_InitParam;
        }

        public void Initialize(Camera camera, FSRInitParam.FlagBits flags, uint fsrVersion = 0)
        {
            m_InitParam.displaySizeWidth = (UInt32)camera.pixelWidth;
            m_InitParam.displaySizeHeight = (UInt32)camera.pixelHeight;
            m_InitParam.flags = (UInt32)flags;

            FSRInit((uint)m_InstanceID, m_InitParam, fsrVersion);
        }

        // The size to upscale to given outright, for when it isn't the camera's pixel size (as with HDRP's output for a
        // camera's view).
        public void Initialize(uint displayWidth, uint displayHeight, FSRInitParam.FlagBits flags, uint fsrVersion = 0)
        {
            m_InitParam.displaySizeWidth = displayWidth;
            m_InitParam.displaySizeHeight = displayHeight;
            m_InitParam.flags = (UInt32)flags;

            FSRInit((uint)m_InstanceID, m_InitParam, fsrVersion);
        }

        public void Release(CommandBuffer cmdBuffer = null)
        {
            if (cmdBuffer != null)
            {
                IntPtr data = CreateEventData(PassEvent.DESTROY, out int eventID);
                cmdBuffer.IssuePluginEventAndData(FSRGetCallback(), eventID, data);
            }
            else
            {
                FSRDestroy((UInt32)m_InstanceID);
            }
        }

        public static void CreateUAVRes(int width, int height, RenderTextureFormat rtFormat, bool isSRGB, ref RenderTexture outTex)
        {
            if (outTex != null)
                RenderTexture.ReleaseTemporary(outTex);
            outTex = RenderTexture.GetTemporary(new RenderTextureDescriptor(width, height, rtFormat) { sRGB = isSRGB, enableRandomWrite = true });
            outTex.Create();
        }

        public void GetProjectionMatrixJitterOffset(int index, int renderWidth, int displayWidth, ref float[] jitterOffset)
        {
            FSRGetProjectionMatrixJitterOffset(index, renderWidth, displayWidth, jitterOffset);
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct GenReactiveParam
        {
            public IntPtr colorOpaqueOnly;
            public IntPtr colorPreUpscale;
            public IntPtr outReactive;
            public UInt32 renderSizeWidth;
            public UInt32 renderSizeHeight;
            public float scale;
            public float cutoffThreshold;
            public float binaryValue;
            public UInt32 flags;
        }
        public void ExecuteGenReactiveMask(ref FSRGenReactiveParam genReactiveParam, CommandBuffer cmdBuffer)
        {
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), genReactiveParam.colorOpaqueOnly, (UInt32)((m_InstanceID << 16) + TextureName.FSR_COLOR_OPAQUE_ONLY));
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), genReactiveParam.colorPreUpscale, (UInt32)((m_InstanceID << 16) + TextureName.FSR_COLOR_PRE_UPSCALE));
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), genReactiveParam.outReactive, (UInt32)((m_InstanceID << 16) + TextureName.FSR_REACTIVE));

            // gen reactive mask
            var param = new GenReactiveParam();
            // Render textures go as render buffers when the plugin takes them (see NativePointer).
            bool renderBuffers = TakesRenderBuffers();
            UInt32 renderBufferFlags = 0;
            param.colorOpaqueOnly = NativePointer(genReactiveParam.colorOpaqueOnly, renderBuffers, RenderBufferColorOpaqueOnly, ref renderBufferFlags);
            param.colorPreUpscale = NativePointer(genReactiveParam.colorPreUpscale, renderBuffers, RenderBufferColorPreUpscale, ref renderBufferFlags);
            param.outReactive = NativePointer(genReactiveParam.outReactive, renderBuffers, RenderBufferOutReactive, ref renderBufferFlags);
            param.renderSizeWidth = genReactiveParam.renderSizeWidth;
            param.renderSizeHeight = genReactiveParam.renderSizeHeight;
            param.scale = genReactiveParam.scale;
            param.cutoffThreshold = genReactiveParam.cutoffThreshold;
            param.binaryValue = genReactiveParam.binaryValue;
            param.flags = genReactiveParam.flags | renderBufferFlags;

            IntPtr ptr = CreateEventData(PassEvent.REACTIVEMASK, out int eventID);
            Marshal.StructureToPtr(param, ptr, false);

            cmdBuffer.IssuePluginEventAndData(FSRGetCallback(), eventID, ptr);
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct DispatchParam
        {
            public IntPtr color;
            public IntPtr depth;
            public IntPtr motionVectors;
            public IntPtr exposure;
            public IntPtr reactive;
            public IntPtr transparencyAndComposition;
            public IntPtr output;
            public float jitterOffsetX;
            public float jitterOffsetY;
            public float motionVectorScaleX;
            public float motionVectorScaleY;
            public UInt32 renderSizeWidth;
            public UInt32 renderSizeHeight;
            [MarshalAs(UnmanagedType.I1)]
            public bool enableSharpening;
            public float sharpness;
            public float frameTimeDelta;
            public float preExposure;
            [MarshalAs(UnmanagedType.I1)]
            public bool reset;
            public float cameraNear;
            public float cameraFar;
            public float cameraFOV;
            public UInt32 flags;
        }
        public void Execute(FSRExecuteParam executeParam, CommandBuffer cmdBuffer)
        {
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), executeParam.color, (UInt32)((m_InstanceID << 16) + TextureName.FSR_COLOR));
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), executeParam.depth, (UInt32)((m_InstanceID << 16) + TextureName.FSR_DEPTH));
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), executeParam.motionVectors, (UInt32)((m_InstanceID << 16) + TextureName.FSR_MOTION_VECTORS));
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), executeParam.exposure, (UInt32)((m_InstanceID << 16) + TextureName.FSR_EXPOSURE));
            //if (executeParam.reactive != null)
            //{
            //    cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), executeParam.reactive, (UInt32)((m_InstanceID << 16) + TextureName.FSR_REACTIVE));
            //}
            //if (executeParam.transparencyAndComposition != null)
            //{
            //    cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), executeParam.transparencyAndComposition, (UInt32)((m_InstanceID << 16) + TextureName.FSR_TRANSPARENT_AND_COMPOSITION));
            //}
            //cmdBuffer.IssuePluginCustomTextureUpdateV2(FSRGetTextureUpdateCallback(), executeParam.output, (UInt32)((m_InstanceID << 16) + TextureName.FSR_OUTPUT));

            var param = new DispatchParam();
            // Render textures go as render buffers when the plugin takes them (see NativePointer).
            bool renderBuffers = TakesRenderBuffers();
            UInt32 renderBufferFlags = 0;
            param.color = NativePointer(executeParam.color, renderBuffers, RenderBufferColor, ref renderBufferFlags);
            param.depth = NativePointer(executeParam.depth, renderBuffers, RenderBufferDepth, ref renderBufferFlags);
            param.motionVectors = NativePointer(executeParam.motionVectors, renderBuffers, RenderBufferMotionVectors, ref renderBufferFlags);
            param.exposure = NativePointer(executeParam.exposure, renderBuffers, RenderBufferExposure, ref renderBufferFlags);
            param.reactive = NativePointer(executeParam.reactive, renderBuffers, RenderBufferReactive, ref renderBufferFlags);
            param.transparencyAndComposition = NativePointer(executeParam.transparencyAndComposition, renderBuffers, RenderBufferTransparencyAndComposition, ref renderBufferFlags);
            param.output = NativePointer(executeParam.output, renderBuffers, RenderBufferOutput, ref renderBufferFlags);
            param.jitterOffsetX = executeParam.jitterOffsetX;
            param.jitterOffsetY = executeParam.jitterOffsetY;
            param.motionVectorScaleX = executeParam.motionVectorScaleX;
            param.motionVectorScaleY = executeParam.motionVectorScaleY;
            param.renderSizeWidth = executeParam.renderSizeWidth;
            param.renderSizeHeight = executeParam.renderSizeHeight;
            param.enableSharpening = executeParam.enableSharpening;
            param.sharpness = executeParam.sharpness;
            param.frameTimeDelta = executeParam.frameTimeDelta;
            param.preExposure = executeParam.preExposure;
            param.reset = executeParam.reset;
            param.cameraNear = executeParam.cameraNear;
            param.cameraFar = executeParam.cameraFar;
            param.cameraFOV = executeParam.cameraFOV;
            param.flags = executeParam.flags | renderBufferFlags;

            IntPtr ptr = CreateEventData(PassEvent.DISPATCH, out int eventID);
            Marshal.StructureToPtr(param, ptr, false);

            cmdBuffer.IssuePluginEventAndData(FSRGetCallback(), eventID, ptr);
        }

        private int[] m_EventIDs;

        // The event ID to issue a pass event with: one Unity reserved for the plugin, which the plugin configures as the
        // pass needs (on DirectX 12, recorded in the command list Unity is recording, with no wait for Unity's worker
        // threads), or -1 with a plugin that has none (builds from before FSRGetEventID).
        private int EventID(PassEvent passEvent)
        {
            if (m_EventIDs == null)
            {
                m_EventIDs = new int[(int)PassEvent.MAX];
                try
                {
                    for (int i = 0; i < m_EventIDs.Length; i++)
                        m_EventIDs[i] = FSRGetEventID(i);
                }
                catch (EntryPointNotFoundException)
                {
                    for (int i = 0; i < m_EventIDs.Length; i++)
                        m_EventIDs[i] = -1;
                }
            }
            return m_EventIDs[(int)passEvent];
        }

        // The data to issue a pass event with, which the plugin frees once it has run the pass, and the event ID to issue
        // it with: with an event ID from EventID the data carries the instance, else the event ID does, as
        // (instance << 16) + pass event.
        private IntPtr CreateEventData(PassEvent passEvent, out int eventID)
        {
            eventID = EventID(passEvent);
            if (eventID >= 0)
                return FSRCreateEventData(eventID, (UInt32)m_InstanceID);
            eventID = (m_InstanceID << 16) + (int)passEvent;
            return passEvent == PassEvent.DESTROY ? IntPtr.Zero : FSRCreateCallbackParam((int)passEvent);
        }

        // In the top byte of the dispatch flags, which FSR's own flags leave free, a bit for each texture field passed as
        // a render buffer, in the order the parameter struct lists them (the plugin's FSRUnityPlugin::RenderBufferFlags).
        private const UInt32 RenderBufferColor = 1u << 24;
        private const UInt32 RenderBufferDepth = 1u << 25;
        private const UInt32 RenderBufferMotionVectors = 1u << 26;
        private const UInt32 RenderBufferExposure = 1u << 27;
        private const UInt32 RenderBufferReactive = 1u << 28;
        private const UInt32 RenderBufferTransparencyAndComposition = 1u << 29;
        private const UInt32 RenderBufferOutput = 1u << 30;
        private const UInt32 RenderBufferColorOpaqueOnly = 1u << 24;
        private const UInt32 RenderBufferColorPreUpscale = 1u << 25;
        private const UInt32 RenderBufferOutReactive = 1u << 26;

        private bool? m_TakesRenderBuffers;

        // Whether textures can go to the plugin as render buffers: on DirectX 11, DirectX 12 and Vulkan, with a plugin
        // that exports FSRTakesRenderBuffers (builds from before it don't, and keep to native textures).
        private bool TakesRenderBuffers()
        {
            if (!m_TakesRenderBuffers.HasValue)
            {
                switch (SystemInfo.graphicsDeviceType)
                {
                    case GraphicsDeviceType.Direct3D11:
                    case GraphicsDeviceType.Direct3D12:
                    case GraphicsDeviceType.Vulkan:
                        try
                        {
                            m_TakesRenderBuffers = FSRTakesRenderBuffers() != 0;
                        }
                        catch (EntryPointNotFoundException)
                        {
                            m_TakesRenderBuffers = false;
                        }
                        break;
                    default:
                        m_TakesRenderBuffers = false;
                        break;
                }
            }
            return m_TakesRenderBuffers.Value;
        }

        // A render texture's buffer (its depth buffer for a depth texture), which the plugin turns into the texture on the
        // render thread, or else the texture's native pointer (also for a render texture that isn't created yet, is
        // multisampled, whose buffer is the multisampled surface rather than the resolved texture, or has no buffer).
        // GetNativeTexturePtr synchronises with the render thread when rendering is multithreaded, which is slow to do for
        // every texture of every dispatch.
        private static IntPtr NativePointer(Texture texture, bool renderBuffers, UInt32 renderBufferBit, ref UInt32 flags)
        {
            if (texture == null)
                return IntPtr.Zero;
            if (renderBuffers && texture is RenderTexture renderTexture && renderTexture.IsCreated() && renderTexture.antiAliasing <= 1)
            {
                RenderBuffer buffer = renderTexture.graphicsFormat == GraphicsFormat.None ? renderTexture.depthBuffer : renderTexture.colorBuffer;
                IntPtr pointer = buffer.GetNativeRenderBufferPtr();
                if (pointer != IntPtr.Zero)
                {
                    flags |= renderBufferBit;
                    return pointer;
                }
            }
            return texture.GetNativeTexturePtr();
        }
    }
}