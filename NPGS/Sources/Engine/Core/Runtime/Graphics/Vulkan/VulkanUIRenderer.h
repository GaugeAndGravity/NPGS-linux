// VulkanUIRenderer.h
#pragma once

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>

#include "Engine/Core/Runtime/Graphics/Vulkan/Context.h"
#include "Engine/Core/Runtime/Graphics/Vulkan/Resources.h"
#include "Engine/Core/System/UI/UIFontRendering.h"

_NPGS_BEGIN
_RUNTIME_BEGIN
_GRAPHICS_BEGIN

class FVulkanUIRenderer
{
public:
    FVulkanUIRenderer();
    ~FVulkanUIRenderer();

    // Uses dynamic rendering into the caller's UI color attachment format,
    // which stays fixed until Shutdown. Initialize does not reconfigure it.
    bool Initialize(GLFWwindow* window, vk::Format colorAttachmentFormat);
    void Shutdown();

    void BeginFrame();
    void EndFrame();
    void Render(vk::CommandBuffer commandBuffer);


    ImTextureID AddTexture(vk::ImageView imageView, vk::ImageLayout layout);

    // Transfers ownership of a descriptor returned by this renderer's AddTexture;
    // do not pass borrowed texture IDs. Frees the previously owned blur descriptor.
    // Before replacing/clearing, the caller must ensure no in-flight GPU work
    // uses the old descriptor (e.g. wait idle during swapchain reconstruction).
    // A nonzero ID requires a live initialized backend. Zero clears the blur.
    void SetBlurTexture(ImTextureID texture);
private:
    void CreateDescriptorPool();
    void CleanupDescriptorPool();

private:
    bool _initialized = false;
    bool _glfwInitialized = false;
    bool _vulkanInitialized = false;
    ImGuiContext* _imguiContext = nullptr;
    VkFormat _colorAttachmentFormat = VK_FORMAT_UNDEFINED;
    ImTextureID _blurTexture = 0; // Only this explicitly transferred ID is owned.
    System::UI::FUIFontTextureLimits _fontTextureLimits{};
    vk::DescriptorPool _descriptorPool;
    FVulkanContext* _context = nullptr;
};

_GRAPHICS_END
_RUNTIME_END
_NPGS_END
