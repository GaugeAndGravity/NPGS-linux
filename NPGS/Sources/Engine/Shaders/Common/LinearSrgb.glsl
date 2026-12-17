#ifndef LINEARSRGB_GLSL_
#define LINEARSRGB_GLSL_

// W3C CSS Color 4, linear-light sRGB to XYZ D65.
const vec3 kLinearRgbLuma = vec3(87098.0 / 409605.0, 175762.0 / 245763.0, 12673.0 / 175545.0);
const mat3 kLinearSrgbToXyz = mat3(
    506752.0 / 1228815.0, kLinearRgbLuma.r, 7918.0 / 409605.0,
    87881.0 / 245763.0,   kLinearRgbLuma.g, 87881.0 / 737289.0,
    12673.0 / 70218.0,    kLinearRgbLuma.b, 1001167.0 / 1053270.0);

#endif
