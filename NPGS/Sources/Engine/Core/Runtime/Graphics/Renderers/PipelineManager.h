#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <vulkan/vulkan_handles.hpp>

#include "Engine/Core/Base/Base.h"
#include "Engine/Core/Runtime/Graphics/Vulkan/Wrappers.h"

_NPGS_BEGIN
_RUNTIME_BEGIN
_GRAPHICS_BEGIN

class FPipelineManager
{
private:
    enum class EPipelineType
    {
        kGraphics,
        kCompute
    };

public:
    // The cached create info borrows pNext and its data, and reuses the shader
    // asset's module handles. Keep both alive through the last rebuild callback.
    void CreateGraphicsPipeline(const std::string& PipelineName, const std::string& ShaderName,
                                FGraphicsPipelineCreateInfoPack& GraphicsPipelineCreateInfoPack);

    void CreateComputePipeline(const std::string& PipelineName, const std::string& ShaderName,
                               vk::ComputePipelineCreateInfo* ComputePipelineCreateInfo = nullptr);

    void RemovePipeline(const std::string& Name);
    // The caller must wait for GPU work before releasing the cached handles.
    void ClearResources();
    vk::PipelineLayout GetPipelineLayout(const std::string& Name) const;
    vk::Pipeline GetPipeline(const std::string& Name) const;

    static FPipelineManager* GetInstance();

private:
    FPipelineManager();
    FPipelineManager(const FPipelineManager&) = delete;
    FPipelineManager(FPipelineManager&&)      = delete;
    ~FPipelineManager()                       = default;

    FPipelineManager& operator=(const FPipelineManager&) = delete;
    FPipelineManager& operator=(FPipelineManager&&)      = delete;

    void RegisterCallback(const std::string& Name, EPipelineType Type);

private:
    std::unordered_map<std::string, FGraphicsPipelineCreateInfoPack> _GraphicsPipelineCreateInfoPacks;
    std::unordered_map<std::string, vk::ComputePipelineCreateInfo>   _ComputePipelineCreateInfos;
    std::unordered_map<std::string, FVulkanPipelineLayout>           _PipelineLayouts;
    std::unordered_map<std::string, FVulkanPipeline>                 _Pipelines;
    // Declared last so retained callbacks expire before the containers destruct.
    std::shared_ptr<void> _CallbackLifetime{ std::make_shared<int>(0) };
};

_GRAPHICS_END
_RUNTIME_END
_NPGS_END

#include "PipelineManager.inl"
