#include "FrameMeasurement.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>

#include <nlohmann/json.hpp>

namespace Npgs
{
void SetBlackHoleDefaults(FBlackHoleArgs& Args)
{
    Args.DEBUG = 0;
    Args.Prepass = 1;
    Args.Whitehole = 0;
    Args.InWhichUniverse = 0;
    Args.Grid = 0;
    Args.EnableHeatHaze = 0;
    Args.EnableShadowCulling = 0;
    Args.ObserverMode = 0;
    Args.Polarization = 0;
    Args.UseImageDisk = 0;
    Args.Quality = 1.0f;
    Args.UniverseSign = 1.0f;
    Args.BlackHoleMassSol = 1.49e7f;
    Args.Spin = 0.998f;
    Args.Mu = 1.0f;
    Args.AccretionRate = 1e-12f;
    Args.BackShiftMax = 1.5f;
    Args.DensestarsurfaceR = 0.0f;
    Args.DensestarBlackbodyIntensityExponent = 4.0f;
    Args.DensestarRedShiftColorExponent = 1.0f;
    Args.DensestarRedShiftIntensityExponent = 4.0f;
    Args.DensestarBrightmut = 1.0f;
    Args.InterRadiusRs = 200.0f;
    Args.OuterRadiusRs = 25.0f;
    Args.ThinRs = 0.75f;
    Args.Hopper = 0.4f;
    Args.Brightmut = 1.0f;
    Args.Darkmut = 0.5f;
    Args.Reddening = 0.3f;
    Args.Saturation = 0.0f;
    Args.BlackbodyIntensityExponent = 1.0f;
    Args.RedShiftColorExponent = 1.0f;
    Args.RedShiftIntensityExponent = 4.0f;
    Args.ImageRotationSpeed = 0.00765619656 * (3.06 / 3.0);
    Args.PolarizationAngle = 0.0f;
    Args.HeatHaze = 0.0f;
    Args.BackgroundBrightmut = 1.0f;
    Args.PhotonRingBoost = 0.0f;
    Args.PhotonRingColorTempBoost = 0.0f;
    Args.BoostRot = 0.0f;
    Args.JetRedShiftIntensityExponent = 4.0f;
    Args.JetBrightmut = 1.0f;
    Args.JetSaturation = 0.0f;
    Args.JetShiftMax = 3.0f;
}

namespace
{
using FJson = nlohmann::json;
using namespace std::chrono_literals;
constexpr auto SizeTimeout = 15s;

void CheckKeys(const FJson& Object, std::initializer_list<std::string_view> Keys)
{
    if (!Object.is_object())
        throw std::invalid_argument("expected a measurement JSON object");
    for (const auto& [Name, Value] : Object.items())
        if (std::find(Keys.begin(), Keys.end(), Name) == Keys.end())
            throw std::invalid_argument("unknown measurement field: " + Name);
}

float Number(const FJson& Value)
{
    if (!Value.is_number())
        throw std::invalid_argument("expected a number in measurement scene");
    const double Result = Value.get<double>();
    if (!std::isfinite(Result) || std::abs(Result) > std::numeric_limits<float>::max())
        throw std::invalid_argument("measurement scene number is out of range");
    return static_cast<float>(Result);
}

template<glm::length_t Size>
glm::vec<Size, float> Vector(const FJson& Value)
{
    if (!Value.is_array() || Value.size() != Size)
        throw std::invalid_argument("expected a " + std::to_string(Size) + "-component vector");
    glm::vec<Size, float> Result;
    for (glm::length_t Index = 0; Index != Size; ++Index)
        Result[Index] = Number(Value[Index]);
    return Result;
}

template<glm::length_t Size>
FJson ToJson(const glm::vec<Size, float>& Value)
{
    FJson Result = FJson::array();
    for (glm::length_t Index = 0; Index != Size; ++Index)
        Result.push_back(Value[Index]);
    return Result;
}

using FNumbers = std::initializer_list<std::pair<std::string_view, float FBlackHoleArgs::*>>;
using FFlags = std::initializer_list<std::pair<std::string_view, int FBlackHoleArgs::*>>;

constexpr FNumbers BlackHoleNumbers{
    {"mass_sol", &FBlackHoleArgs::BlackHoleMassSol}, {"spin", &FBlackHoleArgs::Spin},
    {"charge_squared", &FBlackHoleArgs::Q2}, {"mu", &FBlackHoleArgs::Mu},
    {"time_rs", &FBlackHoleArgs::BlackHoleTime}, {"universe_sign", &FBlackHoleArgs::UniverseSign},
    {"dense_star_radius_rs", &FBlackHoleArgs::DensestarsurfaceR},
    {"dense_star_blackbody_intensity_exponent", &FBlackHoleArgs::DensestarBlackbodyIntensityExponent},
    {"dense_star_redshift_color_exponent", &FBlackHoleArgs::DensestarRedShiftColorExponent},
    {"dense_star_redshift_intensity_exponent", &FBlackHoleArgs::DensestarRedShiftIntensityExponent},
    {"dense_star_brightness", &FBlackHoleArgs::DensestarBrightmut}
};
constexpr FNumbers DiskNumbers{
    {"inner_radius_rs", &FBlackHoleArgs::InterRadiusRs}, {"outer_radius_rs", &FBlackHoleArgs::OuterRadiusRs},
    {"thickness_rs", &FBlackHoleArgs::ThinRs}, {"hopper", &FBlackHoleArgs::Hopper},
    {"accretion_rate", &FBlackHoleArgs::AccretionRate}, {"brightness", &FBlackHoleArgs::Brightmut},
    {"darkness", &FBlackHoleArgs::Darkmut}, {"reddening", &FBlackHoleArgs::Reddening},
    {"saturation", &FBlackHoleArgs::Saturation}, {"shift_max", &FBlackHoleArgs::DiskShiftMax},
    {"frequency_shift_exponent", &FBlackHoleArgs::DiskFrequencyShiftExponent},
    {"blackbody_intensity_exponent", &FBlackHoleArgs::BlackbodyIntensityExponent},
    {"redshift_color_exponent", &FBlackHoleArgs::RedShiftColorExponent},
    {"redshift_intensity_exponent", &FBlackHoleArgs::RedShiftIntensityExponent},
    {"image_rotation_speed", &FBlackHoleArgs::ImageRotationSpeed},
    {"jet_redshift_intensity_exponent", &FBlackHoleArgs::JetRedShiftIntensityExponent},
    {"jet_brightness", &FBlackHoleArgs::JetBrightmut}, {"jet_saturation", &FBlackHoleArgs::JetSaturation},
    {"jet_shift_max", &FBlackHoleArgs::JetShiftMax}
};
constexpr FNumbers RenderNumbers{
    {"quality", &FBlackHoleArgs::Quality}, {"blend_weight", &FBlackHoleArgs::BlendWeight},
    {"polarization_angle", &FBlackHoleArgs::PolarizationAngle}, {"heat_haze", &FBlackHoleArgs::HeatHaze},
    {"background_brightness", &FBlackHoleArgs::BackgroundBrightmut},
    {"background_shift_max", &FBlackHoleArgs::BackShiftMax},
    {"photon_ring_boost", &FBlackHoleArgs::PhotonRingBoost},
    {"photon_ring_color_temp_boost", &FBlackHoleArgs::PhotonRingColorTempBoost},
    {"boost_rotation", &FBlackHoleArgs::BoostRot}
};
constexpr FFlags BlackHoleFlags{{"white_hole", &FBlackHoleArgs::Whitehole}};
constexpr FFlags RenderFlags{
    {"prepass", &FBlackHoleArgs::Prepass}, {"grid", &FBlackHoleArgs::Grid},
    {"enable_heat_haze", &FBlackHoleArgs::EnableHeatHaze},
    {"enable_shadow_culling", &FBlackHoleArgs::EnableShadowCulling},
    {"polarization", &FBlackHoleArgs::Polarization}
};

void ReadParameters(const FJson& Object, FBlackHoleArgs& Args, FNumbers Numbers, FFlags Flags,
                    std::initializer_list<std::string_view> Extra = {})
{
    if (!Object.is_object())
        throw std::invalid_argument("expected a measurement parameter object");
    for (const auto& [Name, Value] : Object.items())
    {
        const auto IsName = [&Name](const auto& Field) { return Field.first == Name; };
        if (const auto NumberField = std::find_if(Numbers.begin(), Numbers.end(), IsName);
            NumberField != Numbers.end())
            Args.*NumberField->second = Number(Value);
        else if (const auto FlagField = std::find_if(Flags.begin(), Flags.end(), IsName);
                 FlagField != Flags.end())
            Args.*FlagField->second = Value.get<bool>();
        else if (std::find(Extra.begin(), Extra.end(), Name) == Extra.end())
            throw std::invalid_argument("unknown measurement field: " + Name);
    }
}

FJson WriteParameters(const FBlackHoleArgs& Args, FNumbers Numbers, FFlags Flags)
{
    FJson Result = FJson::object();
    for (const auto& [Name, Field] : Numbers)
        Result[Name] = Args.*Field;
    for (const auto& [Name, Field] : Flags)
        Result[Name] = Args.*Field != 0;
    return Result;
}

FMeasurementScene ReadScene(const FJson& Scene)
{
    CheckKeys(Scene, {"camera", "black_hole", "disk", "render"});
    const auto& Camera = Scene.at("camera");
    CheckKeys(Camera, {"position_rs", "forward", "up", "fov_deg", "tetrad"});
    FMeasurementScene Config{};
    const float Fov = Number(Camera.at("fov_deg"));
    if (!(Fov > 0.0f && Fov < 180.0f))
        throw std::invalid_argument("fov_deg must be between 0 and 180 (exclusive)");
    Config.Game.FovRadians = glm::radians(Fov);
    Config.Game.TimeRate = 1.0f;

    const auto Position = Vector<3>(Camera.at("position_rs"));
    auto& Args = Config.BlackHole;
    SetBlackHoleDefaults(Args);
    // These are fixed by the measurement renderer, independently of the UI defaults.
    Args.DEBUG = 0;
    Args.InWhichUniverse = 0;
    Args.UseImageDisk = 0;
    Args.BlendWeight = 1.0f;
    if (Scene.contains("black_hole"))
        ReadParameters(Scene.at("black_hole"), Args, BlackHoleNumbers, BlackHoleFlags);
    if (Scene.contains("disk"))
    {
        const auto& Disk = Scene.at("disk");
        ReadParameters(Disk, Args, DiskNumbers, {}, {"texture"});
        if (Disk.contains("texture") && !Disk.at("texture").is_null())
        {
            Config.DiskTexture = Disk.at("texture").get<std::string>();
            const std::filesystem::path Texture(Config.DiskTexture);
            if (Texture.filename() != Texture || (Texture.extension() != ".png" && Texture.extension() != ".jpg") ||
                Config.DiskTexture.find('\0') != std::string::npos)
                throw std::invalid_argument("disk.texture must be a .png or .jpg filename from Assets/Textures/Disk");
            Args.UseImageDisk = 1;
            Args.Prepass = 0;
            Args.ThinRs = 0.0f;
            Args.Hopper = 0.0f;
        }
    }
    if (Scene.contains("render"))
        ReadParameters(Scene.at("render"), Args, RenderNumbers, RenderFlags);
    if (Args.DiskShiftMax < FBlackHoleArgs::kMinDiskShiftLimit || Args.DiskShiftMax > FBlackHoleArgs::kMaxDiskShiftLimit)
        throw std::invalid_argument("disk.shift_max must be in [1, 64]");
    if (Args.DiskFrequencyShiftExponent < FBlackHoleArgs::kMinDiskFrequencyShiftExponent ||
        Args.DiskFrequencyShiftExponent > FBlackHoleArgs::kMaxDiskFrequencyShiftExponent)
        throw std::invalid_argument("disk.frequency_shift_exponent must be in [0, 4]");
    if (Args.BlackHoleMassSol == 0.0f || Args.Q2 < 0.0f ||
        (Args.UniverseSign != 1.0f && Args.UniverseSign != -1.0f) ||
        Args.InterRadiusRs < 0.0f || Args.OuterRadiusRs <= 0.0f || Args.ThinRs < 0.0f ||
        Args.AccretionRate < 0.0f || Args.Quality <= 0.0f || Args.BlendWeight < 0.0f || Args.BlendWeight > 1.0f)
        throw std::invalid_argument("invalid black hole, disk, or render parameter range");

    glm::mat3 CameraToWorld(1.0f);
    if (Camera.contains("tetrad"))
    {
        if (Camera.contains("forward") || Camera.contains("up"))
            throw std::invalid_argument("camera.tetrad replaces forward and up");
        const auto& Tetrad = Camera.at("tetrad");
        CheckKeys(Tetrad, {"coordinates", "u", "e1", "e2", "e3"});
        const auto Coordinates = Tetrad.at("coordinates").get<std::string>();
        if (Coordinates != "ingoing" && Coordinates != "outgoing")
            throw std::invalid_argument("tetrad.coordinates must be ingoing or outgoing");
        Args.ObserverMode = -1;
        Args.iCamDataCoordisOutgoing = Coordinates == "outgoing";
        Args.iU_up = Vector<4>(Tetrad.at("u"));
        Args.ie1_up = Vector<4>(Tetrad.at("e1"));
        Args.ie2_up = Vector<4>(Tetrad.at("e2"));
        Args.ie3_up = Vector<4>(Tetrad.at("e3"));
        const glm::dmat4 Basis(Args.iU_up, Args.ie1_up, Args.ie2_up, Args.ie3_up);
        if (glm::determinant(Basis) == 0.0)
            throw std::invalid_argument("camera tetrad must have four independent vectors");
        Args.BlackHoleRelativePosRs = glm::vec4(Position, Args.BlackHoleTime);
    }
    else
    {
        Args.ObserverMode = 0;
        const glm::dvec3 Forward = Vector<3>(Camera.at("forward"));
        const glm::dvec3 Up = Vector<3>(Camera.at("up"));
        const auto Right = glm::cross(Forward, Up);
        if (glm::dot(Right, Right) <= 1e-12 * glm::dot(Forward, Forward) * glm::dot(Up, Up))
            throw std::invalid_argument("camera forward and up must be nonzero and nonparallel");
        const auto ViewForward = glm::normalize(Forward);
        const auto ViewRight = glm::normalize(Right);
        CameraToWorld = glm::mat3(ViewRight, glm::cross(ViewRight, ViewForward), -ViewForward);
        Args.BlackHoleRelativePosRs = glm::vec4(glm::transpose(CameraToWorld) * -Position, 1.0f);
    }
    Args.InverseCamRot = glm::mat4(CameraToWorld);
    Args.BlackHoleRelativeDiskNormal = glm::vec4(glm::transpose(CameraToWorld) * glm::vec3(0, 1, 0), 0);
    Args.BlackHoleRelativeDiskTangen = glm::vec4(glm::transpose(CameraToWorld) * glm::vec3(1, 0, 0), 0);
    return Config;
}
}

FFrameMeasurement::FFrameMeasurement(const std::filesystem::path& Input, vk::Extent2D TargetExtent,
                                     FMeasurementOptions Options)
    : TargetExtent(TargetExtent), Options(Options)
{
    if (Options.FramesPerSample == 0 || Options.Samples == 0 || Options.Samples > FrameTimes.max_size())
        throw std::invalid_argument("measurement sample count or frames per sample is out of range");
    constexpr auto MaxFrames = std::numeric_limits<std::uint64_t>::max();
    if (Options.Samples > (MaxFrames - Options.WarmupFrames) / Options.FramesPerSample)
        throw std::invalid_argument("measurement frame count overflows");
    std::ifstream File(Input);
    if (!File)
        throw std::invalid_argument("cannot read measurement scene: " + Input.string());
    try
    {
        Scene = ReadScene(FJson::parse(File));
    }
    catch (const FJson::exception& Error)
    {
        throw std::invalid_argument("invalid measurement scene " + Input.string() + ": " + Error.what());
    }
    FrameTimes.reserve(static_cast<std::size_t>(Options.Samples));
}

void FFrameMeasurement::Begin()
{
    SizeDeadline = FClock::now() + SizeTimeout;
}

void FFrameMeasurement::Interrupt()
{
    if (Sampling)
        throw std::runtime_error("drawable framebuffer or swapchain changed during measurement");
    if (WarmedFrames != 0)
    {
        WarmedFrames = 0;
        Begin();
    }
}

void FFrameMeasurement::CheckSizeTimeout() const
{
    if (FClock::now() >= SizeDeadline)
        throw std::runtime_error("timed out waiting for measurement resolution " +
            std::to_string(TargetExtent.width) + "x" + std::to_string(TargetExtent.height) +
            "; last successfully presented extent: " + std::to_string(LastPresentedExtent.width) +
            "x" + std::to_string(LastPresentedExtent.height));
}

void FFrameMeasurement::BeforeFrame(vk::Extent2D Extent)
{
    if (!Sampling && Options.WarmupFrames == 0 && Extent == TargetExtent)
        GroupStart = FClock::now();
}

void FFrameMeasurement::Presented(vk::Extent2D Extent)
{
    LastPresentedExtent = Extent;
    if (Extent != TargetExtent)
    {
        Interrupt();
        CheckSizeTimeout();
        return;
    }
    if (!Sampling && Options.WarmupFrames != 0)
    {
        if (++WarmedFrames == Options.WarmupFrames)
        {
            Sampling = true;
            GroupStart = FClock::now();
        }
        return;
    }
    Sampling = true;
    if (++GroupFrames == Options.FramesPerSample)
    {
        const auto Now = FClock::now();
        FrameTimes.push_back(std::chrono::duration<double, std::milli>(Now - GroupStart).count() /
                             static_cast<double>(Options.FramesPerSample));
        GroupStart = Now;
        GroupFrames = 0;
    }
}

void FFrameMeasurement::Write(const std::filesystem::path& Output,
                              const vk::SwapchainCreateInfoKHR& SwapchainInfo, bool Validation) const
{
    if (!IsComplete())
        throw std::runtime_error("window closed before the frame measurement completed");
    const auto& Args = Scene.BlackHole;
    FJson Camera{{"fov_deg", glm::degrees(Scene.Game.FovRadians)}};
    if (Args.ObserverMode == -1)
    {
        Camera["position_rs"] = ToJson(glm::vec3(Args.BlackHoleRelativePosRs));
        Camera["tetrad"] = {{"coordinates", Args.iCamDataCoordisOutgoing ? "outgoing" : "ingoing"},
            {"u", ToJson(Args.iU_up)}, {"e1", ToJson(Args.ie1_up)}, {"e2", ToJson(Args.ie2_up)},
            {"e3", ToJson(Args.ie3_up)}};
    }
    else
    {
        Camera["position_rs"] = ToJson(glm::vec3(Args.InverseCamRot * -Args.BlackHoleRelativePosRs));
        Camera["forward"] = ToJson(-glm::vec3(Args.InverseCamRot[2]));
        Camera["up"] = ToJson(glm::vec3(Args.InverseCamRot[1]));
    }
    auto Disk = WriteParameters(Args, DiskNumbers, {});
    Disk["texture"] = Scene.DiskTexture.empty() ? FJson(nullptr) : FJson(Scene.DiskTexture);
    const FJson EffectiveScene{{"camera", Camera},
        {"black_hole", WriteParameters(Args, BlackHoleNumbers, BlackHoleFlags)},
        {"disk", Disk}, {"render", WriteParameters(Args, RenderNumbers, RenderFlags)}};
    const FJson Result{{"scene", EffectiveScene}, {"build_type", NPGS_BUILD_TYPE}, {"validation", Validation},
        {"resolution_px", {LastPresentedExtent.width, LastPresentedExtent.height}},
        {"present_mode", vk::to_string(SwapchainInfo.presentMode)},
        {"swapchain_format", vk::to_string(SwapchainInfo.imageFormat)},
        {"swapchain_color_space", vk::to_string(SwapchainInfo.imageColorSpace)},
        {"warmup_frames", Options.WarmupFrames},
        {"frames_per_sample", Options.FramesPerSample}, {"frame_time_ms", FrameTimes}};
    std::ofstream File(Output);
    if (!(File << Result.dump(2) << '\n') || !(File.flush()))
        throw std::runtime_error("cannot write measurement result: " + Output.string());
}
}
