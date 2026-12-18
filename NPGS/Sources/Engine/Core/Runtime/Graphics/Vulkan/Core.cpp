#include "Core.h"

#include <cstdlib>
#include <algorithm>
#include <limits>
#include <cstring>
#include <cstdio>
#include <exception>

#include <vulkan/vulkan.hpp>
#include <vulkan/vulkan_to_string.hpp>

#include "Engine/Core/Runtime/Graphics/Vulkan/ExtFunctionsImpl.h"
#include "Engine/Utils/Logger.h"
#include "Engine/Utils/Utils.h"

_NPGS_BEGIN
_RUNTIME_BEGIN
_GRAPHICS_BEGIN

namespace
{
    template <typename Operation>
    void CleanupStep(vk::Result& FirstError, const char* Name, Operation&& Cleanup) noexcept
    {
        try
        {
            Cleanup();
        }
        catch (const vk::SystemError& Error)
        {
            if (FirstError == vk::Result::eSuccess)
            {
                FirstError = static_cast<vk::Result>(Error.code().value());
            }
            std::fprintf(stderr, "Vulkan cleanup (%s): %s\n", Name, Error.what());
        }
        catch (const std::exception& Error)
        {
            if (FirstError == vk::Result::eSuccess)
            {
                FirstError = vk::Result::eErrorUnknown;
            }
            std::fprintf(stderr, "Vulkan cleanup (%s): %s\n", Name, Error.what());
        }
        catch (...)
        {
            if (FirstError == vk::Result::eSuccess)
            {
                FirstError = vk::Result::eErrorUnknown;
            }
            std::fprintf(stderr, "Vulkan cleanup (%s): unknown exception\n", Name);
        }
    }

    VKAPI_ATTR vk::Bool32 VKAPI_CALL ValidationDebugCallback(
        vk::DebugUtilsMessageSeverityFlagBitsEXT Severity,
        vk::DebugUtilsMessageTypeFlagsEXT,
        const vk::DebugUtilsMessengerCallbackDataEXT* Data,
        void* UserData) noexcept
    {
        const bool bError = static_cast<bool>(Severity & vk::DebugUtilsMessageSeverityFlagBitsEXT::eError);
        const char* SeverityName = bError ? "ERROR" :
            (Severity & vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning) ? "WARNING" :
            (Severity & vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo) ? "INFO" : "VERBOSE";
        const char* MessageId = Data && Data->pMessageIdName ? Data->pMessageIdName : "<no message ID>";
        const char* Message = Data && Data->pMessage ? Data->pMessage : "<no message>";
        const int MessageNumber = Data ? static_cast<int>(Data->messageIdNumber) : 0;

        // Avoid logger initialization/exception dependencies inside the C callback.
        // Print the complete message (including multiline VUID details) and flush
        // before the diagnostic-only exit, without unwinding through Vulkan.
        std::fprintf(stderr, "Vulkan validation [%s] pMessageIdName=%s messageIdNumber=%d\n%s\n",
                     SeverityName, MessageId, MessageNumber, Message);
        std::fflush(stderr);
        if (bError && UserData && *static_cast<const bool*>(UserData))
        {
            // Stops synchronous validation errors only. GPU-assisted validation
            // and execution-time faults may arrive after GPU work was submitted.
            std::_Exit(3);
        }
        return vk::False;
    }

    vk::DebugUtilsMessengerCreateInfoEXT MakeDebugMessengerCreateInfo(bool* FailFast)
    {
        const auto Severities = vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose |
                                vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo |
                                vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                                vk::DebugUtilsMessageSeverityFlagBitsEXT::eError;
        const auto Types = vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                           vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
                           vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance;
        return vk::DebugUtilsMessengerCreateInfoEXT({}, Severities, Types, ValidationDebugCallback, FailFast);
    }

    // Actual renderer/SPIR-V requirements: dynamic rendering, barrier2, the
    // default anisotropic sampler, and formatless writes in the compute shaders.
    bool SupportsRendererFeatures(vk::PhysicalDevice Device)
    {
        vk::PhysicalDeviceVulkan13Features Features13;
        vk::PhysicalDeviceFeatures2 Features;
        Features.setPNext(&Features13);
        Device.getFeatures2(&Features);
        return Features13.dynamicRendering && Features13.synchronization2 &&
               Features.features.samplerAnisotropy && Features.features.shaderStorageImageWriteWithoutFormat;
    }

    vk::Extent2D ResolveSwapchainExtent(const vk::SurfaceCapabilitiesKHR& Capabilities,
                                        vk::Extent2D FramebufferSize)
    {
        if (FramebufferSize.width == 0 || FramebufferSize.height == 0 ||
            Capabilities.currentExtent.width == 0 || Capabilities.currentExtent.height == 0)
        {
            return {};
        }
        if (Capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max())
        {
            return Capabilities.currentExtent;
        }
        return {
            std::clamp(FramebufferSize.width, Capabilities.minImageExtent.width, Capabilities.maxImageExtent.width),
            std::clamp(FramebufferSize.height, Capabilities.minImageExtent.height, Capabilities.maxImageExtent.height)
        };
    }

    bool HasExtension(const std::vector<const char*>& Extensions, const char* Name)
    {
        return std::any_of(Extensions.begin(), Extensions.end(), [Name](const char* Extension)
        {
            return std::strcmp(Extension, Name) == 0;
        });
    }

    bool SameSurfaceFormat(const vk::SurfaceFormatKHR& A, const vk::SurfaceFormatKHR& B)
    {
        return A.format == B.format && A.colorSpace == B.colorSpace;
    }

    bool ContainsSurfaceFormat(const std::vector<vk::SurfaceFormatKHR>& Formats, const vk::SurfaceFormatKHR& Format)
    {
        return std::any_of(Formats.begin(), Formats.end(), [&Format](const vk::SurfaceFormatKHR& Available)
        {
            return SameSurfaceFormat(Available, Format);
        });
    }

    bool IsHdrSurfaceFormat(const vk::SurfaceFormatKHR& SurfaceFormat)
    {
        return SurfaceFormat.colorSpace == vk::ColorSpaceKHR::eExtendedSrgbLinearEXT ||
               SurfaceFormat.colorSpace == vk::ColorSpaceKHR::eHdr10St2084EXT;
    }

    bool HasAllFeatures(vk::FormatFeatureFlags Features, vk::FormatFeatureFlags Required)
    {
        return !static_cast<bool>(Required & ~Features);
    }

    // Swapchain output-side format features: operations performed on the
    // swapchain images themselves. SDR copies the final scene into the
    // swapchain and renders UI directly onto it with blending; HDR writes the
    // presentation pass directly as a color attachment without blending or
    // transfers.
    bool SupportsSwapchainOutputFormat(vk::FormatFeatureFlags Features, bool bHdr)
    {
        if (bHdr)
        {
            constexpr auto kHdrOutputFeatures = vk::FormatFeatureFlagBits::eColorAttachment;
            return HasAllFeatures(Features, kHdrOutputFeatures);
        }
        constexpr auto kSdrOutputFeatures = vk::FormatFeatureFlagBits::eColorAttachment |
                                            vk::FormatFeatureFlagBits::eColorAttachmentBlend |
                                            vk::FormatFeatureFlagBits::eTransferDst;
        return HasAllFeatures(Features, kSdrOutputFeatures);
    }

    // ImGui blends into the SDR swapchain or the HDR offscreen UI layer.
    // HDR presentation reads its UI layer with texelFetch, without filtering.
    bool SupportsUiLayerFormat(vk::FormatFeatureFlags Features)
    {
        constexpr auto kUiLayerFeatures =
            vk::FormatFeatureFlagBits::eColorAttachment |
            vk::FormatFeatureFlagBits::eColorAttachmentBlend |
            vk::FormatFeatureFlagBits::eSampledImage;
        return HasAllFeatures(Features, kUiLayerFeatures);
    }

    // The SDR swapchain format is also the offscreen SDR scene/UI format.
    // These are the renderer's actual SDR scene capabilities; the scene image
    // itself is never a transfer destination (only the swapchain is).
    bool SupportsSdrSceneFormat(vk::FormatFeatureFlags Features)
    {
        constexpr auto kSdrSceneFeatures =
            vk::FormatFeatureFlagBits::eSampledImageFilterLinear |
            vk::FormatFeatureFlagBits::eTransferSrc |
            vk::FormatFeatureFlagBits::eBlitSrc;
        return SupportsUiLayerFormat(Features) && HasAllFeatures(Features, kSdrSceneFeatures);
    }

    // HDR scene rendering requires linear-sampled RGBA16F outputs. Keep the
    // HDR path's actual requirements; the HDR swapchain format is checked
    // separately by SupportsSwapchainOutputFormat.
    bool SupportsHdrSceneFormat(vk::PhysicalDevice PhysicalDevice)
    {
        constexpr auto kHdrSceneFeatures =
            vk::FormatFeatureFlagBits::eColorAttachment |
            vk::FormatFeatureFlagBits::eSampledImage |
            vk::FormatFeatureFlagBits::eSampledImageFilterLinear;
        const auto SceneFeatures =
            PhysicalDevice.getFormatProperties(vk::Format::eR16G16B16A16Sfloat).optimalTilingFeatures;
        return HasAllFeatures(SceneFeatures, kHdrSceneFeatures);
    }

    bool SupportsRendererSwapchainFormat(vk::PhysicalDevice PhysicalDevice,
                                         const vk::SurfaceFormatKHR& SurfaceFormat)
    {
        const bool bHdr = IsHdrSurfaceFormat(SurfaceFormat);
        const auto Features = PhysicalDevice.getFormatProperties(SurfaceFormat.format).optimalTilingFeatures;
        if (!SupportsSwapchainOutputFormat(Features, bHdr))
        {
            return false;
        }
        return bHdr ? SupportsHdrSceneFormat(PhysicalDevice)
                     : SupportsSdrSceneFormat(Features);
    }

    // Surface-level image usage needed by the swapchain output path. The SDR
    // path copies the final scene into the swapchain and never consumes it as a
    // transfer source; HDR only writes the presentation pass to it.
    vk::ImageUsageFlags RequiredSwapchainUsage(bool bHdr)
    {
        vk::ImageUsageFlags RequiredUsage = vk::ImageUsageFlagBits::eColorAttachment;
        if (!bHdr)
        {
            RequiredUsage |= vk::ImageUsageFlagBits::eTransferDst;
        }
        return RequiredUsage;
    }

    bool SupportsSwapchainSurfaceUsage(const vk::SurfaceCapabilitiesKHR& Capabilities, bool bHdr)
    {
        const vk::ImageUsageFlags RequiredUsage = RequiredSwapchainUsage(bHdr);
        return !static_cast<bool>(RequiredUsage & ~Capabilities.supportedUsageFlags);
    }

    struct FNegotiatedSurfaceFormats
    {
        vk::SurfaceFormatKHR              Sdr{ vk::Format::eUndefined, vk::ColorSpaceKHR::eSrgbNonlinear };
        std::vector<vk::SurfaceFormatKHR> HdrCandidates;
    };

    FNegotiatedSurfaceFormats NegotiateSurfaceFormats(
        vk::PhysicalDevice PhysicalDevice,
        const std::vector<vk::SurfaceFormatKHR>& AvailableSurfaceFormats,
        const vk::SurfaceCapabilitiesKHR& SurfaceCapabilities,
        bool bSwapchainColorspaceEnabled)
    {
        FNegotiatedSurfaceFormats Negotiated;
        if (SupportsSwapchainSurfaceUsage(SurfaceCapabilities, false))
        {
            static const vk::SurfaceFormatKHR kSdrCandidates[]
            {
                { vk::Format::eR8G8B8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear },
                { vk::Format::eB8G8R8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear }
            };
            for (const auto& Candidate : kSdrCandidates)
            {
                if (ContainsSurfaceFormat(AvailableSurfaceFormats, Candidate) &&
                    SupportsRendererSwapchainFormat(PhysicalDevice, Candidate))
                {
                    Negotiated.Sdr = Candidate;
                    break;
                }
            }
        }

        if (bSwapchainColorspaceEnabled && SupportsSwapchainSurfaceUsage(SurfaceCapabilities, true))
        {
            // The HDR path renders ImGui into the SDR format when one is available
            // (already verified by SupportsSdrSceneFormat), otherwise into an RGBA8
            // UNORM fallback layer. Generic renderer checks such as RGBA8 UI blur
            // features and resource allocation remain the application's startup checks.
            const bool bHdrUiFormatSupported = Negotiated.Sdr.format != vk::Format::eUndefined ||
                SupportsUiLayerFormat(PhysicalDevice.getFormatProperties(
                    vk::Format::eR8G8B8A8Unorm).optimalTilingFeatures);
            if (bHdrUiFormatSupported)
            {
                auto AddHdrCandidate = [&](vk::Format Format, vk::ColorSpaceKHR ColorSpace)
                {
                    const vk::SurfaceFormatKHR Candidate{ Format, ColorSpace };
                    if (ContainsSurfaceFormat(AvailableSurfaceFormats, Candidate) &&
                        SupportsRendererSwapchainFormat(PhysicalDevice, Candidate))
                    {
                        Negotiated.HdrCandidates.push_back(Candidate);
                    }
                };
                AddHdrCandidate(vk::Format::eR16G16B16A16Sfloat, vk::ColorSpaceKHR::eExtendedSrgbLinearEXT);
                AddHdrCandidate(vk::Format::eA2B10G10R10UnormPack32, vk::ColorSpaceKHR::eHdr10St2084EXT);
                AddHdrCandidate(vk::Format::eA2R10G10B10UnormPack32, vk::ColorSpaceKHR::eHdr10St2084EXT);
            }
        }
        return Negotiated;
    }

    vk::Result ResolveSwapchainImageUsage(const vk::SurfaceCapabilitiesKHR& Capabilities, bool bHdr,
                                          vk::ImageUsageFlags& OutUsage)
    {
        const vk::ImageUsageFlags RequiredUsage = RequiredSwapchainUsage(bHdr);
        if (static_cast<bool>(RequiredUsage & ~Capabilities.supportedUsageFlags))
        {
            if (!static_cast<bool>(Capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eColorAttachment))
            {
                NpgsCoreError("Swapchain surface does not support color attachment usage.");
            }
            else
            {
                NpgsCoreError("Swapchain surface does not support transfer destination usage required by the SDR path.");
            }
            return vk::Result::eErrorFeatureNotPresent;
        }
        OutUsage = RequiredUsage;
        return vk::Result::eSuccess;
    }

    vk::CompositeAlphaFlagBitsKHR ChooseCompositeAlpha(vk::CompositeAlphaFlagsKHR Supported)
    {
        if (static_cast<bool>(Supported & vk::CompositeAlphaFlagBitsKHR::eInherit))
        {
            return vk::CompositeAlphaFlagBitsKHR::eInherit;
        }
        static const vk::CompositeAlphaFlagBitsKHR kCompositeAlphaFlags[]
        {
            vk::CompositeAlphaFlagBitsKHR::eOpaque,
            vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
            vk::CompositeAlphaFlagBitsKHR::ePostMultiplied
        };
        for (const auto Flag : kCompositeAlphaFlags)
        {
            if (static_cast<bool>(Supported & Flag))
            {
                return Flag;
            }
        }
        return vk::CompositeAlphaFlagBitsKHR::eOpaque;
    }

    vk::PresentModeKHR ChoosePresentMode(const std::vector<vk::PresentModeKHR>& PresentModes, bool bLimitFps)
    {
        if (!bLimitFps)
        {
            for (const auto Mode : PresentModes)
            {
                if (Mode == vk::PresentModeKHR::eMailbox)
                {
                    return Mode;
                }
            }
        }
        return vk::PresentModeKHR::eFifo;
    }
}

FVulkanCore::FVulkanCore()
    :
    _GraphicsQueueFamilyIndex(vk::QueueFamilyIgnored),
    _PresentQueueFamilyIndex(vk::QueueFamilyIgnored),
    _ComputeQueueFamilyIndex(vk::QueueFamilyIgnored),
    _CurrentImageIndex(std::numeric_limits<std::uint32_t>::max()),
    _ApiVersion(VK_API_VERSION_1_4)
{
}

FVulkanCore::~FVulkanCore()
{
    if (!_bShutdown)
    {
        Shutdown();
    }
}

vk::Result FVulkanCore::Shutdown() noexcept
{
    if (_bShutdown || _bShuttingDown)
    {
        return _ShutdownResult;
    }
    _bShuttingDown = true;
    CleanupStep(_ShutdownResult, "wait idle", [this]()
    {
        _ShutdownResult = WaitIdle();
    });
    const vk::Result SurfaceResult = ReleaseSurfaceInternal(false);
    if (_ShutdownResult == vk::Result::eSuccess)
    {
        _ShutdownResult = SurfaceResult;
    }

    // Keep the device and allocator alive until every registered GPU owner has
    // emptied its containers. Moving the callbacks also permits deregistration
    // during cleanup without invalidating this traversal.
    auto DestroyCallbacks = std::move(_DestroyDeviceCallbacks);
    for (auto& [Name, Callback] : DestroyCallbacks)
    {
        CleanupStep(_ShutdownResult, Name.c_str(), Callback);
    }
    DestroyCallbacks.clear();
    _CreateSwapchainCallbacks.clear();
    _DestroySwapchainCallbacks.clear();
    _CreateDeviceCallbacks.clear();
    _DestroyDeviceCallbacks.clear();
    _InstanceLayers.clear();
    _InstanceExtensions.clear();
    _DeviceExtensions.clear();
    _bSwapchainColorspaceEnabled = false;
    _AvailableSurfaceFormats.clear();
    _SdrSurfaceFormat = vk::SurfaceFormatKHR{ vk::Format::eUndefined, vk::ColorSpaceKHR::eSrgbNonlinear };
    _HdrSurfaceFormats.clear();
    _SwapchainImages.clear();
    _SwapchainExtent = vk::Extent2D();
    _FramebufferSize = vk::Extent2D();
    _CurrentImageIndex = std::numeric_limits<std::uint32_t>::max();

    if (_VmaAllocator)
    {
        const auto Allocator = std::exchange(_VmaAllocator, nullptr);
        CleanupStep(_ShutdownResult, "VMA allocator", [Allocator]() { vmaDestroyAllocator(Allocator); });
    }
    if (_Device)
    {
        const auto Device = std::exchange(_Device, vk::Device());
        CleanupStep(_ShutdownResult, "device", [Device]() { Device.destroy(); });
    }
    _GraphicsQueue = vk::Queue();
    _PresentQueue = vk::Queue();
    _ComputeQueue = vk::Queue();
    _PhysicalDevice = vk::PhysicalDevice();
    _AvailablePhysicalDevices.clear();
    _PhysicalDeviceProperties = vk::PhysicalDeviceProperties();
    _PhysicalDeviceMemoryProperties = vk::PhysicalDeviceMemoryProperties();
    _GraphicsQueueFamilyIndex = vk::QueueFamilyIgnored;
    _PresentQueueFamilyIndex = vk::QueueFamilyIgnored;
    _ComputeQueueFamilyIndex = vk::QueueFamilyIgnored;
    if (_DebugUtilsMessenger && _Instance)
    {
        const auto Messenger = std::exchange(_DebugUtilsMessenger, vk::DebugUtilsMessengerEXT());
        CleanupStep(_ShutdownResult, "debug messenger", [this, Messenger]()
        {
            _Instance.destroyDebugUtilsMessengerEXT(Messenger);
        });
    }
    _DebugUtilsMessenger = vk::DebugUtilsMessengerEXT();
    if (_Instance)
    {
        const auto Instance = std::exchange(_Instance, vk::Instance());
        CleanupStep(_ShutdownResult, "instance", [Instance]() { Instance.destroy(); });
    }
    kVkCreateDebugUtilsMessengerExt = nullptr;
    kVkDestroyDebugUtilsMessengerExt = nullptr;
    _bValidationFailFast = false;
    _bShuttingDown = false;
    _bShutdown = true;
    return _ShutdownResult;
}

vk::Result FVulkanCore::ReleaseSurface() noexcept
{
    if (_bShutdown || _bShuttingDown)
    {
        return _ShutdownResult;
    }
    return ReleaseSurfaceInternal(true);
}

vk::Result FVulkanCore::ReleaseSurfaceInternal(bool bWaitForDevice) noexcept
{
    if (!_Surface && !_Swapchain && _SwapchainImageViews.empty())
    {
        return vk::Result::eSuccess;
    }

    // Preserve device/VMA: assets constructed after the core may still need
    // them during static destruction, but WSI must not outlive GLFW's display.
    vk::Result Result = vk::Result::eSuccess;
    if (bWaitForDevice)
    {
        CleanupStep(Result, "surface wait idle", [&]() { Result = WaitIdle(); });
    }
    if (_Device)
    {
        if (_Swapchain)
        {
            for (auto& Callback : _DestroySwapchainCallbacks)
            {
                CleanupStep(Result, Callback.first.c_str(), Callback.second);
            }
        }
        for (const auto View : _SwapchainImageViews)
        {
            if (View)
            {
                CleanupStep(Result, "swapchain image view", [&]() { _Device.destroyImageView(View); });
            }
        }
        if (_Swapchain)
        {
            CleanupStep(Result, "swapchain", [&]() { _Device.destroySwapchainKHR(_Swapchain); });
        }
    }
    _SwapchainImageViews.clear();
    _SwapchainImages.clear();
    _AvailableSurfaceFormats.clear();
    _SdrSurfaceFormat = vk::SurfaceFormatKHR{ vk::Format::eUndefined, vk::ColorSpaceKHR::eSrgbNonlinear };
    _HdrSurfaceFormats.clear();
    _Swapchain = vk::SwapchainKHR();
    _SwapchainCreateInfo = vk::SwapchainCreateInfoKHR();
    _SwapchainExtent = vk::Extent2D();
    _FramebufferSize = vk::Extent2D();
    _CurrentImageIndex = std::numeric_limits<std::uint32_t>::max();

    if (_Surface && _Instance)
    {
        CleanupStep(Result, "surface", [&]() { _Instance.destroySurfaceKHR(_Surface); });
    }
    _Surface = vk::SurfaceKHR();
    // Device loss does not prevent destroying its WSI objects; still report it.
    return Result;
}

vk::Result FVulkanCore::CheckInstanceLayers()
{
    std::vector<vk::LayerProperties> AvailableLayers;
    try
    {
        AvailableLayers = vk::enumerateInstanceLayerProperties();
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to enumerate instance layers: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    for (const char* RequestedLayer : _InstanceLayers)
    {
        bool bLayerFound = false;
        for (const auto& AvailableLayer : AvailableLayers)
        {
            if (Util::Equal(RequestedLayer, AvailableLayer.layerName))
            {
                bLayerFound = true;
                break;
            }
        }
        if (!bLayerFound)
        {
            NpgsCoreError("Requested Vulkan instance layer is unavailable: {}", RequestedLayer);
            return vk::Result::eErrorLayerNotPresent;
        }
    }

    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::CheckInstanceExtensions(const std::string& Layer)
{
    std::vector<vk::ExtensionProperties> AvailableExtensions;
    try
    {
        AvailableExtensions = Layer.empty() ? vk::enumerateInstanceExtensionProperties(nullptr) :
                                             vk::enumerateInstanceExtensionProperties(Layer);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to enumerate instance extensions: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    for (const char* RequestedExtension : _InstanceExtensions)
    {
        bool bExtensionFound = false;
        for (const auto& AvailableExtension : AvailableExtensions)
        {
            if (Util::Equal(RequestedExtension, AvailableExtension.extensionName))
            {
                bExtensionFound = true;
                break;
            }
        }
        if (!bExtensionFound)
        {
            NpgsCoreError("Required Vulkan instance extension is unavailable: {}", RequestedExtension);
            return vk::Result::eErrorExtensionNotPresent;
        }
    }

    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::CheckDeviceExtensions()
{
    std::vector<vk::ExtensionProperties> AvailableExtensions;
    try
    {
        AvailableExtensions = _PhysicalDevice.enumerateDeviceExtensionProperties();
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to enumerate device extensions: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    for (const char* RequestedExtension : _DeviceExtensions)
    {
        bool bExtensionFound = false;
        for (const auto& AvailableExtension : AvailableExtensions)
        {
            if (Util::Equal(RequestedExtension, AvailableExtension.extensionName))
            {
                bExtensionFound = true;
                break;
            }
        }
        if (!bExtensionFound)
        {
            NpgsCoreError("Required Vulkan device extension is unavailable: {}", RequestedExtension);
            return vk::Result::eErrorExtensionNotPresent;
        }
    }

    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::CreateInstance(vk::InstanceCreateFlags Flags)
{
    if (_bShutdown || _bShuttingDown)
    {
        return vk::Result::eErrorInitializationFailed;
    }
    if (vk::Result Result = UseLatestApiVersion(); Result != vk::Result::eSuccess)
    {
        return Result;
    }
    const bool bValidationRequested =
        std::any_of(_InstanceLayers.begin(), _InstanceLayers.end(), [](const char* Layer)
        {
            return std::strcmp(Layer, "VK_LAYER_KHRONOS_validation") == 0;
        });
    if (bValidationRequested)
    {
        AddInstanceExtension(vk::EXTDebugUtilsExtensionName);
    }
    const char* FailFast = std::getenv("NPGS_VALIDATION_FAIL_FAST");
    _bValidationFailFast = bValidationRequested && FailFast && std::strcmp(FailFast, "1") == 0;
    if (_bValidationFailFast)
    {
        NpgsCoreWarn("Diagnostic validation fail-fast enabled: first ERROR exits with code 3. "
                     "This does not guarantee GPU-assisted validation/execution-time safety.");
    }
    if (vk::Result Result = CheckInstanceLayers(); Result != vk::Result::eSuccess)
    {
        return Result;
    }
    if (vk::Result Result = CheckInstanceExtensions({}); Result != vk::Result::eSuccess)
    {
        return Result;
    }

    vk::ApplicationInfo ApplicationInfo("Von-Neumann in Galaxy Simulator", VK_MAKE_VERSION(1, 0, 0),
                                        "No Engine", VK_MAKE_VERSION(1, 0, 0), _ApiVersion);
    vk::InstanceCreateInfo InstanceCreateInfo(Flags, &ApplicationInfo, _InstanceLayers, _InstanceExtensions);
    const auto DebugCreateInfo = MakeDebugMessengerCreateInfo(&_bValidationFailFast);
    if (bValidationRequested)
    {
        InstanceCreateInfo.setPNext(&DebugCreateInfo);
    }
    const bool bSwapchainColorspaceRequested =
        HasExtension(_InstanceExtensions, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);

    try
    {
        _Instance = vk::createInstance(InstanceCreateInfo);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to create Vulkan instance: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }
    // Snapshot the enabled state with the successfully created instance.
    _bSwapchainColorspaceEnabled = bSwapchainColorspaceRequested;

    if (bValidationRequested)
    {
        if (vk::Result Result = CreateDebugMessenger(); Result != vk::Result::eSuccess)
        {
            return Result;
        }
    }

    NpgsCoreInfo("Vulkan instance created successfully.");
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::CreateDevice(std::uint32_t PhysicalDeviceIndex, vk::DeviceCreateFlags Flags)
{
    if (_bShutdown || _bShuttingDown || !_Instance || !_Surface)
    {
        NpgsCoreError("CreateDevice requires an instance and a GLFW-created surface.");
        return vk::Result::eErrorInitializationFailed;
    }
    AddDeviceExtension(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    if (vk::Result Result = EnumeratePhysicalDevices(); Result != vk::Result::eSuccess)
    {
        return Result;
    }
    if (vk::Result Result = DeterminePhysicalDevice(PhysicalDeviceIndex, true, true); Result != vk::Result::eSuccess)
    {
        return Result;
    }
    float QueuePriority = 1.0f;
    std::vector<vk::DeviceQueueCreateInfo> DeviceQueueCreateInfos;

    if (_GraphicsQueueFamilyIndex != vk::QueueFamilyIgnored)
    {
        DeviceQueueCreateInfos.emplace_back(vk::DeviceQueueCreateFlags{}, _GraphicsQueueFamilyIndex, 1, &QueuePriority);
    }
    if (_PresentQueueFamilyIndex != vk::QueueFamilyIgnored &&
        _PresentQueueFamilyIndex != _GraphicsQueueFamilyIndex)
    {
        DeviceQueueCreateInfos.emplace_back(vk::DeviceQueueCreateFlags{}, _PresentQueueFamilyIndex, 1, &QueuePriority);
    }
    if (_ComputeQueueFamilyIndex != vk::QueueFamilyIgnored &&
        _ComputeQueueFamilyIndex != _GraphicsQueueFamilyIndex &&
        _ComputeQueueFamilyIndex != _PresentQueueFamilyIndex)
    {
        DeviceQueueCreateInfos.emplace_back(vk::DeviceQueueCreateFlags{}, _ComputeQueueFamilyIndex, 1, &QueuePriority);
    }

    vk::PhysicalDeviceFeatures PhysicalDeviceFeatures;
    PhysicalDeviceFeatures.setSamplerAnisotropy(vk::True).setShaderStorageImageWriteWithoutFormat(vk::True);
    vk::PhysicalDeviceVulkan13Features Features13;
    Features13.setDynamicRendering(vk::True).setSynchronization2(vk::True);
    vk::DeviceCreateInfo DeviceCreateInfo(Flags, DeviceQueueCreateInfos, {}, _DeviceExtensions,
                                         &PhysicalDeviceFeatures, &Features13);

    try
    {
        _Device = _PhysicalDevice.createDevice(DeviceCreateInfo);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to create logical device: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    // 由于创建的队列族指定了每个队列族只有一个队列，所以这里直接获取第一个队列
    if (_GraphicsQueueFamilyIndex != vk::QueueFamilyIgnored)
    {
        _GraphicsQueue = _Device.getQueue(_GraphicsQueueFamilyIndex, 0);
    }
    if (_PresentQueueFamilyIndex != vk::QueueFamilyIgnored)
    {
        _PresentQueue = _Device.getQueue(_PresentQueueFamilyIndex, 0);
    }
    if (_ComputeQueueFamilyIndex != vk::QueueFamilyIgnored)
    {
        _ComputeQueue = _Device.getQueue(_ComputeQueueFamilyIndex, 0);
    }

    _PhysicalDeviceProperties       = _PhysicalDevice.getProperties();
    _PhysicalDeviceMemoryProperties = _PhysicalDevice.getMemoryProperties();
    NpgsCoreInfo("Logical device created successfully.");
    NpgsCoreInfo("Renderer: {}", _PhysicalDeviceProperties.deviceName.data());

    if (vk::Result Result = InitializeVmaAllocator(); Result != vk::Result::eSuccess)
    {
        return Result;
    }
    for (auto& Callback : _CreateDeviceCallbacks)
    {
        Callback.second();
    }

    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::RecreateDevice(std::uint32_t PhysicalDeviceIndex, vk::DeviceCreateFlags Flags)
{
    if (vk::Result Result = WaitIdle(); Result != vk::Result::eSuccess)
    {
        return Result;
    }

    if (_Swapchain)
    {
        for (auto& Callback : _DestroySwapchainCallbacks)
        {
            Callback.second();
        }
        for (auto& ImageView : _SwapchainImageViews)
        {
            if (ImageView)
            {
                _Device.destroyImageView(ImageView);
            }
        }
        _Device.destroySwapchainKHR(_Swapchain);
    }
    _SwapchainImageViews.clear();
    _SwapchainImages.clear();
    _Swapchain           = vk::SwapchainKHR();
    _SwapchainCreateInfo = vk::SwapchainCreateInfoKHR();
    _SwapchainExtent     = vk::Extent2D();
    _CurrentImageIndex   = std::numeric_limits<std::uint32_t>::max();

    for (auto& Callback : _DestroyDeviceCallbacks)
    {
        Callback.second();
    }
    if (_Device)
    {
        if (_VmaAllocator)
        {
            vmaDestroyAllocator(_VmaAllocator);
            _VmaAllocator = nullptr;
        }
        _Device.destroy();
        _Device = vk::Device();
    }
    _AvailableSurfaceFormats.clear();
    _SdrSurfaceFormat = vk::SurfaceFormatKHR{ vk::Format::eUndefined, vk::ColorSpaceKHR::eSrgbNonlinear };
    _HdrSurfaceFormats.clear();

    return CreateDevice(PhysicalDeviceIndex, Flags);
}

std::optional<vk::SurfaceFormatKHR> FVulkanCore::GetHdrSurfaceFormat(vk::ColorSpaceKHR ColorSpace) const
{
    const auto Format = std::ranges::find(_HdrSurfaceFormats, ColorSpace, &vk::SurfaceFormatKHR::colorSpace);
    if (Format != _HdrSurfaceFormats.end())
        return *Format;
    return std::nullopt;
}

vk::Result FVulkanCore::SetSurfaceFormat(const vk::SurfaceFormatKHR& SurfaceFormat)
{
    if (!_SwapchainCreateInfo.surface)
    {
        NpgsCoreError("SetSurfaceFormat requires an installed swapchain configuration.");
        return vk::Result::eErrorInitializationFailed;
    }

    const auto MatchesRequest = [&SurfaceFormat](const vk::SurfaceFormatKHR& Candidate)
    {
        return Candidate.colorSpace == SurfaceFormat.colorSpace &&
            (SurfaceFormat.format == vk::Format::eUndefined || Candidate.format == SurfaceFormat.format);
    };
    if (_SdrSurfaceFormat.format != vk::Format::eUndefined && MatchesRequest(_SdrSurfaceFormat))
    {
        return RecreateSwapchainInternal(_SdrSurfaceFormat);
    }

    auto Candidate = std::ranges::find_if(_HdrSurfaceFormats, MatchesRequest);
    if (Candidate == _HdrSurfaceFormats.end())
    {
        return vk::Result::eErrorFormatNotSupported;
    }

    for (;;)
    {
        const auto Result = RecreateSwapchainInternal(*Candidate);
        if (Result != vk::Result::eErrorFormatNotSupported && Result != vk::Result::eErrorInitializationFailed)
            return Result;

        // HDR10 can use either packed format. Do not switch color spaces in
        // response to a rejected format, or retry unrelated WSI errors here.
        const auto Next = std::find_if(Candidate + 1, _HdrSurfaceFormats.end(), MatchesRequest);
        if (Next == _HdrSurfaceFormats.end())
            return Result;
        NpgsCoreWarn("Swapchain format {} / {} failed with {}; trying {} for the same color space.",
                     vk::to_string(Candidate->format), vk::to_string(Candidate->colorSpace),
                     vk::to_string(Result), vk::to_string(Next->format));
        Candidate = Next;
    }
}

vk::Result FVulkanCore::CreateSwapchain(vk::Extent2D Extent, bool bLimitFps, vk::SwapchainCreateFlagsKHR Flags)
{
    if (_SwapchainCreateInfo.surface)
    {
        NpgsCoreError("CreateSwapchain requires no installed swapchain configuration; use RecreateSwapchain.");
        return vk::Result::eErrorInitializationFailed;
    }
    SetFramebufferSize(Extent);
    // Swapchain 需要的信息：
    // 1.基本 Surface 能力（Swapchain 中图像的最小/最大数量、宽度和高度）
    vk::SurfaceCapabilitiesKHR SurfaceCapabilities;
    try
    {
        SurfaceCapabilities = _PhysicalDevice.getSurfaceCapabilitiesKHR(_Surface);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to get surface capabilities: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    vk::Extent2D SwapchainExtent = ResolveSwapchainExtent(SurfaceCapabilities, _FramebufferSize);
    if (SwapchainExtent.width == 0 || SwapchainExtent.height == 0)
    {
        return vk::Result::eNotReady;
    }

    if (vk::Result Result = ObtainPhysicalDeviceSurfaceFormats(); Result != vk::Result::eSuccess)
    {
        return Result;
    }
    // A retry before installation can see a different surface configuration.
    FNegotiatedSurfaceFormats Negotiated = NegotiateSurfaceFormats(
        _PhysicalDevice, _AvailableSurfaceFormats, SurfaceCapabilities, _bSwapchainColorspaceEnabled);

    std::uint32_t MinImageCount = SurfaceCapabilities.minImageCount + 1;
    if (SurfaceCapabilities.maxImageCount != 0)
    {
        MinImageCount = std::min(MinImageCount, SurfaceCapabilities.maxImageCount);
    }

    std::vector<vk::PresentModeKHR> SurfacePresentModes;
    try
    {
        SurfacePresentModes = _PhysicalDevice.getSurfacePresentModesKHR(_Surface);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to get surface present modes: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }
    // FIFO is guaranteed; immediate (the zero/default enum value) is not.
    const vk::PresentModeKHR PresentMode = ChoosePresentMode(SurfacePresentModes, bLimitFps);

    // Format choices are negotiated only for initial installation; rebuilds
    // reuse the installed configuration.
    auto FormatCandidates = std::move(Negotiated.HdrCandidates);
    const bool bHasSdr = Negotiated.Sdr.format != vk::Format::eUndefined;
    if (bHasSdr)
    {
        FormatCandidates.push_back(Negotiated.Sdr);
    }
    if (FormatCandidates.empty())
    {
        NpgsCoreError("No supported SDR or HDR surface format is available. Supported pairs are "
                      "HDR scRGB/HDR10 (with VK_EXT_swapchain_colorspace) and SDR RGBA8/BGRA8 UNORM "
                      "with SrgbNonlinear.");
        return vk::Result::eErrorFormatNotSupported;
    }

    for (std::size_t Index = 0; Index < FormatCandidates.size(); ++Index)
    {
        const vk::SurfaceFormatKHR Format = FormatCandidates[Index];
        const bool bHdr = IsHdrSurfaceFormat(Format);
        vk::ImageUsageFlags ImageUsage;
        if (vk::Result Result = ResolveSwapchainImageUsage(SurfaceCapabilities, bHdr, ImageUsage);
            Result != vk::Result::eSuccess)
        {
            return Result;
        }

        vk::SwapchainCreateInfoKHR CreateInfo;
        CreateInfo.setFlags(Flags)
                  .setSurface(_Surface)
                  .setMinImageCount(MinImageCount)
                  .setImageFormat(Format.format)
                  .setImageColorSpace(Format.colorSpace)
                  .setImageExtent(SwapchainExtent)
                  .setImageArrayLayers(1)
                  .setImageUsage(ImageUsage)
                  .setImageSharingMode(vk::SharingMode::eExclusive)
                  .setPreTransform(SurfaceCapabilities.currentTransform)
                  .setCompositeAlpha(ChooseCompositeAlpha(SurfaceCapabilities.supportedCompositeAlpha))
                  .setPresentMode(PresentMode)
                  .setClipped(vk::True);

        vk::SwapchainKHR NewSwapchain;
        std::vector<vk::Image> NewImages;
        std::vector<vk::ImageView> NewImageViews;
        const vk::Result Result = CreateSwapchainInternal(CreateInfo, NewSwapchain, NewImages, NewImageViews);
        if (Result == vk::Result::eSuccess)
        {
            _Swapchain = NewSwapchain;
            _SwapchainImages = std::move(NewImages);
            _SwapchainImageViews = std::move(NewImageViews);
            _SwapchainExtent = SwapchainExtent;
            _SwapchainCreateInfo = CreateInfo;
            _SwapchainCreateInfo.setOldSwapchain({});
            _CurrentImageIndex = std::numeric_limits<std::uint32_t>::max();
            // Publish the installed and untried formats, excluding candidates
            // already rejected during startup, before create callbacks run.
            _SdrSurfaceFormat = Negotiated.Sdr;
            FormatCandidates.erase(FormatCandidates.begin(), FormatCandidates.begin() + Index);
            if (bHasSdr)
                FormatCandidates.pop_back();
            _HdrSurfaceFormats = std::move(FormatCandidates);
            NpgsCoreInfo("Selected swapchain format {}, color space {}.",
                         vk::to_string(Format.format), vk::to_string(Format.colorSpace));
            for (auto& Callback : _CreateSwapchainCallbacks)
            {
                Callback.second();
            }
            NpgsCoreInfo("Swapchain created successfully.");
            return vk::Result::eSuccess;
        }

        // Initial swapchain creation can fail even for a capability-filtered pair.
        if ((Result == vk::Result::eErrorFormatNotSupported || Result == vk::Result::eErrorInitializationFailed) &&
            Index + 1 < FormatCandidates.size())
        {
            NpgsCoreWarn("Swapchain creation failed for format {} / {} with {}; trying next candidate.",
                          vk::to_string(Format.format), vk::to_string(Format.colorSpace), vk::to_string(Result));
            continue;
        }
        return Result;
    }

    return vk::Result::eErrorFormatNotSupported;
}

vk::Result FVulkanCore::RecreateSwapchain()
{
    if (!_SwapchainCreateInfo.surface)
    {
        NpgsCoreError("RecreateSwapchain requires an installed swapchain configuration.");
        return vk::Result::eErrorInitializationFailed;
    }
    return RecreateSwapchainInternal(std::nullopt);
}

vk::Result FVulkanCore::RecreateSwapchainInternal(const std::optional<vk::SurfaceFormatKHR>& OverrideSurfaceFormat)
{
    vk::SurfaceCapabilitiesKHR SurfaceCapabilities;
    try
    {
        SurfaceCapabilities = _PhysicalDevice.getSurfaceCapabilitiesKHR(_Surface);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to get surface capabilities: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    const vk::Extent2D Extent = ResolveSwapchainExtent(SurfaceCapabilities, _FramebufferSize);
    if (Extent.width == 0 || Extent.height == 0)
    {
        return vk::Result::eNotReady;
    }

    vk::SurfaceFormatKHR TargetFormat{
        _SwapchainCreateInfo.imageFormat,
        _SwapchainCreateInfo.imageColorSpace
    };
    if (OverrideSurfaceFormat)
    {
        TargetFormat = *OverrideSurfaceFormat;
    }

    const bool bHdr = IsHdrSurfaceFormat(TargetFormat);
    if (!ContainsSurfaceFormat(_AvailableSurfaceFormats, TargetFormat) ||
        !SupportsRendererSwapchainFormat(_PhysicalDevice, TargetFormat))
    {
        NpgsCoreError("Cannot recreate swapchain with unsupported format {} / {}.",
                      vk::to_string(TargetFormat.format), vk::to_string(TargetFormat.colorSpace));
        return vk::Result::eErrorFormatNotSupported;
    }

    vk::ImageUsageFlags ImageUsage;
    if (vk::Result Result = ResolveSwapchainImageUsage(SurfaceCapabilities, bHdr, ImageUsage);
        Result != vk::Result::eSuccess)
    {
        return Result;
    }

    std::uint32_t ImageCount = SurfaceCapabilities.minImageCount + 1;
    if (SurfaceCapabilities.maxImageCount != 0)
    {
        ImageCount = std::min(ImageCount, SurfaceCapabilities.maxImageCount);
    }

    vk::SwapchainCreateInfoKHR CreateInfo = _SwapchainCreateInfo;
    CreateInfo.setSurface(_Surface)
              .setMinImageCount(ImageCount)
              .setImageFormat(TargetFormat.format)
              .setImageColorSpace(TargetFormat.colorSpace)
              .setImageExtent(Extent)
              .setImageArrayLayers(1)
              .setImageUsage(ImageUsage)
              .setImageSharingMode(vk::SharingMode::eExclusive)
              .setPreTransform(SurfaceCapabilities.currentTransform)
              .setCompositeAlpha(ChooseCompositeAlpha(SurfaceCapabilities.supportedCompositeAlpha))
              .setClipped(vk::True);

    try
    {
        _GraphicsQueue.waitIdle();
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to wait for graphics queue to be idle: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    if (_GraphicsQueueFamilyIndex != _PresentQueueFamilyIndex)
    {
        try
        {
            _PresentQueue.waitIdle();
        }
        catch (const vk::SystemError& e)
        {
            NpgsCoreError("Failed to wait for present queue to be idle: {}", e.what());
            return static_cast<vk::Result>(e.code().value());
        }
    }

    const vk::SwapchainKHR OldSwapchain = _Swapchain;
    if (OldSwapchain)
    {
        // Rebuild callbacks are not caught: exceptions propagate to the caller,
        // unlike cleanup callbacks run by ReleaseSurface/Shutdown.
        for (auto& Callback : _DestroySwapchainCallbacks)
        {
            Callback.second();
        }
    }
    for (const auto ImageView : _SwapchainImageViews)
    {
        if (ImageView)
        {
            _Device.destroyImageView(ImageView);
        }
    }
    _SwapchainImageViews.clear();

    CreateInfo.setOldSwapchain(OldSwapchain);
    vk::SwapchainKHR NewSwapchain;
    std::vector<vk::Image> NewImages;
    std::vector<vk::ImageView> NewImageViews;
    const vk::Result Result = CreateSwapchainInternal(CreateInfo, NewSwapchain, NewImages, NewImageViews);
    // Once passed to vkCreateSwapchainKHR, the drained old swapchain is
    // retired even on failure and must never be acquired again.
    if (OldSwapchain)
    {
        _Device.destroySwapchainKHR(OldSwapchain);
    }
    if (Result != vk::Result::eSuccess)
    {
        // Keep _SwapchainCreateInfo and the published format options so a retry
        // can rebuild the last installed configuration.
        _Swapchain = vk::SwapchainKHR();
        _SwapchainImages.clear();
        _CurrentImageIndex = std::numeric_limits<std::uint32_t>::max();
        return Result;
    }
    _Swapchain = NewSwapchain;
    _SwapchainImages = std::move(NewImages);
    _SwapchainImageViews = std::move(NewImageViews);
    _SwapchainExtent = Extent;
    CreateInfo.setOldSwapchain({});
    _SwapchainCreateInfo = CreateInfo;
    _CurrentImageIndex = std::numeric_limits<std::uint32_t>::max();

    // Create callbacks run after installation; their exceptions propagate and
    // are not failed WSI results.
    for (auto& Callback : _CreateSwapchainCallbacks)
    {
        Callback.second();
    }

    NpgsCoreInfo("Swapchain recreated successfully.");
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::SwapImage(vk::Semaphore Semaphore)
{
    if (_FramebufferSize.width == 0 || _FramebufferSize.height == 0)
    {
        return vk::Result::eNotReady;
    }
    // A SUBOPTIMAL acquire has already signalled Semaphore. The caller must
    // consume it in submit/present, then rebuild with a fresh framebuffer size.
    // OUT_OF_DATE did not acquire an image. Never hide either result by retrying.
    return _Device.acquireNextImageKHR(_Swapchain, std::numeric_limits<std::uint64_t>::max(),
                                       Semaphore, vk::Fence(), &_CurrentImageIndex);
}

vk::Result FVulkanCore::PresentImage(const vk::PresentInfoKHR& PresentInfo)
{
    // Use the result-returning Vulkan-Hpp overload, without enhanced-mode
    // exceptions or implicit recreation, so the caller can count real presents.
    return _PresentQueue.presentKHR(&PresentInfo);
}

vk::Result FVulkanCore::PresentImage(vk::Semaphore Semaphore)
{
    vk::PresentInfoKHR PresentInfo;
    if (Semaphore)
    {
        PresentInfo = vk::PresentInfoKHR(Semaphore, _Swapchain, _CurrentImageIndex);
    }
    else
    {
        PresentInfo = vk::PresentInfoKHR({}, _Swapchain, _CurrentImageIndex);
    }
    return PresentImage(PresentInfo);
}

vk::Result FVulkanCore::WaitIdle() const
{
    if (_bShutdown || !_Device)
    {
        return vk::Result::eSuccess;
    }
    try
    {
        _Device.waitIdle();
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to wait for device to be idle: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    return vk::Result::eSuccess;
}

FVulkanCore* FVulkanCore::GetClassInstance()
{
    static FVulkanCore kInstance;
    return &kInstance;
}

void FVulkanCore::AddElementChecked(const char* Element, std::vector<const char*>& Vector)
{
    auto it = std::find_if(Vector.begin(), Vector.end(), [&Element](const char* ElementInVector)
    {
        return Util::Equal(Element, ElementInVector);
    });

    if (it == Vector.end())
    {
        Vector.push_back(Element);
    }
}

vk::Result FVulkanCore::UseLatestApiVersion()
{
    std::uint32_t LoaderVersion = VK_API_VERSION_1_0;
    if (reinterpret_cast<PFN_vkEnumerateInstanceVersion>(vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion")))
    {
        try
        {
            LoaderVersion = vk::enumerateInstanceVersion();
        }
        catch (const vk::SystemError& e)
        {
            NpgsCoreError("Failed to enumerate instance version: {}", e.what());
            return static_cast<vk::Result>(e.code().value());
        }
    }
    else
    {
        NpgsCoreError("Vulkan 1.4 is required; the loader only supports Vulkan 1.0.");
        return vk::Result::eErrorIncompatibleDriver;
    }

    NpgsCoreInfo("Vulkan loader version: {}.{}.{}; required API: 1.4.",
                 VK_VERSION_MAJOR(LoaderVersion), VK_VERSION_MINOR(LoaderVersion), VK_VERSION_PATCH(LoaderVersion));
    if (LoaderVersion < VK_API_VERSION_1_4)
    {
        NpgsCoreError("Vulkan 1.4 or newer is required by the renderer and shader target.");
        return vk::Result::eErrorIncompatibleDriver;
    }
    // The loader's patch/newer minor version is not the physical device API.
    _ApiVersion = VK_API_VERSION_1_4;
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::CreateDebugMessenger()
{
    kVkCreateDebugUtilsMessengerExt =
        reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(_Instance.getProcAddr("vkCreateDebugUtilsMessengerEXT"));
    if (kVkCreateDebugUtilsMessengerExt == nullptr)
    {
        NpgsCoreError("Failed to get vkCreateDebugUtilsMessengerEXT function pointer.");
        return vk::Result::eErrorExtensionNotPresent;
    }

    kVkDestroyDebugUtilsMessengerExt =
        reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(_Instance.getProcAddr("vkDestroyDebugUtilsMessengerEXT"));
    if (kVkDestroyDebugUtilsMessengerExt == nullptr)
    {
        NpgsCoreError("Failed to get vkDestroyDebugUtilsMessengerEXT function pointer.");
        return vk::Result::eErrorExtensionNotPresent;
    }

    const auto DebugUtilsMessengerCreateInfo = MakeDebugMessengerCreateInfo(&_bValidationFailFast);
    try
    {
        _DebugUtilsMessenger = _Instance.createDebugUtilsMessengerEXT(DebugUtilsMessengerCreateInfo);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to create debug messenger: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    NpgsCoreInfo("Debug messenger created successfully.");
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::EnumeratePhysicalDevices()
{
    try
    {
        _AvailablePhysicalDevices = _Instance.enumeratePhysicalDevices();
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to enumerate physical devices: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    NpgsCoreInfo("Enumerate physical devices successfully, {} devices found.", _AvailablePhysicalDevices.size());
    if (_AvailablePhysicalDevices.empty())
    {
        NpgsCoreError("No Vulkan physical devices are available.");
        return vk::Result::eErrorInitializationFailed;
    }
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::DeterminePhysicalDevice(std::uint32_t Index, bool bEnableGraphicsQueue, bool bEnableComputeQueue)
{
    if (Index >= _AvailablePhysicalDevices.size())
    {
        NpgsCoreError("Physical device preference index {} is out of range.", Index);
        return vk::Result::eErrorInitializationFailed;
    }
    // Treat the old index argument as a preference, not permission to select an
    // unusable GPU. Keep its priority among suitable devices, then try the rest.
    vk::PhysicalDevice BestDevice;
    FQueueFamilyIndicesComplex BestIndices;
    int BestScore = -1;
    for (std::uint32_t i = 0; i < _AvailablePhysicalDevices.size(); ++i)
    {
        try
        {
            const auto Device = _AvailablePhysicalDevices[i];
            const auto Properties = Device.getProperties();
            if (Properties.apiVersion < VK_API_VERSION_1_4)
            {
                NpgsCoreWarn("Skipping GPU {}: Vulkan {}.{}.{} is below required 1.4.",
                             Properties.deviceName.data(), VK_VERSION_MAJOR(Properties.apiVersion),
                             VK_VERSION_MINOR(Properties.apiVersion), VK_VERSION_PATCH(Properties.apiVersion));
                continue;
            }
            if (!SupportsRendererFeatures(Device))
            {
                NpgsCoreWarn("Skipping GPU {}: required dynamicRendering, synchronization2, samplerAnisotropy or shaderStorageImageWriteWithoutFormat is unavailable.",
                             Properties.deviceName.data());
                continue;
            }
            const auto Extensions = Device.enumerateDeviceExtensionProperties();
            const bool bExtensionsAvailable =
                std::all_of(_DeviceExtensions.begin(), _DeviceExtensions.end(), [&Extensions](const char* Requested)
                {
                    return std::any_of(Extensions.begin(), Extensions.end(), [Requested](const auto& Extension)
                    {
                        return std::strcmp(Requested, Extension.extensionName.data()) == 0;
                    });
                });
            if (!bExtensionsAvailable)
            {
                NpgsCoreWarn("Skipping GPU {}: a required device extension is missing.", Properties.deviceName.data());
                continue;
            }
            FQueueFamilyIndicesComplex Indices;
            if (ObtainQueueFamilyIndices(Device, bEnableGraphicsQueue, bEnableComputeQueue, Indices) != vk::Result::eSuccess)
            {
                continue;
            }
            if (_Surface && (Device.getSurfaceFormatsKHR(_Surface).empty() ||
                             Device.getSurfacePresentModesKHR(_Surface).empty()))
            {
                continue;
            }
            const int Score = (Indices.GraphicsQueueFamilyIndex == Indices.PresentQueueFamilyIndex ? 100 : 0) +
                              (i == Index ? 10 : 0) +
                              (Properties.deviceType == vk::PhysicalDeviceType::eDiscreteGpu ? 1 : 0);
            if (Score > BestScore)
            {
                BestScore = Score;
                BestDevice = Device;
                BestIndices = Indices;
            }
        }
        catch (const vk::SystemError& e)
        {
            NpgsCoreWarn("Skipping GPU {} after capability query failed: {}", i, e.what());
        }
    }
    if (!BestDevice)
    {
        NpgsCoreError("No GPU satisfies Vulkan 1.4, renderer features, required extensions and graphics/compute/present queues.");
        return vk::Result::eErrorFeatureNotPresent;
    }
    _PhysicalDevice = BestDevice;
    _GraphicsQueueFamilyIndex = BestIndices.GraphicsQueueFamilyIndex;
    _PresentQueueFamilyIndex = BestIndices.PresentQueueFamilyIndex;
    _ComputeQueueFamilyIndex = BestIndices.ComputeQueueFamilyIndex;
    const auto Properties = _PhysicalDevice.getProperties();
    NpgsCoreInfo("Selected GPU {} (Vulkan {}.{}.{}).", Properties.deviceName.data(),
                 VK_VERSION_MAJOR(Properties.apiVersion), VK_VERSION_MINOR(Properties.apiVersion),
                 VK_VERSION_PATCH(Properties.apiVersion));
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::ObtainQueueFamilyIndices(vk::PhysicalDevice PhysicalDevice, bool bEnableGraphicsQueue,
                                                 bool bEnableComputeQueue, FQueueFamilyIndicesComplex& Indices)
{
    std::vector<vk::QueueFamilyProperties> QueueFamilyProperties = PhysicalDevice.getQueueFamilyProperties();
    if (QueueFamilyProperties.empty())
    {
        NpgsCoreError("Failed to get queue family properties.");
        return vk::Result::eErrorInitializationFailed;
    }

    auto& [GraphicsQueueFamilyIndex, PresentQueueFamilyIndex, ComputeQueueFamilyIndex] = Indices;
    GraphicsQueueFamilyIndex = PresentQueueFamilyIndex = ComputeQueueFamilyIndex = vk::QueueFamilyIgnored;

    // The application records draw and dispatch in the graphics command buffer.
    // Its exclusive swapchain path does not perform queue-family ownership
    // transfers, so require one graphics+compute+present family for now.
    for (std::uint32_t i = 0; i != QueueFamilyProperties.size(); ++i)
    {
        if (QueueFamilyProperties[i].queueCount == 0)
        {
            continue;
        }
        const bool bSupportGraphics = !bEnableGraphicsQueue ||
            static_cast<bool>(QueueFamilyProperties[i].queueFlags & vk::QueueFlagBits::eGraphics);
        const bool bSupportCompute = !bEnableComputeQueue ||
            static_cast<bool>(QueueFamilyProperties[i].queueFlags & vk::QueueFlagBits::eCompute);
        if (!bSupportGraphics || !bSupportCompute)
        {
            continue;
        }

        if (_Surface)
        {
            try
            {
                if (!PhysicalDevice.getSurfaceSupportKHR(i, _Surface))
                {
                    continue;
                }
            }
            catch (const vk::SystemError& e)
            {
                NpgsCoreError("Failed to determine if the queue family supports presentation: {}", e.what());
                return static_cast<vk::Result>(e.code().value());
            }
        }

        GraphicsQueueFamilyIndex = bEnableGraphicsQueue ? i : vk::QueueFamilyIgnored;
        ComputeQueueFamilyIndex = bEnableComputeQueue ? i : vk::QueueFamilyIgnored;
        PresentQueueFamilyIndex = _Surface ? i : vk::QueueFamilyIgnored;
        NpgsCoreInfo("Selected unified graphics/compute/present queue family {} (flags {}).",
                     i, vk::to_string(QueueFamilyProperties[i].queueFlags));
        return vk::Result::eSuccess;
    }

    NpgsCoreError("No unified graphics+compute+present queue family is available. "
                  "Split-present queue ownership is not supported by the current renderer.");
    return vk::Result::eErrorFeatureNotPresent;
}

vk::Result FVulkanCore::ObtainPhysicalDeviceSurfaceFormats()
{
    try
    {
        _AvailableSurfaceFormats = _PhysicalDevice.getSurfaceFormatsKHR(_Surface);
    }
    catch (const vk::SystemError& e)
    {
        NpgsCoreError("Failed to get surface formats: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }

    NpgsCoreInfo("Surface formats obtained successfully, {} formats found.", _AvailableSurfaceFormats.size());
    if (_AvailableSurfaceFormats.empty())
    {
        return vk::Result::eErrorFormatNotSupported;
    }
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::CreateSwapchainInternal(const vk::SwapchainCreateInfoKHR& CreateInfo,
                                                vk::SwapchainKHR& OutSwapchain,
                                                std::vector<vk::Image>& OutImages,
                                                std::vector<vk::ImageView>& OutImageViews)
{
    OutSwapchain = vk::SwapchainKHR();
    OutImages.clear();
    OutImageViews.clear();

    vk::SwapchainKHR NewSwapchain;
    std::vector<vk::Image> NewImages;
    std::vector<vk::ImageView> NewImageViews;
    try
    {
        NewSwapchain = _Device.createSwapchainKHR(CreateInfo);
        NewImages = _Device.getSwapchainImagesKHR(NewSwapchain);
        vk::ImageViewCreateInfo ImageViewCreateInfo = vk::ImageViewCreateInfo()
            .setViewType(vk::ImageViewType::e2D)
            .setFormat(CreateInfo.imageFormat)
            .setSubresourceRange({ vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1 });
        for (const auto& Image : NewImages)
        {
            ImageViewCreateInfo.setImage(Image);
            NewImageViews.push_back(_Device.createImageView(ImageViewCreateInfo));
        }
    }
    catch (const vk::SystemError& e)
    {
        for (const auto View : NewImageViews)
        {
            _Device.destroyImageView(View);
        }
        if (NewSwapchain)
        {
            _Device.destroySwapchainKHR(NewSwapchain);
        }
        NpgsCoreError("Failed to create swapchain/images/image views: {}", e.what());
        return static_cast<vk::Result>(e.code().value());
    }
    OutSwapchain = NewSwapchain;
    OutImages = std::move(NewImages);
    OutImageViews = std::move(NewImageViews);
    return vk::Result::eSuccess;
}

vk::Result FVulkanCore::InitializeVmaAllocator()
{
    VmaAllocatorCreateInfo AllocatorCreateInfo
    {
        .flags          = 0,
        .physicalDevice = _PhysicalDevice,
        .device         = _Device,
        .instance       = _Instance,
        .vulkanApiVersion = VK_API_VERSION_1_4,
    };

    if (vk::Result Result = static_cast<vk::Result>(vmaCreateAllocator(&AllocatorCreateInfo, &_VmaAllocator));
        Result != vk::Result::eSuccess)
    {
        NpgsCoreError("Failed to create VMA allocator: {}", vk::to_string(Result));
        return Result;
    }

    NpgsCoreInfo("VMA allocator created successfully.");
    return vk::Result::eSuccess;
}

_GRAPHICS_END
_RUNTIME_END
_NPGS_END
