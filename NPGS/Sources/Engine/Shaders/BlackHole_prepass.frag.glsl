//BlackHole_prepass.frag.glsl
#version 450
#pragma shader_stage(fragment)



// 输出定义
// Layout 0: xyz = Dir * Shift, w = Status Flag
layout(location = 0) out vec4 OutDistortionFlag; 
// Layout 1: 吸积盘预计算结果 (必须保留，否则平滑区域没有吸积盘)
layout(location = 1) out vec4 OutVolumetric;

#include "BlackHole_common.glsl"
#include "Common/SceneRgbStorage.glsl"



void main()
{
    // 输入分辨率 (iResolution 应该是 Low Res 的尺寸)
    vec2 FragUv = gl_FragCoord.xy / iResolution.xy;
    
    TraceResult res = TraceRay(FragUv, iResolution);

    // 将频移编码进方向向量的长度
    OutDistortionFlag.xyz = res.EscapeDir * res.FreqShift;
    OutDistortionFlag.w   = res.Status;

    OutVolumetric = vec4(clamp(res.AccumColor.rgb, vec3(-kFp16Max), vec3(kFp16Max)), res.AccumColor.a);
}
