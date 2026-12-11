#include "Npgs.h"
#include "Application.h"
#include "FrameMeasurement.h"

#include <charconv>
#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

using namespace Npgs;
using namespace Npgs::Util;

namespace
{
struct FCommandLineOptions
{
    std::uint32_t Width = 1280;
    std::uint32_t Height = 960;
    std::uint64_t Frames = 0;
    bool Help = false;
    bool Validation = false;
    bool Fullscreen = false;
    bool SmokeResize = false;
    std::string Measure;
    std::string Output;
    FMeasurementOptions Measurement;
};

void PrintHelp()
{
    constexpr FMeasurementOptions Defaults;
    std::cout
        << "Usage: NPGS [options]\n"
        << "\n"
        << "  --help, -h      Show this help without initializing graphics.\n"
        << "  --frames N      Render N successfully presented frames, then exit.\n"
        << "                  Uses a 320x240 window unless dimensions are given.\n"
        << "  --smoke-resize  Exercise window/swapchain resize (requires --frames >= 4).\n"
        << "  --measure FILE  Measure one static scene from a JSON file.\n"
        << "  --output FILE   Write frame time samples (required with --measure).\n"
        << "  --warmup-frames N       Unmeasured frames (default " << Defaults.WarmupFrames << ").\n"
        << "  --frames-per-sample N   Consecutive frames to average (default " << Defaults.FramesPerSample << ").\n"
        << "  --samples N             Number of samples (default " << Defaults.Samples << ").\n"
        << "  --width N       Requested window width; with --measure, target render width in pixels.\n"
        << "  --height N      Requested window height; with --measure, target render height in pixels.\n"
        << "  --validation    Request Vulkan validation (disabled by default).\n"
        << "  --fullscreen    Enable fullscreen (not allowed with --frames).\n"
        << "\n"
        << "Requires Vulkan >= 1.4 and a Wayland session (Wayland-only).\n"
        << "Without --frames or --measure, run interactively in a 1280x960 window.\n"
        << "Example: NPGS --frames 4 --smoke-resize --width 320 --height 240\n";
}

std::uint64_t ParseInteger(std::string_view Option, std::string_view Value,
                           std::uint64_t Minimum, std::uint64_t Maximum)
{
    std::uint64_t Number = 0;
    const auto Result = std::from_chars(Value.data(), Value.data() + Value.size(), Number);
    if (Value.empty() || Result.ec != std::errc{} ||
        Result.ptr != Value.data() + Value.size() || Number < Minimum || Number > Maximum)
    {
        throw std::invalid_argument(std::string(Option) + " requires an integer in [" +
                                    std::to_string(Minimum) + ", " +
                                    std::to_string(Maximum) + "], got '" + std::string(Value) + "'");
    }
    return Number;
}

FCommandLineOptions ParseCommandLine(int Argc, char* Argv[])
{
    FCommandLineOptions Options;
    bool WidthSpecified = false;
    bool HeightSpecified = false;
    bool MeasurementOptionsSpecified = false;
    for (int Index = 1; Index < Argc; ++Index)
    {
        const std::string_view Argument(Argv[Index]);
        if (Argument == "--help" || Argument == "-h")
        {
            Options.Help = true;
        }
        else if (Argument == "--validation")
        {
            Options.Validation = true;
        }
        else if (Argument == "--fullscreen")
        {
            Options.Fullscreen = true;
        }
        else if (Argument == "--smoke-resize")
        {
            Options.SmokeResize = true;
        }
        else if (Argument == "--measure" || Argument == "--output")
        {
            auto& Value = Argument == "--measure" ? Options.Measure : Options.Output;
            if (++Index == Argc || std::string_view(Argv[Index]).empty() ||
                std::string_view(Argv[Index]).starts_with("--"))
                throw std::invalid_argument(std::string(Argument) + " requires a filename");
            if (!Value.empty())
                throw std::invalid_argument(std::string(Argument) + " may only be specified once");
            Value = Argv[Index];
        }
        else if (Argument == "--frames" || Argument == "--width" || Argument == "--height")
        {
            if (++Index == Argc)
            {
                throw std::invalid_argument(std::string(Argument) + " requires a value");
            }
            const std::uint64_t Maximum = Argument == "--frames"
                ? std::numeric_limits<std::uint64_t>::max()
                : static_cast<std::uint64_t>(std::numeric_limits<int>::max());
            const auto Value = ParseInteger(Argument, Argv[Index], 1, Maximum);
            if (Argument == "--frames")
            {
                Options.Frames = Value;
            }
            else if (Argument == "--width")
            {
                Options.Width = static_cast<std::uint32_t>(Value);
                WidthSpecified = true;
            }
            else
            {
                Options.Height = static_cast<std::uint32_t>(Value);
                HeightSpecified = true;
            }
        }
        else if (Argument == "--warmup-frames" || Argument == "--frames-per-sample" || Argument == "--samples")
        {
            if (++Index == Argc)
                throw std::invalid_argument(std::string(Argument) + " requires a value");
            const auto Value = ParseInteger(Argument, Argv[Index], Argument == "--warmup-frames" ? 0 : 1,
                                            std::numeric_limits<std::uint64_t>::max());
            if (Argument == "--warmup-frames")
                Options.Measurement.WarmupFrames = Value;
            else if (Argument == "--frames-per-sample")
                Options.Measurement.FramesPerSample = Value;
            else
                Options.Measurement.Samples = Value;
            MeasurementOptionsSpecified = true;
        }
        else
        {
            throw std::invalid_argument("unknown argument '" + std::string(Argument) + "'");
        }
    }

    if (Options.Measure.empty() != Options.Output.empty())
        throw std::invalid_argument("--measure and --output must be used together");
    if (Options.Measure.empty() && MeasurementOptionsSpecified)
        throw std::invalid_argument("--warmup-frames, --frames-per-sample, and --samples require --measure");
    if (!Options.Measure.empty() &&
        (Options.Frames != 0 || Options.SmokeResize || Options.Fullscreen))
        throw std::invalid_argument("--measure cannot be used with --frames, --smoke-resize, or --fullscreen");
    if (Options.SmokeResize && Options.Frames < 4)
    {
        throw std::invalid_argument("--smoke-resize requires --frames >= 4");
    }
    if (Options.Frames != 0)
    {
        if (Options.Fullscreen)
        {
            throw std::invalid_argument("--frames requires windowed mode; remove --fullscreen");
        }
        if (!WidthSpecified)
        {
            Options.Width = 320;
        }
        if (!HeightSpecified)
        {
            Options.Height = 240;
        }
    }
    return Options;
}
}

int main(int Argc, char* Argv[])
{
    try
    {
        const auto Options = ParseCommandLine(Argc, Argv);
        if (Options.Help)
        {
            PrintHelp();
            return 0;
        }

        FLogger::Initialize();
        if (!Options.Measure.empty())
        {
            if (std::filesystem::exists(Options.Output) &&
                std::filesystem::equivalent(Options.Measure, Options.Output))
                throw std::invalid_argument("--output must not overwrite the scene file");
            const vk::Extent2D Resolution{Options.Width, Options.Height};
            FFrameMeasurement Measurement(Options.Measure, Resolution, Options.Measurement);
            FApplication App(Resolution, "NPGS frame measurement", false,
                             false, Options.Validation, true);
            App.MeasureFrames(Measurement, Options.Output);
            return 0;
        }
        std::uint64_t RenderedFrames = 0;
        {
            FApplication App({ Options.Width, Options.Height }, "Learn glNext FPS:", false,
                             Options.Fullscreen, Options.Validation);
            // Verify the active backend while App owns the initialized GLFW lifetime.
            if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
            {
                throw std::runtime_error("this build requires the GLFW Wayland backend");
            }
            RenderedFrames = App.ExecuteMainRender(Options.Frames, Options.SmokeResize);
        }
        if (Options.Frames != 0)
        {
            if (RenderedFrames != Options.Frames)
            {
                throw std::runtime_error("smoke incomplete: requested " + std::to_string(Options.Frames) +
                                         " frames, presented " + std::to_string(RenderedFrames));
            }
            std::cout << "NPGS_SMOKE_OK frames=" << RenderedFrames << " platform=wayland\n";
        }
        return 0;
    }
    catch (const std::invalid_argument& Error)
    {
        std::cerr << "NPGS: invalid arguments: " << Error.what() << "\nUse --help for usage.\n";
        return 2;
    }
    catch (const std::exception& Error)
    {
        std::cerr << "NPGS: startup/render failed: " << Error.what() << '\n';
        return 1;
    }
    catch (...)
    {
        std::cerr << "NPGS: startup/render failed: unknown exception\n";
        return 1;
    }
}
