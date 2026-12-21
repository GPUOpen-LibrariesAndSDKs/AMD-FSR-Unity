// AMD's FSR Upscaling plugin (Packages/com.amd.fsr) in place of Unity's FSR 2. FSR2Pass hands its work
// here when the package is in the project, so HDRP's FSR 2 settings (the camera's and the quality settings') drive it:
// FSR 4 on Radeon RX 6000 and newer and on some Ryzen graphics, FSR 3.1 on every other GPU. Built like HDRP's own FSR 2
// pass (an FSR context for each view of a camera, let go when the camera goes away), with the settings of AMD's HDRP 14
// integration. To bring it to a newer HDRP, copy this file and the AMD_FSR_PLUGIN lines of FSR2Pass.cs across.
#if ENABLE_AMD_FSR && ENABLE_AMD && ENABLE_AMD_MODULE
using System.Collections.Generic;

namespace UnityEngine.Rendering.HighDefinition {
    internal sealed class AmdFsrPluginPass {
        /// <summary>HDR colour, reversed depth, and the exposure worked out by FSR itself (as in AMD's HDRP integration).</summary>
        private const global::AMD.FSR.FSRInitParam.FlagBits InitFlags =
            global::AMD.FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_HIGH_DYNAMIC_RANGE
            | global::AMD.FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_DEPTH_INVERTED
            | global::AMD.FSR.FSRInitParam.FlagBits.FFX_FSR_ENABLE_AUTO_EXPOSURE;

        /// <summary>The plugin tells its contexts apart by a number that shares an int with the event, 15 bits of it.</summary>
        private const int LastInstance = 0x7FFF;

        private static int s_NextInstance;

        private readonly UpscalerCameras _cameras = new UpscalerCameras();
        private readonly CommandBuffer _commands = new CommandBuffer { name = "AMD FSR Cleanup" };

        /// <summary>Whether the plugin loaded and can run some FSR on this GPU and graphics API.</summary>
        public static bool IsSupported() {
            return global::AMD.FSR.IsSupported();
        }

        public void BeginFrame(HDCamera hdCamera) {
            _cameras.ProcessExpiredCameras();
            UpscalerCameras.State state = _cameras.GetState(hdCamera.camera);
            var fsrCamera = state?.data as CameraState;
            bool active = hdCamera.IsFSR2Enabled();
            if (fsrCamera == null && active) {
                fsrCamera = new CameraState();
                state = _cameras.CreateState(hdCamera.camera);
                state.data = fsrCamera;
            } else if (state != null && !active) {
                _cameras.InvalidateState(state);
            }
            if (state != null) _cameras.TagUsed(state);
            CleanupCameraStates();
            _cameras.NextFrame();
        }

        public void Cleanup() {
            foreach (UpscalerCameras.State state in _cameras.cameras.Values) _cameras.InvalidateState(state);
            CleanupCameraStates();
            _commands.Release();
        }

        public void SetupDRSScaling(bool enableAutomaticSettings, Camera camera, in HDAdditionalCameraData hdCam, ref GlobalDynamicResolutionSettings settings) {
            if (_cameras.GetState(camera)?.data is not CameraState fsrCamera || !fsrCamera.HasViews) return;
            float percentage = 100.0f;
            if (enableAutomaticSettings) {
                var quality = (AMD.FSR2Quality)(hdCam.fidelityFX2SuperResolutionUseCustomQualitySettings ? hdCam.fidelityFX2SuperResolutionQuality : settings.FSR2QualitySetting);
                percentage = 100.0f / UpscaleRatio((int)quality);
                DynamicResolutionHandler.SetSystemDynamicResScaler(fsrCamera.ScaleDelegate, DynamicResScalePolicyType.ReturnsPercentage);
                DynamicResolutionHandler.SetActiveDynamicScalerSlot(DynamicResScalerSlot.System);
            }
            fsrCamera.UseAutomaticSettings(enableAutomaticSettings, percentage);
        }

        public void Render(FSR2Pass.Parameters parameters, in UpscalerResources.CameraResources resources, CommandBuffer cmd) {
            HDCamera hdCamera = parameters.hdCamera;
            if (_cameras.GetState(hdCamera.camera)?.data is not CameraState fsrCamera) return;
            bool custom = hdCamera.fidelityFX2SuperResolutionUseCustomAttributes;
            var view = new ViewData {
                Input = new UpscalerResolution { width = (uint)hdCamera.actualWidth, height = (uint)hdCamera.actualHeight },
                Output = new UpscalerResolution { width = (uint)hdCamera.finalViewport.width, height = (uint)hdCamera.finalViewport.height },
                JitterX = hdCamera.taaJitter.x,
                JitterY = hdCamera.taaJitter.y,
                Reset = hdCamera.isFirstFrame,
                Sharpen = custom ? hdCamera.fidelityFX2SuperResolutionEnableSharpening : parameters.drsSettings.FSR2EnableSharpness,
                Sharpness = custom ? hdCamera.fidelityFX2SuperResolutionSharpening : parameters.drsSettings.FSR2Sharpness,
                Near = hdCamera.camera.nearClipPlane,
                Far = hdCamera.camera.farClipPlane,
                VerticalFov = hdCamera.camera.fieldOfView * Mathf.Deg2Rad,
                FrameMilliseconds = Time.deltaTime * 1000.0f,
            };
            fsrCamera.Submit(hdCamera, view, resources, cmd);
        }

        /// <summary>
        /// How many times smaller FSR renders in HDRP's FSR 2 quality modes (UnityEngine.AMD.FSR2Quality: Quality 0,
        /// Balanced 1, Performance 2, Ultra Performance 3) and in 4, FSR's native anti-aliasing at full resolution, which
        /// Unity's FSR 2 hasn't got: AMD's ratios, the same for FSR 3 and 4.
        /// </summary>
        private static float UpscaleRatio(int quality) {
            return quality switch {
                0 => 1.5f,
                1 => 1.7f,
                2 => 2.0f,
                3 => 3.0f,
                _ => 1.0f,
            };
        }

        private static int NextInstance() {
            int instance = s_NextInstance;
            s_NextInstance = instance >= LastInstance ? 0 : instance + 1;
            return instance;
        }

        private void CleanupCameraStates() {
            _commands.Clear();
            foreach (KeyValuePair<EntityId, UpscalerCameras.State> pair in _cameras.cameras) {
                UpscalerCameras.State state = pair.Value;
                if (!_cameras.HasCameraStateExpired(state) || state.data == null) continue;
                ((CameraState)state.data).Release(_commands);
                state.data = null;
            }
            Graphics.ExecuteCommandBuffer(_commands);
            _cameras.CleanupCameraStates();
        }

        private struct ViewData {
            public UpscalerResolution Input;
            public UpscalerResolution Output;
            public float JitterX;
            public float JitterY;
            public bool Reset;
            public bool Sharpen;
            public float Sharpness;
            public float Near;
            public float Far;
            public float VerticalFov;
            public float FrameMilliseconds;
        }

        /// <summary>A camera's FSR: a view for each eye in XR, one otherwise, and the render size it asks HDRP for.</summary>
        private sealed class CameraState {
            private readonly List<ViewState> _views = new List<ViewState>();
            private bool _useAutomaticSettings;
            private float _automaticPercentage = 100.0f;

            public CameraState() {
                ScaleDelegate = Scale;
            }

            public PerformDynamicRes ScaleDelegate { get; }

            public bool HasViews => _views.Count > 0;

            public void UseAutomaticSettings(bool useAutomaticSettings, float percentage) {
                _useAutomaticSettings = useAutomaticSettings;
                _automaticPercentage = percentage;
            }

            public void Submit(HDCamera camera, in ViewData view, in UpscalerResources.CameraResources resources, CommandBuffer cmd) {
                int viewCount = 1;
                int activeView = 0;
                if (camera.xr.enabled) {
                    viewCount = camera.xr.singlePassEnabled ? camera.xr.viewCount : 2;
                    activeView = camera.xr.multipassId;
                }
                if (_views.Count != viewCount) {
                    Release(cmd);
                    for (int i = 0; i < viewCount; i++) _views.Add(new ViewState());
                }
                if (!resources.copyToViews) {
                    _views[activeView].Run(view, resources.resources, cmd);
                    return;
                }
                // Single-pass XR: each eye is copied out of the texture array first, upscaled on its own and copied back,
                // as HDRP's FSR 2 does.
                for (int i = 0; i < _views.Count; i++) {
                    UpscalerResources.ViewResources eye = i == 0 ? resources.tmpView0 : resources.tmpView1;
                    cmd.CopyTexture(resources.resources.source, i, eye.source, 0);
                    cmd.CopyTexture(resources.resources.depth, i, eye.depth, 0);
                    cmd.CopyTexture(resources.resources.motionVectors, i, eye.motionVectors, 0);
                    if (resources.resources.biasColorMask != null) cmd.CopyTexture(resources.resources.biasColorMask, i, eye.biasColorMask, 0);
                }
                for (int i = 0; i < _views.Count; i++) {
                    UpscalerResources.ViewResources eye = i == 0 ? resources.tmpView0 : resources.tmpView1;
                    _views[i].Run(view, eye, cmd);
                    cmd.CopyTexture(eye.output, 0, resources.resources.output, i);
                }
            }

            public void Release(CommandBuffer cmd) {
                foreach (ViewState view in _views) view.Release(cmd);
                _views.Clear();
            }

            private float Scale() {
                return _useAutomaticSettings ? _automaticPercentage : 100.0f;
            }
        }

        /// <summary>One view's FSR context, made again when the size it upscales to changes.</summary>
        private sealed class ViewState {
            private global::AMD.FSR _fsr;
            private UpscalerResolution _output;

            public void Run(in ViewData view, in UpscalerResources.ViewResources textures, CommandBuffer cmd) {
                bool fresh = _fsr == null || view.Output != _output;
                if (fresh) {
                    Release(cmd);
                    _fsr = new global::AMD.FSR(NextInstance());
                    _fsr.Initialize(view.Output.width, view.Output.height, InitFlags);
                    _output = view.Output;
                }
                var dispatch = new global::AMD.FSR.FSRExecuteParam {
                    color = textures.source,
                    depth = textures.depth,
                    motionVectors = textures.motionVectors,
                    reactive = textures.biasColorMask,
                    output = textures.output,
                    jitterOffsetX = -view.JitterX,
                    jitterOffsetY = -view.JitterY,
                    motionVectorScaleX = -(float)view.Input.width,
                    motionVectorScaleY = -(float)view.Input.height,
                    renderSizeWidth = view.Input.width,
                    renderSizeHeight = view.Input.height,
                    enableSharpening = view.Sharpen,
                    sharpness = view.Sharpness,
                    frameTimeDelta = view.FrameMilliseconds,
                    preExposure = 1.0f,
                    reset = fresh || view.Reset,
                    cameraNear = view.Near,
                    cameraFar = view.Far,
                    cameraFOV = view.VerticalFov,
                };
                _fsr.Execute(dispatch, cmd);
            }

            public void Release(CommandBuffer cmd) {
                if (_fsr == null) return;
                _fsr.Release(cmd);
                _fsr = null;
            }
        }
    }
}
#endif
