using System;
using UnityEngine;

namespace AMD
{
    public enum FSRQualityMode
    {
        NativeAA = 0,
        Quality,
        Balanced,
        Performance,
        UltraPerformance,
        [InspectorName(null)]
        Max
    }
    public class FSRPassControl : MonoBehaviour
    {
        public struct QualityModeData
        {
            public float renderScale;
            public float mipmapBias;
        }
        public readonly static QualityModeData[] qualityModeData = new QualityModeData[(int)FSRQualityMode.Max]
        {
        new(){renderScale = 1.0f, mipmapBias = 0.0f},
        new(){renderScale = 1.0f / 1.5f, mipmapBias = -1.58f},
        new(){renderScale = 1.0f / 1.7f, mipmapBias = -1.76f},
        new(){renderScale = 1.0f / 2.0f, mipmapBias= -2.0f},
        new(){renderScale = 1.0f / 3.0f , mipmapBias = -2.58f}
        };

        public FSRQualityMode fsrQualityMode = FSRQualityMode.Balanced;

        [Header("Sharpening")]
        public bool enableSharpening = true;
        [Range(0f, 1f)]
        public float sharpness = .3f;

        [System.Serializable]
        public class ReactiveMaskParameter
        {
            public bool outputReactiveMask = false;
            [Range(0.0f, 1.0f)]
            public float reactiveMaskScale = .3f;
            [Range(0.0f, 1.0f)]
            public float cutoffThreshold = .3f;
            [Range(0.0f, 1.0f)]
            public float binaryValue = .3f;
            public FSR.FSRGenReactiveParam.FlagBits reactiveMaskFlags;
            [HideInInspector]
            public RenderTexture optReactiveMaskTex;
            [HideInInspector]
            public RenderTexture optTransparencyAndCompositionTex;
        };
        public ReactiveMaskParameter reactiveMaskParameter;

        void Start()
        {
            Camera camera = GetComponent<Camera>();
            if (camera == null)
                Debug.LogError("No Camera component found in this GameObject");

            if (!FSR.IsSupported())
            {
                Debug.LogError("FSR is not supported on current platform");
                this.enabled = false;
            }
        }
    }
}