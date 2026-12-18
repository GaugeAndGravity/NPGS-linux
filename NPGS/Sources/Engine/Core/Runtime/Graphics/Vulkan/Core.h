#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <vk_mem_alloc.h>
#include <vulkan/vulkan_handles.hpp>
#include "Engine/Core/Base/Base.h"

_NPGS_BEGIN
_RUNTIME_BEGIN
_GRAPHICS_BEGIN

class FVulkanCore
{
private:
    struct FQueueFamilyIndicesComplex
    {
        std::uint32_t GraphicsQueueFamilyIndex{ vk::QueueFamilyIgnored };
        std::uint32_t PresentQueueFamilyIndex{ vk::QueueFamilyIgnored };
        std::uint32_t ComputeQueueFamilyIndex{ vk::QueueFamilyIgnored };
    };

public:
    // Swapchain callbacks must not modify callback registration or re-enter
    // the WSI lifecycle; they run while WSI state and callback lists are owned
    // by Core.
    void AddCreateDeviceCallback(const std::string& Name, const std::function<void()>& Callback);
    void AddDestroyDeviceCallback(const std::string& Name, const std::function<void()>& Callback);
    void AddCreateSwapchainCallback(const std::string& Name, const std::function<void()>& Callback);
    void AddDestroySwapchainCallback(const std::string& Name, const std::function<void()>& Callback);
    void RemoveCreateDeviceCallback(const std::string& Name);
    void RemoveDestroyDeviceCallback(const std::string& Name);
    void RemoveCreateSwapchainCallback(const std::string& Name);
    void RemoveDestroySwapchainCallback(const std::string& Name);

    void AddInstanceLayer(const char* Layer);
    void SetInstanceLayers(const std::vector<const char*>& Layers);
    void AddInstanceExtension(const char* Extension);
    void SetInstanceExtensions(const std::vector<const char*>& Extensions);
    void AddDeviceExtension(const char* Extension);
    void SetDeviceExtensions(const std::vector<const char*>& Extensions);
    vk::Result CheckInstanceLayers();
    vk::Result CheckInstanceExtensions(const std::string& Layer);
    vk::Result CheckDeviceExtensions();

    vk::Result CreateInstance(vk::InstanceCreateFlags Flags);
    vk::Result CreateDevice(std::uint32_t PhysicalDeviceIndex, vk::DeviceCreateFlags Flags);
    vk::Result RecreateDevice(std::uint32_t PhysicalDeviceIndex, vk::DeviceCreateFlags Flags);
    // Terminal, explicit teardown before main returns / layer globals disappear.
    vk::Result Shutdown() noexcept;
    bool IsShutdown() const noexcept;
    // Takes ownership. Keep the native window/display alive through release.
    void SetSurface(vk::SurfaceKHR Surface);
    // Call before destroying the native window/display. Keeps device/VMA alive.
    vk::Result ReleaseSurface() noexcept;
    // Framebuffer pixels, not logical window coordinates. Zero suspends WSI.
    void SetFramebufferSize(vk::Extent2D Extent);
    // On eNotReady/eErrorOutOfDateKHR, retry this call with the original request.
    // A non-success vk::Result retains the installed configuration for RecreateSwapchain;
    // the previous chain is retired only if passed to vkCreateSwapchainKHR.
    // A creation callback exception does not roll back installation and forbids further presentation.
    vk::Result SetSurfaceFormat(const vk::SurfaceFormatKHR& SurfaceFormat);
    // Returns a format usable for both the SDR swapchain output path and the
    // SDR scene/UI format requirements, or eUndefined when SDR is unavailable.
    vk::SurfaceFormatKHR GetSdrSurfaceFormat() const;
    // Returns the preferred format for the HDR color space satisfying the swapchain, RGBA16F scene,
    // and UI layer format requirements (the SDR format when available, otherwise
    // RGBA8 UNORM), or nullopt when HDR is unavailable.
    std::optional<vk::SurfaceFormatKHR> GetHdrSurfaceFormat(vk::ColorSpaceKHR ColorSpace) const;
    vk::Result CreateSwapchain(vk::Extent2D Extent, bool bLimitFps, vk::SwapchainCreateFlagsKHR Flags);
    // Retries rebuild the last installed configuration, even after a failed
    // rebuild retired the previous chain.
    vk::Result RecreateSwapchain();

    // SwapImage and the current-swapchain PresentImage overload require an
    // installed swapchain whose create callbacks have all completed normally.
    // Callback exceptions do not roll back installation or retirement, leave
    // the chain outside the normal WSI contract, and must not be retried as
    // ordinary vk::Result failures.
    vk::Result SwapImage(vk::Semaphore Semaphore);
    vk::Result PresentImage(const vk::PresentInfoKHR& PresentInfo);
    // Uses the current swapchain and acquired image; same prerequisites as SwapImage.
    vk::Result PresentImage(vk::Semaphore Semaphore);
    vk::Result WaitIdle() const;

    const std::vector<const char*>& GetInstanceLayers() const;
    const std::vector<const char*>& GetInstanceExtensions() const;
    const std::vector<const char*>& GetDeviceExtensions() const;

    vk::Instance GetInstance() const;
    vk::SurfaceKHR GetSurface() const;
    vk::PhysicalDevice GetPhysicalDevice() const;
    vk::Device GetDevice() const;
    vk::Queue GetGraphicsQueue() const;
    vk::Queue GetPresentQueue() const;
    vk::Queue GetComputeQueue() const;
    vk::SwapchainKHR GetSwapchain() const;
    VmaAllocator GetVmaAllocator() const;

    const vk::PhysicalDeviceProperties& GetPhysicalDeviceProperties() const;
    const vk::PhysicalDeviceMemoryProperties& GetPhysicalDeviceMemoryProperties() const;
    const vk::SwapchainCreateInfoKHR& GetSwapchainCreateInfo() const;

    std::uint32_t GetAvailablePhysicalDeviceCount() const;
    std::uint32_t GetAvailableSurfaceFormatCount() const;
    std::uint32_t GetSwapchainImageCount() const;
    std::uint32_t GetSwapchainImageViewCount() const;

    vk::PhysicalDevice GetAvailablePhysicalDevice(std::uint32_t Index) const;
    vk::Format GetAvailableSurfaceFormat(std::uint32_t Index) const;
    vk::ColorSpaceKHR GetAvailableSurfaceColorSpace(std::uint32_t Index) const;
    vk::Image GetSwapchainImage(std::uint32_t Index) const;
    vk::ImageView GetSwapchainImageView(std::uint32_t Index) const;

    std::uint32_t GetGraphicsQueueFamilyIndex() const;
    std::uint32_t GetPresentQueueFamilyIndex() const;
    std::uint32_t GetComputeQueueFamilyIndex() const;
    std::uint32_t GetCurrentImageIndex() const;

    std::uint32_t GetApiVersion() const;

    static FVulkanCore* GetClassInstance();

private:
    FVulkanCore();
    FVulkanCore(const FVulkanCore&) = delete;
    FVulkanCore(FVulkanCore&&)      = delete;
    ~FVulkanCore();

    FVulkanCore& operator=(const FVulkanCore&) = delete;
    FVulkanCore& operator=(FVulkanCore&&)      = delete;

    void AddElementChecked(const char* Element, std::vector<const char*>& Vector);

    vk::Result UseLatestApiVersion();
    vk::Result CreateDebugMessenger();
    vk::Result EnumeratePhysicalDevices();
    vk::Result DeterminePhysicalDevice(std::uint32_t Index, bool bEnableGraphicsQueue, bool bEnableComputeQueue);

    vk::Result ObtainQueueFamilyIndices(vk::PhysicalDevice PhysicalDevice, bool bEnableGraphicsQueue,
                                        bool bEnableComputeQueue, FQueueFamilyIndicesComplex& Indices);

    vk::Result ObtainPhysicalDeviceSurfaceFormats();
    vk::Result RecreateSwapchainInternal(const std::optional<vk::SurfaceFormatKHR>& OverrideSurfaceFormat);
    vk::Result CreateSwapchainInternal(const vk::SwapchainCreateInfoKHR& CreateInfo,
                                       vk::SwapchainKHR& OutSwapchain,
                                       std::vector<vk::Image>& OutImages,
                                       std::vector<vk::ImageView>& OutImageViews);
    vk::Result InitializeVmaAllocator();
    vk::Result ReleaseSurfaceInternal(bool bWaitForDevice) noexcept;

private:
    std::vector<std::pair<std::string, std::function<void()>>> _CreateDeviceCallbacks;
    std::vector<std::pair<std::string, std::function<void()>>> _DestroyDeviceCallbacks;
    std::vector<std::pair<std::string, std::function<void()>>> _CreateSwapchainCallbacks;
    std::vector<std::pair<std::string, std::function<void()>>> _DestroySwapchainCallbacks;

    std::vector<const char*>           _InstanceLayers;
    std::vector<const char*>           _InstanceExtensions;
    std::vector<const char*>           _DeviceExtensions;
    // Actual VK_EXT_swapchain_colorspace state of the created instance.
    // Recorded only when instance creation succeeds and cleared when the
    // instance is destroyed; later request-list edits do not affect it.
    bool                               _bSwapchainColorspaceEnabled{ false };

    std::vector<vk::PhysicalDevice>    _AvailablePhysicalDevices;
    std::vector<vk::SurfaceFormatKHR>  _AvailableSurfaceFormats;
    vk::SurfaceFormatKHR               _SdrSurfaceFormat{ vk::Format::eUndefined, vk::ColorSpaceKHR::eSrgbNonlinear };
    std::vector<vk::SurfaceFormatKHR> _HdrSurfaceFormats;
    std::vector<vk::Image>             _SwapchainImages;
    std::vector<vk::ImageView>         _SwapchainImageViews;

    vk::Instance                       _Instance;
    vk::DebugUtilsMessengerEXT         _DebugUtilsMessenger;
    vk::SurfaceKHR                     _Surface;
    vk::PhysicalDevice                 _PhysicalDevice;
    vk::Device                         _Device;
    vk::Queue                          _GraphicsQueue;
    vk::Queue                          _PresentQueue;
    vk::Queue                          _ComputeQueue;
    vk::SwapchainKHR                   _Swapchain;

    VmaAllocator                       _VmaAllocator{};

    vk::PhysicalDeviceProperties       _PhysicalDeviceProperties;
    vk::PhysicalDeviceMemoryProperties _PhysicalDeviceMemoryProperties;
    vk::SwapchainCreateInfoKHR		   _SwapchainCreateInfo;
    vk::Extent2D                       _SwapchainExtent;
    vk::Extent2D                       _FramebufferSize;

    std::uint32_t                      _GraphicsQueueFamilyIndex;
    std::uint32_t                      _PresentQueueFamilyIndex;
    std::uint32_t                      _ComputeQueueFamilyIndex;
    std::uint32_t                      _CurrentImageIndex;

    std::uint32_t                      _ApiVersion;
    bool                               _bValidationFailFast{ false };
    bool                               _bShuttingDown{ false };
    bool                               _bShutdown{ false };
    vk::Result                         _ShutdownResult{ vk::Result::eSuccess };
};

_GRAPHICS_END
_RUNTIME_END
_NPGS_END

#include "Core.inl"
