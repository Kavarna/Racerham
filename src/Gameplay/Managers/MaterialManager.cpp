#include "MaterialManager.h"
#include "FileHelpers.h"
#include "Renderer/Vulkan/Buffer.h"
#include "Renderer/Vulkan/CommandList.h"
#include "Renderer/Vulkan/Image.h"
#include "Renderer/Vulkan/MemoryAllocator.h"
#include "Renderer/Vulkan/Renderer.h"
#include "vulkan/vulkan_core.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image/stb_image.h"

static_assert(std::is_same_v<stbi_uc, unsigned char>, "Stbi changed!");

namespace Managers
{
u32 MaterialManager::LoadImage(std::string_view path, Vulkan::CommandList &cmdList)
{
    /* TODO JNR - should check for duplicate loadings */
    auto resolvedPath = Jnrlib::ResolvePath(path).string();
    path = resolvedPath;
    int width, height, channels;
    unsigned char *pixels = stbi_load(path.data(), &width, &height, &channels, 4);
    ThrowIfFailed(pixels != nullptr, "Unable to load image from path ", path);

    Vulkan::Buffer stagingBuffer(sizeof(u32), width * height, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                 VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    stagingBuffer.Copy(pixels);
    stbi_image_free(pixels);

    /* TODO JNR: Get rid of these temporary images */
    Vulkan::Image::Info2D imageInfo;
    {
        imageInfo.width = width;
        imageInfo.height = height;
        imageInfo.usage =
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    Vulkan::Image image(imageInfo);
    image.EnsureAspect(VK_IMAGE_ASPECT_COLOR_BIT);
    Vulkan::CommandList::TransitionInfo ti{};
    {
        ti.srcStage = VK_PIPELINE_STAGE_NONE;
        ti.srcAccessMask = VK_ACCESS_NONE;
        ti.dstStage = VK_PIPELINE_STAGE_NONE;
        ti.dstAccessMask = VK_ACCESS_NONE;
        ti.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    }
    cmdList.TransitionImageTo(&image, ti);
    cmdList.CopyWholeBufferToImage(&image, &stagingBuffer);

    cmdList.AddLocalBuffer(std::move(stagingBuffer));

    u32 index = mImages.size();
    mImages.emplace_back(std::move(image));

    return index;
}

void MaterialManager::Bake(Vulkan::CommandList &cmdList)
{
    /* Prepare texture array */
    u32 width = 0;
    u32 height = 0;
    for (u32 i = 0; i < mImages.size(); ++i)
    {
        auto extent = mImages[i].GetExtent2D();
        width += extent.width;
        height = std::max(height, extent.height);
    }

    Vulkan::Image::Info2D atlasInfo{};
    {
        atlasInfo.width = width;
        atlasInfo.height = height;
        atlasInfo.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT; /* TODO JNR - when moving this
                                                         function to a separate loader, this should be improved */
        atlasInfo.format = VK_FORMAT_R32G32B32A32_SFLOAT;
        atlasInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    mImageAtlas = Vulkan::Image(atlasInfo);
    mImageAtlas.EnsureAspect(VK_IMAGE_ASPECT_COLOR_BIT);

    Vulkan::CommandList::TransitionInfo toDstOptimal{};
    {
        toDstOptimal.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    }
    cmdList.TransitionImageTo(&mImageAtlas, toDstOptimal);

    i32 currentWidth = 0;
    struct TextureCoordinates
    {
        float left;
        float right;
        float bottom;
    };
    std::unordered_map<u32, TextureCoordinates> textureToCoordinates;
    for (u32 i = 0; i < mImages.size(); ++i)
    {
        auto srcExtent = mImages[i].GetExtent2D();
        mImages[i].GetLayout();
        VkImageBlit imageBlit;
        {
            imageBlit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            imageBlit.srcSubresource.mipLevel = 0;
            imageBlit.srcSubresource.baseArrayLayer = 0;
            imageBlit.srcSubresource.layerCount = 1;
            imageBlit.srcOffsets[0] = {0, 0, 0};
            imageBlit.srcOffsets[1] = {(i32)srcExtent.width, (i32)srcExtent.height, 1};

            imageBlit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            imageBlit.dstSubresource.mipLevel = 0;
            imageBlit.dstSubresource.baseArrayLayer = 0;
            imageBlit.dstSubresource.layerCount = 1;
            imageBlit.dstOffsets[0] = {currentWidth, 0, 0};
            imageBlit.dstOffsets[1] = {currentWidth + (i32)srcExtent.width, (i32)srcExtent.height, 1};
        }
        Vulkan::CommandList::TransitionInfo ti{};
        {
            ti.srcStage = VK_PIPELINE_STAGE_NONE;
            ti.srcAccessMask = VK_ACCESS_NONE;
            ti.dstStage = VK_PIPELINE_STAGE_NONE;
            ti.dstAccessMask = VK_ACCESS_NONE;
            ti.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        }
        cmdList.TransitionImageTo(&mImages[i], ti);
        cmdList.BlitImage(mImages[i], mImageAtlas, imageBlit, VK_FILTER_NEAREST);
        textureToCoordinates[i].left = float(currentWidth) / float(width);
        textureToCoordinates[i].right = float(currentWidth + srcExtent.width) / float(width);
        textureToCoordinates[i].bottom = float(srcExtent.height) / float(height);

        currentWidth += static_cast<i32>(srcExtent.width);
    }
    Vulkan::CommandList::TransitionInfo toShaderReadOnly{};
    {
        toShaderReadOnly.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    cmdList.TransitionImageTo(&mImageAtlas, toShaderReadOnly);

    /* Prepare material buffer */
    Vulkan::Buffer stagingBuffer(sizeof(ShaderMaterial), mMaterials.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                 VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);

    ShaderMaterial *materialData = (ShaderMaterial *)stagingBuffer.GetData();
    for (u32 i = 0; i < mMaterials.size(); ++i)
    {
        materialData[i].mask = 0;
        materialData[i].color = mMaterials[i].color;
        if (mMaterials[i].textureIndex != -1)
        {
            auto coordinates = textureToCoordinates.find(mMaterials[i].textureIndex);
            ThrowIfFailed(coordinates != textureToCoordinates.end(), "Unable to find coordinates for texture index ",
                          mMaterials[i].textureIndex);
            materialData[i].textureLeft = coordinates->second.left;
            materialData[i].textureRight = coordinates->second.right;
            materialData[i].textureBottom = coordinates->second.bottom;
            materialData[i].mask |= MATERIAL_HAS_TEXTURE;
        }
    }

    Vulkan::Buffer materialBuffer(sizeof(ShaderMaterial), mMaterials.size(),
                                  VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);

    cmdList.CopyBuffer(materialBuffer, stagingBuffer);
    cmdList.AddLocalBuffer(std::move(stagingBuffer));
    mMaterialBuffer = std::move(materialBuffer);

    /* TODO JNR After getting rid of the temporary images, remove ExecuteCallbackOnFinish from CommandList*/
    cmdList.ExecuteCallbackOnFinish([&] {
        SHOWINFO("Clearing old images from atlas");
        mImages.clear();
    });
}

unsigned char *MaterialManager::ReadImage(std::string_view path, i32 &width, i32 &height, i32 &channels,
                                          u32 desiredChannels)
{
    auto resolvedPath = Jnrlib::ResolvePath(path).string();
    stbi_uc *pixels = stbi_load(resolvedPath.c_str(), &width, &height, &channels, desiredChannels);
    ThrowIfFailed(pixels != nullptr, "Unable to load image from path ", path);

    return pixels;
}

void MaterialManager::FreeImage(unsigned char *pixels)
{
    stbi_image_free(pixels);
}
} // namespace Managers
