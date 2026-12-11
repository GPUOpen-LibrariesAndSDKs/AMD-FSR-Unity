using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;

public class FSRGenerateReactiveMaskPass : ScriptableRenderPass
{
    public FSRGenerateReactiveMaskPass()
    {
    }
    private FSRPass fsrPass;
    public FSRPass FSRPass { set { fsrPass = value; } }
    public override void Execute(ScriptableRenderContext context, ref RenderingData renderingData)
    {
#if ENABLE_AMD_FSR
        fsrPass.ExecuteForReactiveMask(context, ref renderingData);
#endif
    }
}
