#version 450
#pragma shader_stage(fragment)

#include "Common/ColorTransfer.glsl"

layout(location = 0) out vec4 FragColor;

layout(push_constant) uniform PushConstants
{
    float Exposure;
    uint  OutputMode;
};

const float kPqMaxNits = 10000.0;
const mat3 kReferenceWhiteToBt2020Nits = kLinearSrgbToBt2020 * kReferenceWhiteNits;

layout(set = 0, binding = 0) uniform sampler2D Scene;
layout(set = 0, binding = 1) uniform sampler2D UI;

vec3 CompositeUi(vec3 SceneLinear, vec4 Ui, float UiWhite)
{
    if (Ui.a > 0.0)
    {
        // ImGui's default blend leaves premultiplied, sRGB-encoded UI in the
        // transparent UNORM target. Unpremultiply and decode to linear light.
        vec3 UiLinear = SrgbToLinear(Ui.rgb / Ui.a);
        return SceneLinear * (1.0 - Ui.a) + UiLinear * (Ui.a * UiWhite);
    }
    return SceneLinear;
}

void main()
{
    // Both attachments match the swapchain extent and pixel coordinates.
    ivec2 Pixel = ivec2(gl_FragCoord.xy);
    vec3 SceneLinear = texelFetch(Scene, Pixel, 0).rgb;
    vec4 Ui = texelFetch(UI, Pixel, 0);

    if (OutputMode == kDisplayOutputScRgb)
    {
        // scRGB carries exposed signed display-linear RGB directly at its
        // native white level, with no additional peak limiting.
        FragColor = vec4(CompositeUi(SceneLinear, Ui, kReferenceWhiteNits / kScrgbWhiteNits), 1.0);
        return;
    }

    // HDR10 stores unexposed scene RGB in reference-white units.
    vec3 Bt2020Nits = kReferenceWhiteToBt2020Nits * CompositeUi(SceneLinear * Exposure, Ui, 1.0);
    // PQ encodes [0, 10000] nits per channel after the primary conversion.
    FragColor = vec4(LinearNitsToSt2084(clamp(Bt2020Nits, vec3(0.0), vec3(kPqMaxNits))), 1.0);
}
