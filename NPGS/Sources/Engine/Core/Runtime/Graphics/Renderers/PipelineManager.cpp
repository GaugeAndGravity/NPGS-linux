#include "PipelineManager.h"

#include <algorithm>
#include <format>
#include <functional>
#include <stdexcept>
#include <utility>

#include <vulkan/vulkan_to_string.hpp>

#include "Engine/Core/Runtime/AssetLoaders/AssetManager.h"
#include "Engine/Core/Runtime/AssetLoaders/Shader.h"
#include "Engine/Core/Runtime/Graphics/Vulkan/Context.h"

_NPGS_BEGIN
_RUNTIME_BEGIN
_GRAPHICS_BEGIN

namespace
{
    void CheckPipelineLayoutValid(const FVulkanPipelineLayout& Layout, const std::string& PipelineName)
    {
        const vk::Result Status = Layout.GetStatus();
        if (Status != vk::Result::eSuccess || !Layout.IsValid())
        {
            throw std::runtime_error(std::format(
                "Failed to create pipeline layout for pipeline '{}': {}",
                PipelineName, Status != vk::Result::eSuccess ? vk::to_string(Status) : "null handle"));
        }
    }

    void CheckPipelineValid(const FVulkanPipeline& Pipeline, const char* Type, const std::string& PipelineName)
    {
        const vk::Result Status = Pipeline.GetStatus();
        if (Status != vk::Result::eSuccess || !Pipeline.IsValid())
        {
            throw std::runtime_error(std::format(
                "Failed to create {} pipeline '{}': {}",
                Type, PipelineName, Status != vk::Result::eSuccess ? vk::to_string(Status) : "null handle"));
        }
    }
}

FPipelineManager::FPipelineManager()
{
    const std::weak_ptr<void> Lifetime = _CallbackLifetime;
    FVulkanContext::GetClassInstance()->AddDestroyDeviceCallback("ClearPipelineManagerResources", [this, Lifetime]()
    {
        // Explicit Core shutdown invokes and removes this callback while the
        // device is alive. The token also guards against late static teardown.
        if (const auto Guard = Lifetime.lock())
        {
            ClearResources();
        }
    });
}

void FPipelineManager::ClearResources()
{
    _Pipelines.clear();
    _PipelineLayouts.clear();
    _GraphicsPipelineCreateInfoPacks.clear();
    _ComputePipelineCreateInfos.clear();
}

void FPipelineManager::CreateGraphicsPipeline(const std::string& PipelineName, const std::string& ShaderName,
                                              FGraphicsPipelineCreateInfoPack& GraphicsPipelineCreateInfoPack)
{
    auto* VulkanContext = FVulkanContext::GetClassInstance();
    auto* AssetManager  = Asset::FAssetManager::GetInstance();
    auto* Shader        = AssetManager->GetAsset<Asset::FShader>(ShaderName);

    VulkanContext->WaitIdle();

    if (ShaderName == "")
    {
        GraphicsPipelineCreateInfoPack.Update();
        FVulkanPipelineLayout PipelineLayout(GraphicsPipelineCreateInfoPack.GraphicsPipelineCreateInfo.layout, "Pipeline layout");
        CheckPipelineLayoutValid(PipelineLayout, PipelineName);

        FVulkanPipeline Pipeline(GraphicsPipelineCreateInfoPack);
        CheckPipelineValid(Pipeline, "graphics", PipelineName);

        _PipelineLayouts.emplace(PipelineName, std::move(PipelineLayout));
        _Pipelines.emplace(PipelineName, std::move(Pipeline));

        RegisterCallback(PipelineName, EPipelineType::kGraphics);

        return;
    }

    vk::PipelineLayoutCreateInfo PipelineLayoutCreateInfo;
    auto NativeArray = Shader->GetDescriptorSetLayouts();
    PipelineLayoutCreateInfo.setSetLayouts(NativeArray);
    auto PushConstantRanges = Shader->GetPushConstantRanges();
    PipelineLayoutCreateInfo.setPushConstantRanges(PushConstantRanges);

    FVulkanPipelineLayout PipelineLayout(PipelineLayoutCreateInfo);
    CheckPipelineLayoutValid(PipelineLayout, PipelineName);
    GraphicsPipelineCreateInfoPack.GraphicsPipelineCreateInfo.setLayout(*PipelineLayout);
    GraphicsPipelineCreateInfoPack.ShaderStages = Shader->CreateShaderStageCreateInfo();

    GraphicsPipelineCreateInfoPack.VertexInputBindings.clear();
    GraphicsPipelineCreateInfoPack.VertexInputBindings.append_range(Shader->GetVertexInputBindings());
    GraphicsPipelineCreateInfoPack.VertexInputAttributes.clear();
    GraphicsPipelineCreateInfoPack.VertexInputAttributes.append_range(Shader->GetVertexInputAttributes());
    GraphicsPipelineCreateInfoPack.Update();

    FVulkanPipeline Pipeline(GraphicsPipelineCreateInfoPack);
    CheckPipelineValid(Pipeline, "graphics", PipelineName);

    _PipelineLayouts.emplace(PipelineName, std::move(PipelineLayout));
    _GraphicsPipelineCreateInfoPacks.emplace(PipelineName, GraphicsPipelineCreateInfoPack);
    _Pipelines.emplace(PipelineName, std::move(Pipeline));

    RegisterCallback(PipelineName, EPipelineType::kGraphics);
}

void FPipelineManager::CreateComputePipeline(const std::string& PipelineName, const std::string& ShaderName,
                                             vk::ComputePipelineCreateInfo* ComputePipelineCreateInfo)
{
    auto* VulkanContext = FVulkanContext::GetClassInstance();
    auto* AssetManager  = Asset::FAssetManager::GetInstance();
    auto* Shader        = AssetManager->GetAsset<Asset::FShader>(ShaderName);

    VulkanContext->WaitIdle();

    if (ShaderName == "" && ComputePipelineCreateInfo != nullptr)
    {
        FVulkanPipelineLayout PipelineLayout(ComputePipelineCreateInfo->layout, "Pipeline layout");
        CheckPipelineLayoutValid(PipelineLayout, PipelineName);

        FVulkanPipeline Pipeline(*ComputePipelineCreateInfo);
        CheckPipelineValid(Pipeline, "compute", PipelineName);

        _PipelineLayouts.emplace(PipelineName, std::move(PipelineLayout));
        _Pipelines.emplace(PipelineName, std::move(Pipeline));

        RegisterCallback(PipelineName, EPipelineType::kCompute);

        return;
    }

    vk::ComputePipelineCreateInfo DefaultCreateInfo;
    if (!ComputePipelineCreateInfo)
        ComputePipelineCreateInfo = &DefaultCreateInfo;

    vk::PipelineLayoutCreateInfo PipelineLayoutCreateInfo;
    auto NativeArray = Shader->GetDescriptorSetLayouts();
    PipelineLayoutCreateInfo.setSetLayouts(NativeArray);
    auto PushConstantRanges = Shader->GetPushConstantRanges();
    PipelineLayoutCreateInfo.setPushConstantRanges(PushConstantRanges);

    FVulkanPipelineLayout PipelineLayout(PipelineLayoutCreateInfo);
    CheckPipelineLayoutValid(PipelineLayout, PipelineName);
    ComputePipelineCreateInfo->setLayout(*PipelineLayout);
    ComputePipelineCreateInfo->setStage(Shader->CreateShaderStageCreateInfo().front());

    FVulkanPipeline Pipeline(*ComputePipelineCreateInfo);
    CheckPipelineValid(Pipeline, "compute", PipelineName);

    _PipelineLayouts.emplace(PipelineName, std::move(PipelineLayout));
    _ComputePipelineCreateInfos.emplace(PipelineName, *ComputePipelineCreateInfo);
    _Pipelines.emplace(PipelineName, std::move(Pipeline));

    RegisterCallback(PipelineName, EPipelineType::kCompute);
}

void FPipelineManager::RemovePipeline(const std::string& Name)
{
    _Pipelines.erase(Name);
}

FPipelineManager* FPipelineManager::GetInstance()
{
    static FPipelineManager kInstance;
    return &kInstance;
}

void FPipelineManager::RegisterCallback(const std::string& Name, EPipelineType Type)
{
    auto VulkanContext = FVulkanContext::GetClassInstance();
    std::function<void()> CreatePipeline;
    std::function<void()> DestroyPipeline;

    if (Type == EPipelineType::kGraphics)
    {
        CreatePipeline = [this, Name, VulkanContext]() -> void
        {
            VulkanContext->WaitIdle();

            auto& SwapchainExtent = VulkanContext->GetSwapchainCreateInfo().imageExtent;
            auto& PipelineCreateInfoPack = _GraphicsPipelineCreateInfoPacks.at(Name);

            if (PipelineCreateInfoPack.DynamicStates.empty())
            {
                vk::Viewport Viewport(0.0f, static_cast<float>(SwapchainExtent.height),
                                      static_cast<float>(SwapchainExtent.width), -static_cast<float>(SwapchainExtent.height),
                                      0.0f, 1.0f);

                PipelineCreateInfoPack.Viewports.clear();
                PipelineCreateInfoPack.Viewports.push_back(Viewport);

                vk::Rect2D Scissor(vk::Offset2D(), SwapchainExtent);

                PipelineCreateInfoPack.Scissors.clear();
                PipelineCreateInfoPack.Scissors.push_back(Scissor);
            }

            PipelineCreateInfoPack.Update();

            _Pipelines.erase(Name);
            FVulkanPipeline Pipeline(PipelineCreateInfoPack);
            CheckPipelineValid(Pipeline, "graphics", Name);
            _Pipelines.emplace(Name, std::move(Pipeline));
        };

        DestroyPipeline = [this, Name]() -> void
        {
            _Pipelines.erase(Name);
        };
    }
    else
    {
        CreatePipeline  = []() -> void {};
        DestroyPipeline = []() -> void {};
    }

    VulkanContext->RegisterAutoRemovedCallbacks(FVulkanContext::ECallbackType::kCreateSwapchain, Name, CreatePipeline);
    VulkanContext->RegisterAutoRemovedCallbacks(FVulkanContext::ECallbackType::kDestroySwapchain, Name, DestroyPipeline);
}

_GRAPHICS_END
_RUNTIME_END
_NPGS_END
