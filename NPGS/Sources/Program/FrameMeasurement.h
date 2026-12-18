#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <vulkan/vulkan.hpp>

#include "DataStructures.h"

namespace Npgs
{
void SetBlackHoleDefaults(FBlackHoleArgs& Args);

struct FMeasurementScene
{
    FGameArgs Game;
    FBlackHoleArgs BlackHole;
    std::string DiskTexture;
};

struct FMeasurementOptions
{
    std::uint64_t WarmupFrames = 60;
    std::uint64_t FramesPerSample = 1;
    std::uint64_t Samples = 250;
};

class FFrameMeasurement
{
public:
    FFrameMeasurement(const std::filesystem::path& Input, vk::Extent2D TargetExtent,
                      FMeasurementOptions Options);

    const FMeasurementScene& GetScene() const { return Scene; }
    // Use a fresh collector for each run. Begin() starts the size wait, not a reset.
    // Call BeforeFrame() before rendering and Presented() after a successful present.
    // With no warm-up, BeforeFrame() sets the first sample's start time.
    // Call Interrupt() when the framebuffer becomes undrawable or the swapchain needs rebuilding.
    void Begin();
    void Interrupt();
    void CheckSizeTimeout() const;
    void BeforeFrame(vk::Extent2D Extent);
    void Presented(vk::Extent2D Extent);
    bool IsComplete() const { return FrameTimes.size() == Options.Samples; }
    // SwapchainInfo is the swapchain configuration used for the sampled presents.
    void Write(const std::filesystem::path& Output, const vk::SwapchainCreateInfoKHR& SwapchainInfo,
               bool Validation) const;

private:
    using FClock = std::chrono::steady_clock;

    FMeasurementScene Scene{};
    vk::Extent2D TargetExtent;
    FMeasurementOptions Options;
    std::vector<double> FrameTimes;
    vk::Extent2D LastPresentedExtent{};
    std::uint64_t WarmedFrames = 0;
    std::uint64_t GroupFrames = 0;
    bool Sampling = false;
    FClock::time_point SizeDeadline;
    FClock::time_point GroupStart;
};
}
