#version 450
#pragma shader_stage(fragment)

#include "Common/ColorTransfer.glsl"

layout(location = 0) out vec4 FragColor;

layout(push_constant) uniform PushConstants
{
    float Exposure;
    uint  OutputMode;
};

layout(set = 0, binding = 0) uniform sampler2D Scene;

void main()
{
    // C++ renders into max(floor(scene extent / 2), 1) per axis. The
    // position-only quad has no texture coordinates, so derive UVs here.
    vec2 HalfSize = vec2(max(textureSize(Scene, 0) / 2, ivec2(1)));
    vec3 Color    = texture(Scene, gl_FragCoord.xy / HalfSize).rgb;

    // HDR10 stores unexposed reference-white RGB; scRGB already has exposure
    // applied and needs only the conversion from 80-nit units.
    float SceneToReferenceWhite = OutputMode == kDisplayOutputScRgb
        ? kScrgbWhiteNits / kReferenceWhiteNits : Exposure;
    Color = Saturate(Color * SceneToReferenceWhite);
    FragColor = vec4(LinearToSrgb(Color), 1.0);
}
