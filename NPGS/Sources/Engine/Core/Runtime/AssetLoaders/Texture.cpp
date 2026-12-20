#include "Texture.h"

#include <cmath>
#include <algorithm>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

#include <gli/gli.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/mat3x3.hpp>
#include <stb_image.h>

#include "Engine/Core/Runtime/AssetLoaders/GetAssetFullPath.h"
#include "Engine/Core/Runtime/Graphics/Vulkan/Context.h"
#include "Engine/Utils/Logger.h"

_NPGS_BEGIN
_RUNTIME_BEGIN
_ASSET_BEGIN

namespace
{
    void CheckTextureUpload(vk::Result Result, const char* Operation)
    {
        if (Result != vk::Result::eSuccess)
            throw std::runtime_error(std::format("{}: {}", Operation, vk::to_string(Result)));
    }

    void SubmitTextureUpload(const Graphics::FVulkanContext& Context, const Graphics::FVulkanCommandBuffer& CommandBuffer)
    {
        CheckTextureUpload(CommandBuffer.End(), "End texture upload commands");
        CheckTextureUpload(Context.ExecuteGraphicsCommands(CommandBuffer), "Execute texture upload commands");
    }

    enum class EPng16Kind { kNone, kRgb, kRgba };

    EPng16Kind DetectPng16(const std::string& Filename)
    {
        constexpr std::array<unsigned char, 16> PngIhdrPrefix{
            137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'
        };
        std::array<unsigned char, 26> Header{};
        std::ifstream File(Filename, std::ios::binary);
        if (!File.read(reinterpret_cast<char*>(Header.data()), Header.size()) ||
            !std::equal(PngIhdrPrefix.begin(), PngIhdrPrefix.end(), Header.begin()) ||
            Header[24] != 16)
        {
            return EPng16Kind::kNone;
        }
        if (Header[25] == 2)
            return EPng16Kind::kRgb;
        if (Header[25] == 6)
            return EPng16Kind::kRgba;
        return EPng16Kind::kNone;
    }

    // Inverse of kLinearSrgbToBt2020 in Common/ColorTransfer.glsl (D65).
    const glm::mat3 kLinearBt2020ToSrgb(
         1.660491002108434f, -0.124550474521591f, -0.018150763354905f,
        -0.587641138788548f,  1.132899897125960f, -0.100578898008008f,
        -0.072849863319886f, -0.008349422604369f,  1.118729661362913f);

    const auto& PqToLinear()
    {
        // SMPTE ST 2084 EOTF in scene-linear units, before conversion to FP16.
        static const auto Table = []
        {
            constexpr double M1 = 2610.0 / 16384.0;
            constexpr double M2 = 2523.0 / 32.0;
            constexpr double C1 = 3424.0 / 4096.0;
            constexpr double C2 = 2413.0 / 128.0;
            constexpr double C3 = 2392.0 / 128.0;
            std::array<float, 65536> Values{};
            for (std::size_t Code = 0; Code < Values.size(); ++Code)
            {
                const double Signal = std::pow(static_cast<double>(Code) / (Values.size() - 1), 1.0 / M2);
                const double Linear = 10000.0 * std::pow(std::max(Signal - C1, 0.0) / (C2 - C3 * Signal), 1.0 / M1);
                Values[Code] = static_cast<float>(Linear);
            }
            return Values;
        }();
        return Table;
    }

    std::uint32_t CalculateMipLevels(vk::Extent3D Extent)
    {
        return static_cast<std::uint32_t>(
            std::floor(std::log2(std::max(std::max(Extent.width, Extent.height), Extent.depth)))) + 1;
    }

    vk::Offset3D MipmapExtent(vk::Extent3D Extent, std::uint32_t MipLevel)
    {
        return vk::Offset3D(static_cast<std::int32_t>(std::max(1u, Extent.width  >> MipLevel)),
                            static_cast<std::int32_t>(std::max(1u, Extent.height >> MipLevel)),
                            static_cast<std::int32_t>(std::max(1u, Extent.depth  >> MipLevel)));
    }

    void CopyBufferToImage(const Graphics::FVulkanCommandBuffer& CommandBuffer, vk::Buffer SrcBuffer,
                           const Graphics::FImageMemoryBarrierParameterPack& SrcBarrier,
                           const Graphics::FImageMemoryBarrierParameterPack& DstBarrier,
                           const vk::BufferImageCopy& Region, vk::Image DstImage)
    {
        vk::ImageSubresourceRange ImageSubresourceRange(
            Region.imageSubresource.aspectMask,
            Region.imageSubresource.mipLevel,
            1,
            Region.imageSubresource.baseArrayLayer,
            Region.imageSubresource.layerCount
        );

        vk::ImageMemoryBarrier2 Barrier;
        vk::DependencyInfo DependencyInfo = vk::DependencyInfo()
            .setDependencyFlags(vk::DependencyFlagBits::eByRegion);

        if (SrcBarrier.kbEnable)
        {
            Barrier.setSrcStageMask(SrcBarrier.kPipelineStageFlags)
                   .setSrcAccessMask(SrcBarrier.kAccessFlags)
                   .setDstStageMask(vk::PipelineStageFlagBits2::eTransfer)
                   .setDstAccessMask(vk::AccessFlagBits2::eTransferWrite)
                   .setOldLayout(SrcBarrier.kImageLayout)
                   .setNewLayout(vk::ImageLayout::eTransferDstOptimal)
                   .setImage(DstImage)
                   .setSubresourceRange(ImageSubresourceRange);

            DependencyInfo.setImageMemoryBarriers(Barrier);

            CommandBuffer->pipelineBarrier2(DependencyInfo);
        }

        CommandBuffer->copyBufferToImage(SrcBuffer, DstImage, vk::ImageLayout::eTransferDstOptimal, Region);

        if (DstBarrier.kbEnable)
        {
            Barrier.setSrcStageMask(vk::PipelineStageFlagBits2::eTransfer)
                   .setSrcAccessMask(vk::AccessFlagBits2::eTransferWrite)
                   .setDstStageMask(DstBarrier.kPipelineStageFlags)
                   .setDstAccessMask(DstBarrier.kAccessFlags)
                   .setOldLayout(vk::ImageLayout::eTransferDstOptimal)
                   .setNewLayout(DstBarrier.kImageLayout);

            CommandBuffer->pipelineBarrier2(DependencyInfo);
        }
    }

    void BlitImage(const Graphics::FVulkanCommandBuffer& CommandBuffer, vk::Image SrcImage,
                   const Graphics::FImageMemoryBarrierParameterPack& SrcBarrier,
                   const Graphics::FImageMemoryBarrierParameterPack& DstBarrier,
                   const vk::ImageBlit& Region, vk::Filter Filter, vk::Image DstImage)
    {
        vk::ImageSubresourceRange SrcImageSubresourceRange(
            Region.srcSubresource.aspectMask,
            Region.srcSubresource.mipLevel,
            1,
            Region.srcSubresource.baseArrayLayer,
            Region.srcSubresource.layerCount
        );

        vk::ImageSubresourceRange DstImageSubresourceRange(
            Region.dstSubresource.aspectMask,
            Region.dstSubresource.mipLevel,
            1,
            Region.dstSubresource.baseArrayLayer,
            Region.dstSubresource.layerCount
        );

        if (SrcBarrier.kbEnable)
        {
            vk::ImageMemoryBarrier2 ConvertToTransferSrcBarrier(
                SrcBarrier.kPipelineStageFlags,
                SrcBarrier.kAccessFlags,
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferRead,
                SrcBarrier.kImageLayout,
                vk::ImageLayout::eTransferSrcOptimal,
                vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored,
                SrcImage,
                SrcImageSubresourceRange
            );

            vk::ImageMemoryBarrier2 ConvertToTransferDstBarrier(
                SrcBarrier.kPipelineStageFlags,
                SrcBarrier.kAccessFlags,
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferWrite,
                SrcBarrier.kImageLayout,
                vk::ImageLayout::eTransferDstOptimal,
                vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored,
                DstImage,
                DstImageSubresourceRange
            );

            std::array InitImageBarriers{ ConvertToTransferSrcBarrier, ConvertToTransferDstBarrier };

            vk::DependencyInfo InitTransferDependencyInfo = vk::DependencyInfo()
                .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                .setImageMemoryBarriers(InitImageBarriers);

            CommandBuffer->pipelineBarrier2(InitTransferDependencyInfo);
        }

        CommandBuffer->blitImage(SrcImage, vk::ImageLayout::eTransferSrcOptimal,
                                 DstImage, vk::ImageLayout::eTransferDstOptimal, Region, Filter);

        if (DstBarrier.kbEnable)
        {
            vk::ImageMemoryBarrier2 FinalBarrier(
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferWrite,
                DstBarrier.kPipelineStageFlags,
                DstBarrier.kAccessFlags,
                vk::ImageLayout::eTransferDstOptimal,
                DstBarrier.kImageLayout,
                vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored,
                DstImage,
                DstImageSubresourceRange
            );

            vk::DependencyInfo FinalDependencyInfo = vk::DependencyInfo()
                .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                .setImageMemoryBarriers(FinalBarrier);

            CommandBuffer->pipelineBarrier2(FinalDependencyInfo);
        }
    }

    void GenerateMipmaps(const Graphics::FVulkanCommandBuffer& CommandBuffer, vk::Image Image,
                         vk::Extent3D Extent, std::uint32_t MipLevels, std::uint32_t ArrayLayers,
                         vk::Filter Filter, const Graphics::FImageMemoryBarrierParameterPack& FinalBarrier,
                         std::vector<vk::ImageBlit>& Regions)
    {
        if (ArrayLayers > 1)
        {
            vk::ImageSubresourceRange InitialMipRange(vk::ImageAspectFlagBits::eColor, 0, 1, 0, ArrayLayers);

            vk::ImageMemoryBarrier2 InitImageBarrier(
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferWrite,
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferRead,
                vk::ImageLayout::eTransferDstOptimal,
                vk::ImageLayout::eTransferSrcOptimal,
                vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored,
                Image,
                InitialMipRange
            );

            vk::DependencyInfo InitDependencyInfo = vk::DependencyInfo()
                .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                .setImageMemoryBarriers(InitImageBarrier);

            CommandBuffer->pipelineBarrier2(InitDependencyInfo);

            for (std::uint32_t MipLevel = 1; MipLevel != MipLevels; ++MipLevel)
            {
                vk::Offset3D SrcExtent = MipmapExtent(Extent, MipLevel - 1);
                vk::Offset3D DstExtent = MipmapExtent(Extent, MipLevel);

                vk::ImageSubresourceRange CurrentMipRange(vk::ImageAspectFlagBits::eColor, MipLevel, 1, 0, ArrayLayers);

                vk::ImageMemoryBarrier2 ConvertToTransferDstBarrier(
                    vk::PipelineStageFlagBits2::eTransfer,
                    vk::AccessFlagBits2::eNone,
                    vk::PipelineStageFlagBits2::eTransfer,
                    vk::AccessFlagBits2::eTransferWrite,
                    vk::ImageLayout::eUndefined,
                    vk::ImageLayout::eTransferDstOptimal,
                    vk::QueueFamilyIgnored,
                    vk::QueueFamilyIgnored,
                    Image,
                    CurrentMipRange
                );

                vk::DependencyInfo ConvertToTransferDstDependencyInfo = vk::DependencyInfo()
                    .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                    .setImageMemoryBarriers(ConvertToTransferDstBarrier);

                CommandBuffer->pipelineBarrier2(ConvertToTransferDstDependencyInfo);

                for (std::uint32_t Layer = 0; Layer != ArrayLayers; ++Layer)
                {
                    Regions[Layer] = vk::ImageBlit(
                        vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, MipLevel - 1, Layer, 1),
                        { vk::Offset3D(0, 0, 0), SrcExtent },
                        vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, MipLevel,     Layer, 1),
                        { vk::Offset3D(0, 0, 0), DstExtent }
                    );
                }

                CommandBuffer->blitImage(Image, vk::ImageLayout::eTransferSrcOptimal,
                                         Image, vk::ImageLayout::eTransferDstOptimal, Regions, Filter);

                vk::ImageMemoryBarrier2 ConvertToTransferSrcBarrier(
                    vk::PipelineStageFlagBits2::eTransfer,
                    vk::AccessFlagBits2::eTransferWrite,
                    vk::PipelineStageFlagBits2::eTransfer,
                    vk::AccessFlagBits2::eTransferRead,
                    vk::ImageLayout::eTransferDstOptimal,
                    vk::ImageLayout::eTransferSrcOptimal,
                    vk::QueueFamilyIgnored,
                    vk::QueueFamilyIgnored,
                    Image,
                    CurrentMipRange
                );

                vk::DependencyInfo ConvertToTransferSrcDependencyInfo = vk::DependencyInfo()
                    .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                    .setImageMemoryBarriers(ConvertToTransferSrcBarrier);

                CommandBuffer->pipelineBarrier2(ConvertToTransferSrcDependencyInfo);
            }
        }
        else
        {
            Graphics::FImageMemoryBarrierParameterPack SrcBarrier(
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eNone,
                vk::ImageLayout::eUndefined
            );

            Graphics::FImageMemoryBarrierParameterPack DstBarrier(
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferRead,
                vk::ImageLayout::eTransferSrcOptimal
            );

            for (std::uint32_t MipLevel = 1; MipLevel != MipLevels; ++MipLevel)
            {
                vk::ImageBlit Region(
                    vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, MipLevel - 1, 0, 1),
                    { vk::Offset3D(), MipmapExtent(Extent, MipLevel - 1) },
                    vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, MipLevel,     0, 1),
                    { vk::Offset3D(), MipmapExtent(Extent, MipLevel) }
                );

                BlitImage(CommandBuffer, Image, SrcBarrier, DstBarrier, Region, Filter, Image);
            }
        }

        if (FinalBarrier.kbEnable)
        {
            vk::ImageSubresourceRange FinalMipRange(vk::ImageAspectFlagBits::eColor, 0, MipLevels, 0, ArrayLayers);

            vk::ImageMemoryBarrier2 FinalTransitionBarrier(
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferWrite,
                FinalBarrier.kPipelineStageFlags,
                FinalBarrier.kAccessFlags,
                vk::ImageLayout::eTransferSrcOptimal,
                FinalBarrier.kImageLayout,
                vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored,
                Image,
                FinalMipRange
            );

            vk::DependencyInfo FinalDependencyInfo = vk::DependencyInfo()
                .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                .setImageMemoryBarriers(FinalTransitionBarrier);

            CommandBuffer->pipelineBarrier2(FinalDependencyInfo);
        }
    }
}

FTextureBase::FTextureBase(VmaAllocator Allocator, const VmaAllocationCreateInfo* AllocationCreateInfo)
    : _Allocator(Allocator), _AllocationCreateInfo(AllocationCreateInfo)
{
}

FTextureBase::FImageData FTextureBase::LoadImage(const auto* Source, std::size_t Size, vk::Format ImageFormat, bool bFlipVertically)
{
    int   ImageWidth    = 0;
    int   ImageHeight   = 0;
    int   ImageDepth    = 1;
    int   ImageChannels = 0;
    void* ImageDataPtr  = 0;
    std::string ErrorMessage;

    Graphics::FFormatInfo FormatInfo = Graphics::GetFormatInfo(ImageFormat);

    stbi_set_flip_vertically_on_load_thread(bFlipVertically);

    if constexpr (std::is_same_v<decltype(Source), const char*>)
    {
        if (!std::filesystem::exists(Source))
        {
            NpgsCoreError("Failed to load image: \"{}\": No such file or directory.", Source);
            return {};
        }

        std::string_view Filename(Source);
        bool bIsDds = Filename.ends_with(".dds") || Filename.ends_with(".DDS");
        bool bIsKmg = Filename.ends_with(".kmg") || Filename.ends_with(".KMG");
        bool bIsKtx = Filename.ends_with(".ktx") || Filename.ends_with(".KTX");

        if (bIsDds || bIsKmg || bIsKtx)
        {
            gli::texture Texture(gli::load(Source));
            if (Texture.empty())
            {
                NpgsCoreError("Failed to load compressed texture: \"{}\".", Source);
                return {};
            }

            gli::extent3d Extent = Texture.extent();
            std::size_t   Size   = Texture.size();

            FImageData ImageData;
            ImageData.Extent = vk::Extent3D(Extent.x, Extent.y, Extent.z);
            ImageData.Data.resize(Size);
            std::copy(static_cast<const std::byte*>(Texture.data()),
                      static_cast<const std::byte*>(Texture.data()) + Size,
                      ImageData.Data.begin());

            return ImageData;
        }

        ErrorMessage = std::format("Failed to load image: \"{}\".", Source);
        if (FormatInfo.RawDataType == Graphics::FFormatInfo::ERawDataType::kInteger)
        {
            if (FormatInfo.ComponentSize == 1)
            {
                ImageDataPtr = stbi_load(Source, &ImageWidth, &ImageHeight, &ImageChannels, FormatInfo.ComponentCount);
            }
            else
            {
                ImageDataPtr = stbi_load_16(Source, &ImageWidth, &ImageHeight, &ImageChannels, FormatInfo.ComponentCount);
            }
        }
        else
        {
            ImageDataPtr = stbi_loadf(Source, &ImageWidth, &ImageHeight, &ImageChannels, FormatInfo.ComponentCount);
        }
    }
    else if constexpr (std::is_same_v<decltype(Source), const std::byte*>)
    {
        gli::texture Texture(gli::load(Source));
        
        if (!Texture.empty())
        {
            gli::extent3d Extent = Texture.extent();
            std::size_t   Size   = Texture.size();

            FImageData ImageData;
            ImageData.Extent = vk::Extent3D(Extent.x, Extent.y, Extent.z);
            ImageData.Data.resize(Size);
            std::copy(static_cast<const std::byte*>(Texture.data()),
                      static_cast<const std::byte*>(Texture.data()) + Size,
                      ImageData.Data.begin());

            return ImageData;
        }

        ErrorMessage = "Failed to load image from memory.";
        if (FormatInfo.RawDataType == Graphics::FFormatInfo::ERawDataType::kInteger)
        {
            if (FormatInfo.ComponentSize == 1)
            {
                ImageDataPtr = stbi_load_from_memory(static_cast<const stbi_uc*>(Source), Size, &ImageWidth, &ImageHeight,
                                                     &ImageChannels, FormatInfo.ComponentCount);
            }
            else
            {
                ImageDataPtr = stbi_load_16_from_memory(static_cast<const stbi_uc*>(Source), Size, &ImageWidth, &ImageHeight,
                                                        &ImageChannels, FormatInfo.ComponentCount);
            }
        }
        else
        {
            ImageDataPtr = stbi_loadf_from_memory(static_cast<const stbi_uc*>(Source), Size, &ImageWidth, &ImageHeight,
                                                  &ImageChannels, FormatInfo.ComponentCount);
        }
    }
    else
    {
        ErrorMessage = "Failed to determine image source.";
    }

    if (ImageDataPtr == nullptr)
    {
        NpgsCoreError(ErrorMessage);
        return {};
    }

    FImageData ImageData;
    ImageData.Extent = vk::Extent3D(ImageWidth, ImageHeight, ImageDepth);
    std::unique_ptr<void, decltype(&stbi_image_free)> Pixels(ImageDataPtr, stbi_image_free);
    const auto* Bytes = static_cast<const std::byte*>(Pixels.get());
    ImageData.Data.assign(Bytes, Bytes + std::size_t(ImageWidth) * ImageHeight * ImageDepth * FormatInfo.PixelSize);

    return ImageData;
}

void FTextureBase::CreateTextureInternal(Graphics::FStagingBuffer* StagingBuffer, vk::Format InitialFormat, vk::Format FinalFormat,
                                         vk::ImageType ImageType, vk::ImageViewType ImageViewType, vk::Extent3D Extent,
                                         vk::ImageCreateFlags Flags, std::uint32_t ArrayLayers, bool bGenerateMipmaps,
                                         vk::ComponentMapping Components)
{

    std::uint32_t MipLevels = bGenerateMipmaps ? CalculateMipLevels(Extent) : 1;
    CreateImageMemory(ImageType, InitialFormat, Extent, MipLevels, ArrayLayers, Flags);

    if (InitialFormat == FinalFormat)
    {
        CopyBlitGenerateTexture(*StagingBuffer->GetBuffer(), Extent, MipLevels, ArrayLayers, vk::Filter::eLinear,
                                *_ImageMemory->GetResource(), *_ImageMemory->GetResource());
    }
    else
    {
        Graphics::FVulkanImage* ConvertedImage = StagingBuffer->CreateAliasedImage(InitialFormat, FinalFormat, Extent);

        if (ConvertedImage)
        {
            BlitGenerateTexture(**ConvertedImage, Extent, MipLevels, ArrayLayers, vk::Filter::eLinear, *_ImageMemory->GetResource());
        }
        else
        {
            vk::ImageCreateInfo ImageCreateInfo = vk::ImageCreateInfo()
                .setFlags(Flags)
                .setImageType(ImageType)
                .setFormat(InitialFormat)
                .setExtent(Extent)
                .setMipLevels(MipLevels)
                .setArrayLayers(ArrayLayers)
                .setSamples(vk::SampleCountFlagBits::e1)
                .setUsage(vk::ImageUsageFlagBits::eTransferSrc |
                          vk::ImageUsageFlagBits::eTransferDst |
                          vk::ImageUsageFlagBits::eSampled);

            std::unique_ptr<Graphics::FVulkanImageMemory> ConversionImage;
            if (_Allocator != nullptr)
            {
                ConversionImage = std::make_unique<Graphics::FVulkanImageMemory>(_Allocator, *_AllocationCreateInfo, ImageCreateInfo);
            }
            else
            {
                ConversionImage = std::make_unique<Graphics::FVulkanImageMemory>(ImageCreateInfo, vk::MemoryPropertyFlagBits::eDeviceLocal);
            }
            if (!ConversionImage->IsValid())
                throw std::runtime_error("Failed to create texture conversion image");

            CopyBlitGenerateTexture(*StagingBuffer->GetBuffer(), Extent, MipLevels, ArrayLayers, vk::Filter::eLinear,
                                    *ConversionImage->GetResource(), *ConversionImage->GetResource());

            CreateImageMemory(ImageType, FinalFormat, Extent, MipLevels, ArrayLayers, Flags);

            auto* VulkanContext = Graphics::FVulkanContext::GetClassInstance();
            auto& CommandBuffer = VulkanContext->GetTransferCommandBuffer();
            CheckTextureUpload(CommandBuffer.Begin(vk::CommandBufferUsageFlagBits::eOneTimeSubmit), "Begin texture conversion commands");

            Graphics::FImageMemoryBarrierParameterPack SrcBarrier(
                vk::PipelineStageFlagBits2::eTopOfPipe,
                vk::AccessFlagBits2::eNone,
                vk::ImageLayout::eUndefined
            );

            Graphics::FImageMemoryBarrierParameterPack DstBarrier(
                vk::PipelineStageFlagBits2::eFragmentShader,
                vk::AccessFlagBits2::eShaderRead,
                vk::ImageLayout::eShaderReadOnlyOptimal
            );

            if (bGenerateMipmaps)
            {
                for (std::uint32_t MipLevel = 0; MipLevel != MipLevels; ++MipLevel)
                {
                    vk::Offset3D MipExtent = MipmapExtent(Extent, MipLevel);

                    vk::ImageBlit Region(
                        vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, MipLevel, 0, ArrayLayers),
                        { vk::Offset3D(0, 0, 0), MipExtent },
                        vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, MipLevel, 0, ArrayLayers),
                        { vk::Offset3D(0, 0, 0), MipExtent }
                    );

                    Graphics::FImageMemoryBarrierParameterPack SrcBarrier(
                        vk::PipelineStageFlagBits2::eTopOfPipe,
                        vk::AccessFlagBits2::eNone,
                        vk::ImageLayout::eUndefined
                    );

                    Graphics::FImageMemoryBarrierParameterPack DstBarrier(
                        vk::PipelineStageFlagBits2::eTransfer,
                        vk::AccessFlagBits2::eTransferWrite,
                        vk::ImageLayout::eTransferDstOptimal
                    );

                    BlitImage(CommandBuffer, *ConversionImage->GetResource(), SrcBarrier, DstBarrier,
                              Region, vk::Filter::eLinear, *_ImageMemory->GetResource());
                }

                vk::ImageSubresourceRange FinalRange(vk::ImageAspectFlagBits::eColor, 0, MipLevels, 0, ArrayLayers);

                vk::ImageMemoryBarrier2 FinalBarrier(
                    vk::PipelineStageFlagBits2::eTransfer,
                    vk::AccessFlagBits2::eTransferWrite,
                    vk::PipelineStageFlagBits2::eFragmentShader,
                    vk::AccessFlagBits2::eShaderRead,
                    vk::ImageLayout::eTransferDstOptimal,
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    vk::QueueFamilyIgnored,
                    vk::QueueFamilyIgnored,
                    *_ImageMemory->GetResource(),
                    FinalRange
                );

                vk::DependencyInfo FinalDependencyInfo = vk::DependencyInfo()
                    .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                    .setImageMemoryBarriers(FinalBarrier);

                CommandBuffer->pipelineBarrier2(FinalDependencyInfo);
            }
            else
            {
                vk::ImageBlit Region(
                    vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, ArrayLayers),
                    {
                        vk::Offset3D(0, 0, 0),
                        vk::Offset3D(static_cast<std::int32_t>(Extent.width),
                                     static_cast<std::int32_t>(Extent.height),
                                     static_cast<std::int32_t>(Extent.depth))
                    },

                    vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, ArrayLayers),
                    {
                        vk::Offset3D(0, 0, 0),
                        vk::Offset3D(static_cast<std::int32_t>(Extent.width),
                                     static_cast<std::int32_t>(Extent.height),
                                     static_cast<std::int32_t>(Extent.depth))
                    }
                );

                Graphics::FImageMemoryBarrierParameterPack SrcBarrier(
                    vk::PipelineStageFlagBits2::eTopOfPipe,
                    vk::AccessFlagBits2::eNone,
                    vk::ImageLayout::eUndefined
                );

                Graphics::FImageMemoryBarrierParameterPack DstBarrier(
                    vk::PipelineStageFlagBits2::eFragmentShader,
                    vk::AccessFlagBits2::eShaderRead,
                    vk::ImageLayout::eShaderReadOnlyOptimal
                );

                BlitImage(CommandBuffer, *ConversionImage->GetResource(), SrcBarrier, DstBarrier,
                          Region, vk::Filter::eLinear, *_ImageMemory->GetResource());
            }

            SubmitTextureUpload(*VulkanContext, CommandBuffer);
        }
    }

    CreateImageView(ImageViewType, FinalFormat, MipLevels, ArrayLayers, {}, Components);
}

void FTextureBase::CreateTextureFromData(const std::byte* Source, vk::DeviceSize Size, vk::Format InitialFormat,
                                         vk::Format FinalFormat, vk::ImageType ImageType, vk::ImageViewType ImageViewType,
                                         vk::Extent3D Extent, vk::ImageCreateFlags Flags, std::uint32_t ArrayLayers,
                                         bool bGenerateMipmaps, vk::ComponentMapping Components)
{
    auto* Pool = Graphics::FStagingBufferPool::GetInstance();
    const VmaAllocationCreateInfo StagingCreateInfo{ .usage = VMA_MEMORY_USAGE_CPU_TO_GPU };
    auto Discard = [Pool](Graphics::FStagingBuffer* Buffer) { Pool->DiscardBuffer(Buffer); };
    std::unique_ptr<Graphics::FStagingBuffer, decltype(Discard)> StagingBuffer(
        Pool->AcquireBuffer(Size, _Allocator ? &StagingCreateInfo : nullptr), Discard);

    CheckTextureUpload(StagingBuffer->SubmitBufferData(0, 0, Size, Source), "Write texture staging data");
    CreateTextureInternal(StagingBuffer.get(), InitialFormat, FinalFormat, ImageType, ImageViewType,
                          Extent, Flags, ArrayLayers, bGenerateMipmaps, Components);

    Pool->ReleaseBuffer(StagingBuffer.get());
    StagingBuffer.release();
}

void FTextureBase::CreateImageMemory(vk::ImageType ImageType, vk::Format Format, vk::Extent3D Extent,
                                     std::uint32_t MipLevels, std::uint32_t ArrayLayers, vk::ImageCreateFlags Flags)
{
    vk::ImageCreateInfo ImageCreateInfo = vk::ImageCreateInfo()
        .setFlags(Flags)
        .setImageType(ImageType)
        .setFormat(Format)
        .setExtent(Extent)
        .setMipLevels(MipLevels)
        .setArrayLayers(ArrayLayers)
        .setSamples(vk::SampleCountFlagBits::e1)
        .setUsage(vk::ImageUsageFlagBits::eTransferSrc |
                  vk::ImageUsageFlagBits::eTransferDst |
                  vk::ImageUsageFlagBits::eSampled);

    if (_Allocator != nullptr)
    {
        _ImageMemory = std::make_unique<Graphics::FVulkanImageMemory>(_Allocator, *_AllocationCreateInfo, ImageCreateInfo);
    }
    else
    {
        _ImageMemory = std::make_unique<Graphics::FVulkanImageMemory>(ImageCreateInfo, vk::MemoryPropertyFlagBits::eDeviceLocal);
    }
    if (!_ImageMemory->IsValid())
        throw std::runtime_error("Failed to create texture image");
}

void FTextureBase::CreateImageView(vk::ImageViewType ImageViewType, vk::Format Format, std::uint32_t MipLevels,
                                   std::uint32_t ArrayLayers, vk::ImageViewCreateFlags Flags, vk::ComponentMapping Components)
{
    vk::ImageSubresourceRange ImageSubresourceRange(vk::ImageAspectFlagBits::eColor, 0, MipLevels, 0, ArrayLayers);

    _ImageView = std::make_unique<Graphics::FVulkanImageView>(_ImageMemory->GetResource(), ImageViewType, Format,
                                                               Components, ImageSubresourceRange, Flags);
    if (!_ImageView->IsValid())
        throw std::runtime_error("Failed to create texture image view: " + vk::to_string(_ImageView->GetStatus()));
}

void FTextureBase::CopyBlitGenerateTexture(vk::Buffer SrcBuffer, vk::Extent3D Extent, std::uint32_t MipLevels, std::uint32_t ArrayLayers,
                                           vk::Filter Filter, vk::Image DstImageSrcBlit, vk::Image DstImageDstBlit)
{
    static constexpr std::array kBarriers
    {
        Graphics::FImageMemoryBarrierParameterPack(
            vk::PipelineStageFlagBits2::eFragmentShader,
            vk::AccessFlagBits2::eShaderRead,
            vk::ImageLayout::eShaderReadOnlyOptimal
        ),

        Graphics::FImageMemoryBarrierParameterPack(
            vk::PipelineStageFlagBits2::eTransfer,
            vk::AccessFlagBits2::eTransferWrite,
            vk::ImageLayout::eTransferDstOptimal
        )
    };

    bool bGenerateMipmaps = MipLevels > 1;
    bool bNeedBlit        = DstImageSrcBlit != DstImageDstBlit;

    // Allocate any CPU scratch space before beginning the shared command buffer.
    std::vector<vk::ImageBlit> MipRegions(bGenerateMipmaps && ArrayLayers > 1 ? ArrayLayers : 0);
    auto* VulkanContext = Graphics::FVulkanContext::GetClassInstance();
    auto& CommandBuffer = VulkanContext->GetTransferCommandBuffer();
    CheckTextureUpload(CommandBuffer.Begin(vk::CommandBufferUsageFlagBits::eOneTimeSubmit), "Begin texture copy commands");

    vk::ImageSubresourceLayers Subresource(vk::ImageAspectFlagBits::eColor, 0, 0, ArrayLayers);
    vk::BufferImageCopy BufferImageCopy = vk::BufferImageCopy()
        .setImageSubresource(Subresource)
        .setImageExtent(Extent);

    Graphics::FImageMemoryBarrierParameterPack CopyBarrier(
        vk::PipelineStageFlagBits2::eTopOfPipe,
        vk::AccessFlagBits2::eNone,
        vk::ImageLayout::eUndefined
    );

    CopyBufferToImage(CommandBuffer, SrcBuffer, CopyBarrier, kBarriers[bGenerateMipmaps || bNeedBlit], BufferImageCopy, DstImageSrcBlit);

    if (bNeedBlit)
    {
        vk::ImageSubresourceLayers Subresource(vk::ImageAspectFlagBits::eColor, 0, 0, ArrayLayers);
        std::array<vk::Offset3D, 2> Offsets;
        Offsets[1] = vk::Offset3D(static_cast<std::int32_t>(Extent.width),
                                  static_cast<std::int32_t>(Extent.height),
                                  static_cast<std::int32_t>(Extent.width));

        vk::ImageBlit Region(Subresource, Offsets, Subresource, Offsets);

        Graphics::FImageMemoryBarrierParameterPack BlitBarrier(
            vk::PipelineStageFlagBits2::eTopOfPipe,
            vk::AccessFlagBits2::eNone,
            vk::ImageLayout::eUndefined
        );

        BlitImage(CommandBuffer, DstImageSrcBlit, BlitBarrier, kBarriers[bGenerateMipmaps], Region, Filter, DstImageDstBlit);
    }

    if (bGenerateMipmaps)
    {
        GenerateMipmaps(CommandBuffer, DstImageDstBlit, Extent, MipLevels, ArrayLayers, Filter, kBarriers[0], MipRegions);
    }

    SubmitTextureUpload(*VulkanContext, CommandBuffer);
}

void FTextureBase::BlitGenerateTexture(vk::Image SrcImage, vk::Extent3D Extent, std::uint32_t MipLevels,
                                       std::uint32_t ArrayLayers, vk::Filter Filter, vk::Image DstImage)
{
    static constexpr std::array kBarriers
    {
        Graphics::FImageMemoryBarrierParameterPack(
            vk::PipelineStageFlagBits2::eFragmentShader,
            vk::AccessFlagBits2::eShaderRead,
            vk::ImageLayout::eShaderReadOnlyOptimal
        ),

        Graphics::FImageMemoryBarrierParameterPack(
            vk::PipelineStageFlagBits2::eTransfer,
            vk::AccessFlagBits2::eTransferWrite,
            vk::ImageLayout::eTransferDstOptimal
        )
    };

    bool bGenerateMipmaps = MipLevels > 1;
    bool bNeedBlit        = SrcImage != DstImage;
    if (bGenerateMipmaps || bNeedBlit)
    {
        std::vector<vk::ImageBlit> MipRegions(bGenerateMipmaps && ArrayLayers > 1 ? ArrayLayers : 0);
        auto* VulkanContext = Graphics::FVulkanContext::GetClassInstance();
        auto& CommandBuffer = VulkanContext->GetTransferCommandBuffer();
        CheckTextureUpload(CommandBuffer.Begin(vk::CommandBufferUsageFlagBits::eOneTimeSubmit), "Begin texture blit commands");

        if (bNeedBlit)
        {
            vk::ImageMemoryBarrier2 PipelineBarrier(
                vk::PipelineStageFlagBits2::eTopOfPipe,
                vk::AccessFlagBits2::eNone,
                vk::PipelineStageFlagBits2::eTransfer,
                vk::AccessFlagBits2::eTransferRead,
                vk::ImageLayout::ePreinitialized,
                vk::ImageLayout::eTransferSrcOptimal,
                vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored,
                SrcImage,
                { vk::ImageAspectFlagBits::eColor, 0, 1, 0, ArrayLayers }
            );

            vk::DependencyInfo DependencyInfo = vk::DependencyInfo()
                .setDependencyFlags(vk::DependencyFlagBits::eByRegion)
                .setImageMemoryBarriers(PipelineBarrier);

            CommandBuffer->pipelineBarrier2(DependencyInfo);

            vk::ImageSubresourceLayers Subresource(vk::ImageAspectFlagBits::eColor, 0, 0, ArrayLayers);
            std::array<vk::Offset3D, 2> Offsets;
            Offsets[1] = vk::Offset3D(static_cast<std::int32_t>(Extent.width),
                                      static_cast<std::int32_t>(Extent.height),
                                      static_cast<std::int32_t>(Extent.width));

            vk::ImageBlit Region(Subresource, Offsets, Subresource, Offsets);

            Graphics::FImageMemoryBarrierParameterPack BlitBarrier(
                vk::PipelineStageFlagBits2::eTopOfPipe,
                vk::AccessFlagBits2::eNone,
                vk::ImageLayout::eUndefined
            );

            BlitImage(CommandBuffer, SrcImage, BlitBarrier, kBarriers[bGenerateMipmaps], Region, Filter, DstImage);
        }

        if (bGenerateMipmaps)
        {
            GenerateMipmaps(CommandBuffer, DstImage, Extent, MipLevels, ArrayLayers, Filter, kBarriers[0], MipRegions);
        }

        SubmitTextureUpload(*VulkanContext, CommandBuffer);
    }
}

FTexture2D::FTexture2D(const std::string& Filename, vk::Format InitialFormat, vk::Format FinalFormat,
                       vk::ImageCreateFlags Flags, bool bGenerateMipmaps, bool bFlipVertically)
    : Base(nullptr, nullptr)
{
    CreateTexture(GetAssetFullPath(EAssetType::kTexture, Filename),
                  InitialFormat, FinalFormat, Flags, bGenerateMipmaps, bFlipVertically);
}

FTexture2D::FTexture2D(const std::byte* Source, vk::Extent2D Extent, vk::Format InitialFormat,
                       vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps)
    : Base(nullptr, nullptr)
{
    CreateTexture(Source, Extent, InitialFormat, FinalFormat, Flags, bGenerateMipmaps);
}

FTexture2D::FTexture2D(const VmaAllocationCreateInfo& AllocationCreateInfo, const std::string& Filename, vk::Format InitialFormat,
                       vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps, bool bFlipVertically)
    : FTexture2D(Graphics::FVulkanContext::GetClassInstance()->GetVmaAllocator(), AllocationCreateInfo, Filename, InitialFormat,
                 FinalFormat, Flags, bGenerateMipmaps, bFlipVertically)
{
}

FTexture2D::FTexture2D(VmaAllocator Allocator, const VmaAllocationCreateInfo& AllocationCreateInfo, const std::string& Filename,
                       vk::Format InitialFormat, vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps, bool bFlipVertically)
    : Base(Allocator, &AllocationCreateInfo)
{
    CreateTexture(GetAssetFullPath(EAssetType::kTexture, Filename),
                  InitialFormat, FinalFormat, Flags, bGenerateMipmaps, bFlipVertically);
}

FTexture2D::FTexture2D(const VmaAllocationCreateInfo& AllocationCreateInfo, const std::byte* Source, vk::Extent2D Extent,
                       vk::Format InitialFormat, vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps)
    : FTexture2D(Graphics::FVulkanContext::GetClassInstance()->GetVmaAllocator(), AllocationCreateInfo,
                 Source, Extent, InitialFormat, FinalFormat, Flags, bGenerateMipmaps)
{
}

FTexture2D::FTexture2D(VmaAllocator Allocator, const VmaAllocationCreateInfo& AllocationCreateInfo, const std::byte* Source,
                       vk::Extent2D Extent, vk::Format InitialFormat, vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps)
    : Base(Allocator, &AllocationCreateInfo)
{
    CreateTexture(Source, Extent, InitialFormat, FinalFormat, Flags, bGenerateMipmaps);
}

FTexture2D::FTexture2D(FTexture2D&& Other) noexcept
    :
    Base(std::move(Other)),
    _ImageExtent(std::exchange(Other._ImageExtent, {}))
{
}

FTexture2D& FTexture2D::operator=(FTexture2D&& Other) noexcept
{
    if (this != &Other)
    {
        Base::operator=(std::move(Other));
        _ImageExtent = std::exchange(Other._ImageExtent, {});
    }

    return *this;
}

void FTexture2D::CreateTexture(const std::string& Filename, vk::Format InitialFormat, vk::Format FinalFormat,
                               vk::ImageCreateFlags Flags, bool bGenreteMipmaps, bool bFlipVertically)
{
    FImageData ImageData = LoadImage(Filename.c_str(), 0, InitialFormat, bFlipVertically);
    if (ImageData.Data.empty())
        throw std::runtime_error("Cannot upload empty texture: " + Filename);
    vk::Extent2D Extent(ImageData.Extent.width, ImageData.Extent.height);
    CreateTexture(ImageData.Data.data(), Extent, InitialFormat, FinalFormat, Flags, bGenreteMipmaps);
}

void FTexture2D::CreateTexture(const std::byte* Source, vk::Extent2D Extent, vk::Format InitialFormat,
                               vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps)
{
    const vk::DeviceSize ImageSize = vk::DeviceSize(Extent.width) * Extent.height * Graphics::GetFormatInfo(InitialFormat).PixelSize;
    CreateTextureFromData(Source, ImageSize, InitialFormat, FinalFormat, vk::ImageType::e2D, vk::ImageViewType::e2D,
                          vk::Extent3D(Extent.width, Extent.height, 1), Flags, 1, bGenerateMipmaps);
    _ImageExtent = Extent;
}

FTextureCube::FTextureCube(const std::string& Filename, vk::Format InitialFormat, vk::Format FinalFormat,
                           vk::ImageCreateFlags Flags, bool bGenerateMipmaps, bool bFlipVertically)
    : FTextureCube(nullptr, {}, Filename, InitialFormat, FinalFormat, Flags, bGenerateMipmaps, bFlipVertically)
{
}

FTextureCube::FTextureCube(const std::byte* Sources, vk::Extent2D Extent, vk::Format InitialFormat,
                           vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps)           
    : Base(nullptr, nullptr)
{
    CreateCubemap(Sources, Extent, InitialFormat, FinalFormat, Flags, bGenerateMipmaps);
}

FTextureCube::FTextureCube(vk::Extent2D Extent, vk::Format Format, vk::ImageCreateFlags Flags, vk::ImageUsageFlags Usage)
    : Base(nullptr, nullptr)
{
}

FTextureCube::FTextureCube(const VmaAllocationCreateInfo& AllocationCreateInfo, const std::string& Filename,
                           vk::Format InitialFormat, vk::Format FinalFormat, vk::ImageCreateFlags Flags,
                           bool bGenerateMipmaps, bool bFlipVertically, EPng16Transfer Png16Transfer)
    : FTextureCube(Graphics::FVulkanContext::GetClassInstance()->GetVmaAllocator(), AllocationCreateInfo,
                   Filename, InitialFormat, FinalFormat, Flags, bGenerateMipmaps, bFlipVertically, Png16Transfer)
{
}

FTextureCube::FTextureCube(VmaAllocator Allocator, const VmaAllocationCreateInfo& AllocationCreateInfo,
                           const std::string& Filename, vk::Format InitialFormat, vk::Format FinalFormat,
                           vk::ImageCreateFlags Flags, bool bGenerateMipmaps, bool bFlipVertically, EPng16Transfer Png16Transfer)
    : Base(Allocator, &AllocationCreateInfo)
{
    std::string FullPath = GetAssetFullPath(EAssetType::kTexture, Filename);
    if (std::filesystem::is_directory(FullPath))
    {
        constexpr std::array<std::string_view, 6> FaceNames{ "PosX", "NegX", "PosY", "NegY", "PosZ", "NegZ" };
        std::array<std::string, 6> Filenames;
        for (const auto& Entry : std::filesystem::directory_iterator(FullPath))
        {
            if (!Entry.is_regular_file())
                continue;
            const auto Face = std::ranges::find(FaceNames, Entry.path().stem().string());
            if (Face == FaceNames.end())
                continue;
            auto& FacePath = Filenames[Face - FaceNames.begin()];
            if (!FacePath.empty())
                throw std::runtime_error("Duplicate cubemap face: " + Entry.path().string());
            FacePath = Entry.path().string();
        }

        for (std::size_t i = 0; i < Filenames.size(); ++i)
            if (Filenames[i].empty())
                throw std::runtime_error(std::format("Missing cubemap face {} in {}", FaceNames[i], FullPath));

        CreateCubemap(Filenames, InitialFormat, FinalFormat, Flags, bGenerateMipmaps, bFlipVertically, Png16Transfer);
    }
    else
    {
        CreateCubemap(GetAssetFullPath(EAssetType::kTexture, Filename), InitialFormat,
                      FinalFormat, Flags, bGenerateMipmaps, bFlipVertically);
    }
}

FTextureCube::FTextureCube(FTextureCube&& Other) noexcept
    :
    Base(std::move(Other)),
    _ImageExtent(std::exchange(Other._ImageExtent, {}))
{
}

FTextureCube& FTextureCube::operator=(FTextureCube&& Other) noexcept
{
    if (this != &Other)
    {
        Base::operator=(std::move(Other));
        _ImageExtent = std::exchange(Other._ImageExtent, {});
    }

    return *this;
}

void FTextureCube::CreateCubemap(const std::string& Filename, vk::Format InitialFormat, vk::Format FinalFormat,
                                 vk::ImageCreateFlags Flags, bool bGenerateMipmaps, bool bFlipVertically)
{
    bool bIsDds = Filename.ends_with(".dds") || Filename.ends_with(".DDS");
    bool bIsKmg = Filename.ends_with(".kmg") || Filename.ends_with(".KMG");
    bool bIsKtx = Filename.ends_with(".ktx") || Filename.ends_with(".KTX");

    if (!bIsDds && !bIsKmg && !bIsKtx)
    {
        throw std::runtime_error("Unsupported cubemap file: " + Filename);
    }

    gli::texture_cube TextureCube(gli::load(Filename));
    if (TextureCube.empty())
    {
        throw std::runtime_error("Failed to load compressed cubemap: " + Filename);
    }

    std::size_t   Size   = TextureCube.size();
    gli::extent2d Extent = TextureCube.extent();
    vk::ImageCreateFlags CubeFlags = Flags | vk::ImageCreateFlagBits::eCubeCompatible;

    CreateTextureFromData(static_cast<const std::byte*>(TextureCube.data()), Size, InitialFormat, FinalFormat,
                          vk::ImageType::e2D, vk::ImageViewType::eCube, vk::Extent3D(Extent.x, Extent.y, 1),
                          CubeFlags, 6, bGenerateMipmaps);
    _ImageExtent = vk::Extent2D(Extent.x, Extent.y);
}

FTextureBase::FImageData FTextureCube::LoadBt2020PqPng(const std::string& Filename, bool bFlipVertically, bool bHasAlpha)
{
    int Width = 0;
    int Height = 0;
    stbi_set_flip_vertically_on_load_thread(bFlipVertically);
    std::unique_ptr<stbi_us, decltype(&stbi_image_free)> Pixels(
        stbi_load_16(Filename.c_str(), &Width, &Height, nullptr, STBI_rgb_alpha), stbi_image_free);
    if (!Pixels)
        throw std::runtime_error("Failed to load PQ cubemap face: " + Filename);

    const auto& Linear = PqToLinear();
    const std::size_t ComponentCount = std::size_t(Width) * Height * STBI_rgb_alpha;
    auto* Samples = Pixels.get();
    for (std::size_t i = 0; i < ComponentCount; i += STBI_rgb_alpha)
    {
        const glm::vec3 Bt2020(Linear[Samples[i]], Linear[Samples[i + 1]], Linear[Samples[i + 2]]);
        const glm::vec3 Srgb = kLinearBt2020ToSrgb * Bt2020;
        Samples[i]     = glm::packHalf1x16(Srgb.r);
        Samples[i + 1] = glm::packHalf1x16(Srgb.g);
        Samples[i + 2] = glm::packHalf1x16(Srgb.b);
        Samples[i + 3] = bHasAlpha ? glm::packHalf1x16(Linear[Samples[i + 3]]) : 0;
    }

    FImageData ImageData;
    ImageData.Extent = vk::Extent3D(Width, Height, 1);
    const auto* Bytes = reinterpret_cast<const std::byte*>(Samples);
    ImageData.Data.assign(Bytes, Bytes + ComponentCount * sizeof(stbi_us));
    return ImageData;
}

void FTextureCube::CreateCubemap(const std::array<std::string, 6>& Filenames, vk::Format InitialFormat,
                                 vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps,
                                 bool bFlipVertically, EPng16Transfer Png16Transfer)
{
    std::array<EPng16Kind, 6> FaceKinds{};
    bool bDecodePq = false;
    if (Png16Transfer == EPng16Transfer::kBt2020Pq)
    {
        for (std::size_t i = 0; i < Filenames.size(); ++i)
            FaceKinds[i] = DetectPng16(Filenames[i]);
        bDecodePq = FaceKinds.front() != EPng16Kind::kNone;
        if (std::any_of(FaceKinds.begin() + 1, FaceKinds.end(),
                        [bDecodePq](EPng16Kind Kind) { return (Kind != EPng16Kind::kNone) != bDecodePq; }))
        {
            throw std::runtime_error("Cubemap faces must all be BT.2020 PQ RGB16/RGBA16 PNGs or all be SDR: " + Filenames.front());
        }
    }
    if (bDecodePq)
    {
        InitialFormat = FinalFormat = vk::Format::eR16G16B16A16Sfloat;
        auto Required = vk::FormatFeatureFlagBits::eSampledImage | vk::FormatFeatureFlagBits::eSampledImageFilterLinear |
                        vk::FormatFeatureFlagBits::eTransferSrc | vk::FormatFeatureFlagBits::eTransferDst;
        if (bGenerateMipmaps)
            Required |= vk::FormatFeatureFlagBits::eBlitSrc | vk::FormatFeatureFlagBits::eBlitDst;
        const auto Device = Graphics::FVulkanContext::GetClassInstance()->GetPhysicalDevice();
        if ((Device.getFormatProperties(InitialFormat).optimalTilingFeatures & Required) != Required)
            throw std::runtime_error("GPU lacks RGBA16F format features required for PQ cubemap: " + Filenames.front());
    }

    const auto LoadFace = [&](std::size_t FaceIndex)
    {
        const auto& Path = Filenames[FaceIndex];
        return bDecodePq ? LoadBt2020PqPng(Path, bFlipVertically, FaceKinds[FaceIndex] == EPng16Kind::kRgba)
                         : LoadImage(Path.c_str(), 0, InitialFormat, bFlipVertically);
    };
    auto FirstFace = LoadFace(0);
    const auto Extent = FirstFace.Extent;
    if (Extent.width == 0 || Extent.width != Extent.height || Extent.depth != 1)
        throw std::runtime_error("Cubemap faces must be nonempty square images: " + Filenames.front());
    const vk::DeviceSize FaceSize = vk::DeviceSize(Extent.width) * Extent.height * Graphics::GetFormatInfo(InitialFormat).PixelSize;

    std::vector<std::byte> CubemapData = std::move(FirstFace.Data);
    if (CubemapData.size() != FaceSize)
        throw std::runtime_error("Invalid cubemap face data size: " + Filenames.front());
    CubemapData.reserve(FaceSize * Filenames.size());
    for (std::size_t i = 1; i < Filenames.size(); ++i)
    {
        auto Face = LoadFace(i);
        if (Face.Extent != Extent || Face.Data.size() != FaceSize)
            throw std::runtime_error("Invalid cubemap face dimensions or data size: " + Filenames[i]);
        CubemapData.insert(CubemapData.end(), Face.Data.begin(), Face.Data.end());
    }

    // In BT.2020 PQ skybox mode, SDR faces expose zero H-alpha luminance.
    const auto ViewComponents = Png16Transfer == EPng16Transfer::kBt2020Pq && !bDecodePq
        ? vk::ComponentMapping(vk::ComponentSwizzle::eIdentity, vk::ComponentSwizzle::eIdentity,
                               vk::ComponentSwizzle::eIdentity, vk::ComponentSwizzle::eZero)
        : vk::ComponentMapping();
    const auto CubeFlags = Flags | vk::ImageCreateFlagBits::eCubeCompatible;
    if (bDecodePq)
    {
        // Cube upload waits for the GPU; free the one-off allocation instead of pooling it.
        const VmaAllocationCreateInfo StagingCreateInfo{
            .flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT,
            .usage = VMA_MEMORY_USAGE_CPU_TO_GPU
        };
        Graphics::FStagingBuffer StagingBuffer = _Allocator
            ? Graphics::FStagingBuffer(_Allocator, StagingCreateInfo,
                  vk::BufferCreateInfo({}, CubemapData.size(), vk::BufferUsageFlagBits::eTransferSrc))
            : Graphics::FStagingBuffer(CubemapData.size());
        CheckTextureUpload(StagingBuffer.SubmitBufferData(0, 0, CubemapData.size(), CubemapData.data()), "Write PQ cubemap staging data");
        CreateTextureInternal(&StagingBuffer, InitialFormat, FinalFormat, vk::ImageType::e2D, vk::ImageViewType::eCube,
                              Extent, CubeFlags, Filenames.size(), bGenerateMipmaps, ViewComponents);
    }
    else
    {
        CreateTextureFromData(CubemapData.data(), CubemapData.size(), InitialFormat, FinalFormat,
                              vk::ImageType::e2D, vk::ImageViewType::eCube, Extent, CubeFlags,
                              Filenames.size(), bGenerateMipmaps, ViewComponents);
    }

    _ImageExtent = vk::Extent2D(Extent.width, Extent.height);
}

void FTextureCube::CreateCubemap(const std::byte* Sources, vk::Extent2D Extent, vk::Format InitialFormat,
                                 vk::Format FinalFormat, vk::ImageCreateFlags Flags, bool bGenerateMipmaps)
{
    const vk::DeviceSize FaceSize = vk::DeviceSize(Extent.width) * Extent.height * Graphics::GetFormatInfo(InitialFormat).PixelSize;

    vk::ImageCreateFlags CubeFlags = Flags | vk::ImageCreateFlagBits::eCubeCompatible;

    CreateTextureFromData(Sources, FaceSize * 6, InitialFormat, FinalFormat, vk::ImageType::e2D, vk::ImageViewType::eCube,
                          vk::Extent3D(Extent.width, Extent.height, 1), CubeFlags, 6, bGenerateMipmaps);
    _ImageExtent = Extent;
}

FRawTexture::FRawTexture(const VmaAllocationCreateInfo& AllocationCreateInfo, const std::string& Filename,
                         std::uint32_t Width, vk::Format Format)
    : FRawTexture(AllocationCreateInfo, Filename, {Width, 1, 1}, Format, vk::ImageType::e1D, vk::ImageViewType::e1D)
{
}

FRawTexture::FRawTexture(const VmaAllocationCreateInfo& AllocationCreateInfo, const std::string& Filename,
                         vk::Extent3D Extent, vk::Format Format)
    : FRawTexture(AllocationCreateInfo, Filename, Extent, Format, vk::ImageType::e3D, vk::ImageViewType::e3D)
{
}

FRawTexture::FRawTexture(const VmaAllocationCreateInfo& AllocationCreateInfo, const std::string& Filename,
                         vk::Extent3D Extent, vk::Format Format, vk::ImageType Type, vk::ImageViewType ViewType)
    : FTextureBase(Graphics::FVulkanContext::GetClassInstance()->GetVmaAllocator(), &AllocationCreateInfo)
{
    const auto Path = GetAssetFullPath(EAssetType::kTexture, Filename);
    const auto Size = std::streamsize(vk::DeviceSize(Extent.width) * Extent.height * Extent.depth
                                     * Graphics::GetFormatInfo(Format).PixelSize);
    std::ifstream File(Path, std::ios::binary | std::ios::ate);
    if (!File || File.tellg() != Size)
        throw std::runtime_error("Missing or invalid raw texture: " + Path);

    std::vector<std::byte> Data(static_cast<std::size_t>(Size));
    if (!File.seekg(0).read(reinterpret_cast<char*>(Data.data()), Size))
        throw std::runtime_error("Cannot read raw texture: " + Path);

    try
    {
        CreateTextureFromData(Data.data(), Data.size(), Format, Format, Type, ViewType, Extent, {}, 1, false);
    }
    catch (const std::exception& Error)
    {
        throw std::runtime_error(std::format("Failed to upload raw texture {}: {}", Path, Error.what()));
    }
}

_ASSET_END
_RUNTIME_END
_NPGS_END
