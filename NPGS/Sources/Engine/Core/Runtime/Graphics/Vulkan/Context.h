#pragma once

// #include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <magic_enum/magic_enum.hpp>
#include <vk_mem_alloc.h>
#include <vulkan/vulkan_handles.hpp>

#include "Engine/Core/Base/Base.h"
#include "Engine/Core/Runtime/Graphics/Vulkan/Core.h"
#include "Engine/Core/Runtime/Graphics/Vulkan/Wrappers.h"

_NPGS_BEGIN
_RUNTIME_BEGIN
_GRAPHICS_BEGIN

class FVulkanContext
{
public:
    enum class ECallbackType
    {
        kCreateSwapchain,
        kDestroySwapchain,
        kCreateDevice,
        kDestroyDevice
    };

public:
    // Callbacks run synchronously in registration order. Swapchain creation
    // callbacks run after installation. Creation/rebuild callback exceptions
    // propagate without rolling back state or completing the remaining
    // callbacks; they are not retryable WSI results, and the caller must not
    // acquire or present afterward. ReleaseSurface and Shutdown catch and log
    // cleanup callback exceptions and continue cleanup.
    // Destroy callbacks must tolerate resources not yet created or already freed.
    // Swapchain callbacks must not add or remove callbacks or re-enter the WSI
    // lifecycle (including CreateDevice, RecreateDevice, SetSurfaceFormat,
    // CreateSwapchain, RecreateSwapchain, ReleaseSurface, and Shutdown); they
    // run while the core operation owns the callback lists and WSI state.
    void AddCreateDeviceCallback(const std::string& Name, const std::function<void()>& Callback);
    void AddDestroyDeviceCallback(const std::string& Name, const std::function<void()>& Callback);
    void AddCreateSwapchainCallback(const std::string& Name, const std::function<void()>& Callback);
    void AddDestroySwapchainCallback(const std::string& Name, const std::function<void()>& Callback);
    void RemoveCreateDeviceCallback(const std::string& Name);
    void RemoveDestroyDeviceCallback(const std::string& Name);
    void RemoveCreateSwapchainCallback(const std::string& Name);
    void RemoveDestroySwapchainCallback(const std::string& Name);
    // Tracks this callback for explicit removal by RemoveRegisteredCallbacks.
    // It is not scope-bound. Keep referenced objects alive for any operation
    // that could invoke it, or remove the registrations before that operation.
    void RegisterAutoRemovedCallbacks(ECallbackType Type, const std::string& Name, const std::function<void()>& Callback);
    void RemoveRegisteredCallbacks();

    void AddInstanceLayer(const char* Layer);
    void SetInstanceLayers(const std::vector<const char*>& Layers);
    void AddInstanceExtension(const char* Extension);
    void SetInstanceExtensions(const std::vector<const char*>& Extensions);
    void AddDeviceExtension(const char* Extension);
    void SetDeviceExtensions(const std::vector<const char*>& Extensions);
    vk::Result CheckInstanceLayers();
    vk::Result CheckInstanceExtensions(const std::string& Layer);
    vk::Result CheckDeviceExtensions();

    // Initial WSI setup: CreateInstance, SetSurface with a surface created from
    // that instance, CreateDevice, then CreateSwapchain.
    vk::Result CreateInstance(vk::InstanceCreateFlags Flags = {});
    vk::Result CreateDevice(std::uint32_t PhysicalDeviceIndex = 0, vk::DeviceCreateFlags Flags = {});
    vk::Result RecreateDevice(std::uint32_t PhysicalDeviceIndex = 0, vk::DeviceCreateFlags Flags = {});
    // Terminal, idempotent teardown; returns the first cleanup error.
    vk::Result Shutdown() noexcept;
    bool IsShutdown() const noexcept;
    // Takes ownership of the surface. Keep the native window and display alive
    // until ReleaseSurface or Shutdown completes; do not destroy the surface
    // separately. Release the old surface before replacing it. Recreate the
    // device if the selected queue cannot present to the new surface.
    void       SetSurface(vk::SurfaceKHR Surface);
    // Releases the swapchain and surface and clears their cached state,
    // keeping the device alive. Returns the first cleanup error.
    vk::Result ReleaseSurface() noexcept;
    // Framebuffer pixels, not logical window coordinates.
    void       SetFramebufferSize(vk::Extent2D Extent);
    // Selects a negotiated SDR/HDR format and rebuilds with the same rules as
    // RecreateSwapchain. eUndefined tries the cached formats for that color space.
    // Retry eNotReady/eErrorOutOfDateKHR once drawable with the original request.
    // A non-success vk::Result leaves the last installed configuration unchanged;
    // the previous chain is retired only if passed to vkCreateSwapchainKHR.
    // A creation callback exception does not roll back installation; do not retry
    // it as a WSI result or continue acquiring or presenting.
    vk::Result SetSurfaceFormat(const vk::SurfaceFormatKHR& SurfaceFormat);
    // Cached choices after initial swapchain creation, not live surface queries.
    // They stay fixed across resize and mode switches until WSI is released or
    // the device is recreated/shut down. SDR is eUndefined unless a format
    // satisfies both swapchain output and SDR scene requirements for the
    // installed surface. An HDR color space is nullopt unless it has a cached
    // format satisfying the swapchain, RGBA16F scene, and UI layer requirements
    // (the SDR format when available, otherwise RGBA8 UNORM).
    vk::SurfaceFormatKHR GetSdrSurfaceFormat() const;
    std::optional<vk::SurfaceFormatKHR> GetHdrSurfaceFormat(vk::ColorSpaceKHR ColorSpace) const;
    // Negotiates formats against current surface capabilities and installs the
    // initial swapchain. Requires no installed configuration. Retry
    // eNotReady/eErrorOutOfDateKHR once drawable; retries negotiate again and
    // do not rely on partially installed cached choices.
    vk::Result CreateSwapchain(vk::Extent2D Extent, bool bLimitFps = true, vk::SwapchainCreateFlagsKHR Flags = {});
    // Requires an installed configuration. Retry eNotReady/eErrorOutOfDateKHR
    // once drawable, even if the failed rebuild retired the previous chain;
    // retries rebuild the last installed configuration, not a failed
    // SetSurfaceFormat request.
    vk::Result RecreateSwapchain();

    vk::Result ExecuteGraphicsCommands(vk::CommandBuffer CommandBuffer) const;
    vk::Result ExecuteGraphicsCommands(const FVulkanCommandBuffer& CommandBuffer) const;
    vk::Result ExecutePresentCommands(vk::CommandBuffer CommandBuffer) const;
    vk::Result ExecutePresentCommands(const FVulkanCommandBuffer& CommandBuffer) const;
    vk::Result ExecuteComputeCommands(vk::CommandBuffer CommandBuffer) const;
    vk::Result ExecuteComputeCommands(const FVulkanCommandBuffer& CommandBuffer) const;
    vk::Result SubmitCommandBufferToGraphics(const vk::SubmitInfo& SubmitInfo, vk::Fence Fence) const;
    vk::Result SubmitCommandBufferToGraphics(const vk::SubmitInfo& SubmitInfo, const FVulkanFence* Fence) const;
    vk::Result SubmitCommandBufferToGraphics(vk::CommandBuffer Buffer, vk::Fence Fence) const;
    vk::Result SubmitCommandBufferToGraphics(const FVulkanCommandBuffer& Buffer, const FVulkanFence* Fence) const;

    vk::Result SubmitCommandBufferToGraphics(vk::CommandBuffer Buffer, vk::Semaphore WaitSemaphore, vk::Semaphore SignalSemaphore,
                                             vk::Fence Fence, vk::PipelineStageFlags Flags = vk::PipelineStageFlagBits::eColorAttachmentOutput) const;

    vk::Result SubmitCommandBufferToGraphics(const FVulkanCommandBuffer& Buffer, const FVulkanSemaphore* WaitSemaphore,
                                             const FVulkanSemaphore* SignalSemaphore, const FVulkanFence* Fence,
                                             vk::PipelineStageFlags Flags = vk::PipelineStageFlagBits::eColorAttachmentOutput) const;

    vk::Result SubmitCommandBufferToPresent(const vk::SubmitInfo& SubmitInfo, vk::Fence Fence) const;
    vk::Result SubmitCommandBufferToPresent(const vk::SubmitInfo& SubmitInfo, const FVulkanFence* Fence) const;
    vk::Result SubmitCommandBufferToPresent(vk::CommandBuffer Buffer, vk::Fence Fence) const;
    vk::Result SubmitCommandBufferToPresent(const FVulkanCommandBuffer& Buffer, const FVulkanFence* Fence) const;

    vk::Result SubmitCommandBufferToPresent(vk::CommandBuffer Buffer, vk::Semaphore WaitSemaphore,
                                            vk::Semaphore SignalSemaphore, vk::Fence Fence) const;

    vk::Result SubmitCommandBufferToPresent(const FVulkanCommandBuffer& Buffer, const FVulkanSemaphore* WaitSemaphore,
                                            const FVulkanSemaphore* SignalSemaphore, const FVulkanFence* Fence) const;

    vk::Result SubmitCommandBufferToCompute(const vk::SubmitInfo& SubmitInfo, vk::Fence Fence) const;
    vk::Result SubmitCommandBufferToCompute(const vk::SubmitInfo& SubmitInfo, const FVulkanFence* Fence) const;
    vk::Result SubmitCommandBufferToCompute(vk::CommandBuffer Buffer, vk::Fence Fence) const;
    vk::Result SubmitCommandBufferToCompute(const FVulkanCommandBuffer& Buffer, const FVulkanFence* Fence) const;

    vk::Result SubmitCommandBufferToCompute(vk::CommandBuffer Buffer, vk::Semaphore WaitSemaphore, vk::Semaphore SignalSemaphore,
                                            vk::Fence Fence, vk::PipelineStageFlags Flags = vk::PipelineStageFlagBits::eComputeShader) const;

    vk::Result SubmitCommandBufferToCompute(const FVulkanCommandBuffer& Buffer, const FVulkanSemaphore* WaitSemaphore,
                                            const FVulkanSemaphore* SignalSemaphore, const FVulkanFence* Fence,
                                            vk::PipelineStageFlags Flags = vk::PipelineStageFlagBits::eComputeShader) const;

    vk::Result TransferImageOwnershipToPresent(vk::CommandBuffer PresentCommandBuffer) const;
    vk::Result TransferImageOwnershipToPresent(const FVulkanCommandBuffer& PresentCommandBuffer) const;

    // Requires an installed swapchain whose creation callbacks all completed.
    vk::Result SwapImage(vk::Semaphore Semaphore);
    vk::Result SwapImage(const FVulkanSemaphore& Semaphore);
    vk::Result PresentImage(const vk::PresentInfoKHR& PresentInfo);
    // Presents an acquired image from the current swapchain; same prerequisites as SwapImage.
    vk::Result PresentImage(vk::Semaphore Semaphore);
    vk::Result PresentImage(const FVulkanSemaphore& Semaphore);
    vk::Result WaitIdle() const;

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
    // Last installed swapchain configuration, even if a failed rebuild retired
    // that chain and GetSwapchain() is empty. A failed or retryable
    // SetSurfaceFormat request does not change it until installation succeeds.
    // A creation callback can still fail after installation. ReleaseSurface,
    // RecreateDevice and Shutdown clear it.
    const vk::SwapchainCreateInfoKHR& GetSwapchainCreateInfo() const;

    std::uint32_t GetAvailablePhysicalDeviceCount() const;
    std::uint32_t GetAvailableSurfaceFormatCount() const;
    std::uint32_t GetSwapchainImageCount() const;
    std::uint32_t GetSwapchainImageViewCount() const;
    vk::SampleCountFlagBits GetMaxUsableSampleCount() const;

    vk::PhysicalDevice GetAvailablePhysicalDevice(std::uint32_t Index) const;
    vk::Format GetAvailableSurfaceFormat(std::uint32_t Index) const;
    vk::ColorSpaceKHR GetAvailableSurfaceColorSpace(std::uint32_t Index) const;
    vk::Image GetSwapchainImage(std::uint32_t Index) const;
    vk::ImageView GetSwapchainImageView(std::uint32_t Index) const;

    std::uint32_t GetGraphicsQueueFamilyIndex() const;
    std::uint32_t GetPresentQueueFamilyIndex() const;
    std::uint32_t GetComputeQueueFamilyIndex() const;
    std::uint32_t GetCurrentImageIndex() const;
    
    // Shared command buffer. The caller must serialize recording and submission
    // through completion before another caller can reuse it.
    const FVulkanCommandBuffer& GetTransferCommandBuffer() const;
    const FVulkanCommandBuffer& GetPresentCommandBuffer() const;
    const FVulkanCommandPool& GetGraphicsCommandPool() const;
    const FVulkanCommandPool& GetPresentCommandPool() const;
    const FVulkanCommandPool& GetComputeCommandPool() const;

    // const vk::FormatProperties& GetFormatProperties(vk::Format Format) const;

    std::uint32_t GetApiVersion() const;

    static FVulkanContext* GetClassInstance();

private:
    FVulkanContext();
    FVulkanContext(const FVulkanContext&) = delete;
    FVulkanContext(FVulkanContext&&)      = delete;
    ~FVulkanContext();

    FVulkanContext& operator=(const FVulkanContext&) = delete;
    FVulkanContext& operator=(FVulkanContext&&)      = delete;

    void TransferImageOwnershipToPresentImpl(vk::CommandBuffer PresentCommandBuffer) const;

private:
    FVulkanCore* _VulkanCore;
    bool         _bShutdown{ false };
    vk::Result   _ShutdownResult{ vk::Result::eSuccess };

    std::vector<std::pair<ECallbackType, std::string>>                     _AutoRemovedCallbacks;
    // std::array<vk::FormatProperties, magic_enum::enum_count<vk::Format>()> _FormatProperties;

    std::unique_ptr<FVulkanCommandPool>    _GraphicsCommandPool;
    std::unique_ptr<FVulkanCommandPool>    _PresentCommandPool;
    std::unique_ptr<FVulkanCommandPool>    _ComputeCommandPool;
    std::unique_ptr<FVulkanCommandBuffer>  _TransferCommandBuffer;
    std::unique_ptr<FVulkanCommandBuffer>  _PresentCommandBuffer;
};

_GRAPHICS_END
_RUNTIME_END
_NPGS_END

#include "Context.inl"
