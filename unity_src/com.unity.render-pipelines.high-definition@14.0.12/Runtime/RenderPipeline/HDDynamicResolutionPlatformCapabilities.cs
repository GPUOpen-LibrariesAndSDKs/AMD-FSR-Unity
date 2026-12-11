using UnityEngine;

namespace UnityEngine.Rendering.HighDefinition
{
    /// <summary>
    /// Contains utility methods for HDRP to query DRS Capabilities.
    /// </summary>
    public static class HDDynamicResolutionPlatformCapabilities
    {
        /// <summary>
        /// True if the render pipeline detected DLSS capable platform. False otherwise.
        /// </summary>
        public static bool DLSSDetected { get { return m_DLSSDetected; } }

        private static bool m_DLSSDetected = false;

        internal static void ActivateDLSS() { m_DLSSDetected = true; }

#if ENABLE_AMD_FSR
        /// <summary>
        /// True if the render pipeline detected FSR capable platform. False otherwise.
        /// </summary>
        public static bool FSRDetected { get { return m_FSRDetected; } }

        private static bool m_FSRDetected = false;

        internal static void ActivateFSR() { m_FSRDetected = true; }
#endif
    }
}
