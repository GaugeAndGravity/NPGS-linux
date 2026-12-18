#ifndef COLORTRANSFER_GLSL_
#define COLORTRANSFER_GLSL_

#include "Common/LinearSrgb.glsl"

// Push-constant values shared with EDisplayOutput in CameraOpticsSettings.h.
const uint kDisplayOutputSdr   = 0u;
const uint kDisplayOutputScRgb = 1u;

// ITU-R BT.2408 HDR reference white for scene and UI, independent of display peak.
const float kReferenceWhiteNits = 203.0;
// Luminance represented by one scRGB unit in the FP16 scene.
const float kScrgbWhiteNits     = 80.0;

// D65 linear sRGB -> linear BT.2020 (W3C CSS Color 4 primaries).
const mat3 kLinearSrgbToBt2020 = mat3(
    0.627403895934699, 0.069097289358232, 0.016391438875150,
    0.329283038377883, 0.919540395075459, 0.088013307877226,
    0.043313065687418, 0.011362315566309, 0.895595253247624);

vec3 Saturate(vec3 x)
{
    return clamp(x, vec3(0.0), vec3(1.0));
}

vec3 LinearToSrgb(vec3 Color)
{
    return mix(1.055 * pow(Color, vec3(1.0 / 2.4)) - 0.055, 12.92 * Color,
               lessThanEqual(Color, vec3(0.0031308)));
}

vec3 SrgbToLinear(vec3 Color)
{
    return mix(pow((Color + 0.055) / 1.055, vec3(2.4)), Color / 12.92,
               lessThanEqual(Color, vec3(0.04045)));
}

vec3 LinearNitsToSt2084(vec3 Nits)
{
    const float M1 = 2610.0 / 16384.0;
    const float M2 = 2523.0 / 4096.0 * 128.0;
    const float C1 = 3424.0 / 4096.0;
    const float C2 = 2413.0 / 4096.0 * 32.0;
    const float C3 = 2392.0 / 4096.0 * 32.0;

    vec3 N = pow(Nits / 10000.0, vec3(M1));
    return pow((C1 + C2 * N) / (1.0 + C3 * N), vec3(M2));
}

#endif
