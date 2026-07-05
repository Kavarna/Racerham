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

namespace Managers
{
u32 MaterialManager::LoadImage(std::string_view path, Vulkan::CommandList &cmdList)
{
    auto resolvedPath = Jnrlib::ResolvePath(path).string();
    path = resolvedPath;
    int width, height, channels;
    unsigned char *pixels = stbi_load(path.data(), &width, &height, &channels, 4);
    ThrowIfFailed(pixels != nullptr, "Unable to load image from path ", path);

    Vulkan::Buffer stagingBuffer(sizeof(u32), width * height, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                 VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    stagingBuffer.Copy(pixels);
    stbi_image_free(pixels);

    Vulkan::Image::Info2D imageInfo;
    {
        imageInfo.width = width;
        imageInfo.height = height;
        imageInfo.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT; /* TODO JNR - when moving this
                                                         function to a separate loader, this should be improved */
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
    /* Prepare material buffer */
    Vulkan::Buffer stagingBuffer(sizeof(Material), mMaterials.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                 VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    stagingBuffer.Copy(mMaterials.data());

    Vulkan::Buffer materialBuffer(sizeof(Material), mMaterials.size(),
                                  VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);

    cmdList.CopyBuffer(materialBuffer, stagingBuffer);
    cmdList.AddLocalBuffer(std::move(stagingBuffer));
    mMaterialBuffer = std::move(materialBuffer);

    /* Prepare texture array */
}
} // namespace Managers
