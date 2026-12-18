#pragma once

#include <cstdint>

namespace Npgs
{

// Also used by the ColorBlend, HdrPreview, and HdrPresent push constants.
enum class EDisplayOutput : std::uint32_t
{
    kSdr   = 0,
    kScRgb = 1,
    kHdr10 = 2
};

struct FCameraOpticsSettings
{
    // At 2^60 exposure the SDR 1.5 power stays below 2^120, within FP32 range.
    // See doc-dev/development.md, 曝光数值范围, for the scene and Bloom bound.
    static constexpr int kExposureExponentLimit = 60;
    static constexpr double kMaxExposure = static_cast<double>(1ULL << kExposureExponentLimit);
    static constexpr double kMinExposure = 1.0 / kMaxExposure;

    static constexpr float kDefaultBloomStrength = 0.08f;
    static constexpr float kMinBloomMultiplier = 0.0f;
    // Allow exaggerated glow while retaining fine adjustment near the default.
    static constexpr float kMaxBloomMultiplier = 4.0f;

    // Writers must keep these values finite and within the bounds above.
    float Exposure = 1.0f;
    float BloomMultiplier = 1.0f;
    bool SdrAvailable = false;
    bool ScRgbAvailable = false;
    bool Hdr10Available = false;
    EDisplayOutput RequestedOutput = EDisplayOutput::kSdr;
};

}
