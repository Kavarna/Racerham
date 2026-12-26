#include "CommandList.h"
#include "Image.h"
#include "Pipeline.h"
#include "RenderPass.h"
#include "Renderer.h"
#include "RootSignature.h"
#include "VulkanLoader.h"
#include "vulkan/vulkan_core.h"

using namespace Vulkan;

CommandList::CommandList(CommandListType cmdListType) : mType(cmdListType)
{
    auto renderer = Renderer::Get();
    u32 queueIndex = (u32)(-1);
    if (cmdListType == CommandListType::Graphics)
        queueIndex = renderer->mQueueIndices.graphicsFamily.value();
    ThrowIfFailed(queueIndex != (u32)(-1), "Invalid command list provided");

    VkCommandPoolCreateInfo poolInfo{};
    {
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = queueIndex;
    }

    vkThrowIfFailed(jnrCreateCommandPool(renderer->mDevice, &poolInfo, nullptr, &mCommandPool));
}

CommandList::~CommandList()
{
    auto device = Renderer::Get()->GetDevice();
    jnrDestroyCommandPool(device, mCommandPool, nullptr);
}

void CommandList::Init(u32 numCommandBuffers)
{
    ThrowIfFailed(numCommandBuffers > 0, "There should be at least one command buffer initialised");

    auto device = Renderer::Get()->GetDevice();
    ResetAll();

    mCommandBuffers.resize(numCommandBuffers);
    VkCommandBufferAllocateInfo allocInfo{};
    {
        allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocInfo.commandBufferCount = numCommandBuffers;
        allocInfo.commandPool = mCommandPool;
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    }

    vkThrowIfFailed(jnrAllocateCommandBuffers(device, &allocInfo, mCommandBuffers.data()));
}

void CommandList::ResetAll()
{
    auto device = Renderer::Get()->GetDevice();
    vkThrowIfFailed(jnrResetCommandPool(device, mCommandPool, 0));
}

void CommandList::Begin()
{
    VkCommandBufferBeginInfo beginInfo = {};
    {
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    }
    vkThrowIfFailed(jnrBeginCommandBuffer(mCommandBuffers[mActiveCommandIndex], &beginInfo));
    {
        /* Reset current recording info */
        mImageIndex = -1;
    }

    /* DSHOWINFO("[", (void *)mCommandBuffers[mActiveCommandIndex], "] Start
     * recording command buffer"); */
}

void CommandList::End()
{
    if (mImageIndex != -1)
    {
        /* Then we must have used the back buffer so transition it back */
        {
            TransitionInfo ti{};
            {
                ti.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                ti.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                ti.srcStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                ti.dstStage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
            }
            TransitionBackbufferTo(ti);
        }
    }

    vkThrowIfFailed(jnrEndCommandBuffer(mCommandBuffers[mActiveCommandIndex]));

    /* TODO: To be more correct, we could do this after the
     * CPUSynchronizationObject was triggered */
    mLayoutTracker.Flush();

    /*DSHOWINFO("[", (void *)mCommandBuffers[mActiveCommandIndex], "] Finish
     * recording command buffer");*/
}

void Vulkan::CommandList::CopyBuffer(Vulkan::Buffer &dst, Vulkan::Buffer const &src)
{
    CopyBuffer(dst, 0, src, 0);
}

void Vulkan::CommandList::CopyBuffer(Vulkan::Buffer &dst, u32 dstOffset, Vulkan::Buffer const &src)
{
    CopyBuffer(dst, dstOffset, src, 0);
}

void Vulkan::CommandList::CopyBuffer(Vulkan::Buffer &dst, u32 dstOffset, Vulkan::Buffer const &src, u32 srcOffset)
{
    ThrowIfFailed(dst.mCount >= src.mCount, "Cannot copy a larger buffer into a smaller one");

    VkBufferCopy copyInfo{};
    {
        copyInfo.srcOffset = srcOffset;
        copyInfo.dstOffset = dstOffset;
        copyInfo.size = src.GetElementSize() * src.mCount;
    }
    jnrCmdCopyBuffer(mCommandBuffers[mActiveCommandIndex], src.mBuffer, dst.mBuffer, 1, &copyInfo);
}

void Vulkan::CommandList::BlitImage(Vulkan::Image &src, Vulkan::Image &dst, VkImageBlit &imageBlit, VkFilter filter)
{
    jnrCmdBlitImage(mCommandBuffers[mActiveCommandIndex], src.mImage, mLayoutTracker.GetImageLayout(src), dst.mImage,
                    mLayoutTracker.GetImageLayout(dst), 1, &imageBlit, filter);
}

void Vulkan::CommandList::BindVertexBuffer(Vulkan::Buffer const &buffer, u32 firstIndex)
{
    VkDeviceSize offsets[] = {0};
    jnrCmdBindVertexBuffers(mCommandBuffers[mActiveCommandIndex], firstIndex, 1, &buffer.mBuffer, offsets);
}

void Vulkan::CommandList::BindIndexBuffer(Vulkan::Buffer const &buffer)
{
    VkIndexType indexType = VK_INDEX_TYPE_NONE_KHR;
    if (buffer.GetElementSize() == sizeof(u32))
        indexType = VK_INDEX_TYPE_UINT32;
    else if (buffer.GetElementSize() == sizeof(u16))
        indexType = VK_INDEX_TYPE_UINT16;
    else
        CHECK_FATAL(false, "Invalid index buffer size");

    jnrCmdBindIndexBuffer(mCommandBuffers[mActiveCommandIndex], buffer.mBuffer, 0, indexType);
}

void CommandList::Draw(u32 vertexCount, u32 firstVertex)
{
    jnrCmdDraw(mCommandBuffers[mActiveCommandIndex], vertexCount, 1, firstVertex, 0);
}

void Vulkan::CommandList::DrawIndexedInstanced(u32 indexCount, u32 firstIndex, u32 vertexOffset)
{
    jnrCmdDrawIndexed(mCommandBuffers[mActiveCommandIndex], indexCount, 1, firstIndex, vertexOffset, 0);
}

void CommandList::BindPipeline(Pipeline &pipeline)
{
    jnrCmdBindPipeline(mCommandBuffers[mActiveCommandIndex], VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.mPipeline);
}

void CommandList::BindDescriptorSet(DescriptorSet &set, u32 descriptorSetInstance, RootSignature &rootSignature)
{
    jnrCmdBindDescriptorSets(mCommandBuffers[mActiveCommandIndex], VK_PIPELINE_BIND_POINT_GRAPHICS,
                             rootSignature.mPipelineLayout, 0, 1, &set.mDescriptorSets[descriptorSetInstance], 0,
                             nullptr);
}

void CommandList::SetScissor(std::vector<VkRect2D> const &scissors)
{
    jnrCmdSetScissor(mCommandBuffers[mActiveCommandIndex], 0, (u32)scissors.size(), scissors.data());
}

void CommandList::SetViewports(std::vector<VkViewport> const &viewports)
{
    jnrCmdSetViewport(mCommandBuffers[mActiveCommandIndex], 0, (u32)viewports.size(), viewports.data());
}

void CommandList::TransitionBackbufferTo(TransitionInfo const &transitionInfo)
{
    auto renderer = Renderer::Get();
    VkImageMemoryBarrier imageMemoryBarrier{};
    {
        imageMemoryBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        imageMemoryBarrier.srcAccessMask = transitionInfo.srcAccessMask;
        imageMemoryBarrier.dstAccessMask = transitionInfo.dstAccessMask;
        imageMemoryBarrier.oldLayout = mLayoutTracker.GetBackbufferImageLayout(mImageIndex);
        imageMemoryBarrier.newLayout = transitionInfo.newLayout;
        imageMemoryBarrier.image = renderer->mSwapchainImages[mImageIndex];

        imageMemoryBarrier.subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        };
    }

    jnrCmdPipelineBarrier(mCommandBuffers[mActiveCommandIndex], transitionInfo.srcStage, transitionInfo.dstStage, 0, 0,
                          nullptr, 0, nullptr, 1, &imageMemoryBarrier);

    mLayoutTracker.TransitionBackBufferImage(mImageIndex, transitionInfo.newLayout);
}

void CommandList::TransitionImageTo(Image *img, TransitionInfo const &transitionInfo)
{
    VkImageAspectFlags aspectMask = 0;
    if (transitionInfo.newLayout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL)
    {
        aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
    }
    else if (transitionInfo.newLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
    {
        aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
        aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    else
    {
        aspectMask |= VK_IMAGE_ASPECT_COLOR_BIT;
    }
    VkImageMemoryBarrier imageMemoryBarrier{};
    {
        imageMemoryBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        imageMemoryBarrier.srcAccessMask = transitionInfo.srcAccessMask;
        imageMemoryBarrier.dstAccessMask = transitionInfo.dstAccessMask;
        imageMemoryBarrier.oldLayout = mLayoutTracker.GetImageLayout(*img);
        imageMemoryBarrier.newLayout = transitionInfo.newLayout;
        imageMemoryBarrier.image = img->mImage;

        imageMemoryBarrier.subresourceRange = {
            .aspectMask = aspectMask,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        };
    }

    /* Do not transition if the layout is already set */
    if (imageMemoryBarrier.oldLayout == imageMemoryBarrier.newLayout)
    {
        return;
    }

    jnrCmdPipelineBarrier(mCommandBuffers[mActiveCommandIndex], transitionInfo.srcStage, transitionInfo.dstStage, 0, 0,
                          nullptr, 0, nullptr, 1, &imageMemoryBarrier);

    mLayoutTracker.TransitionImage(*img, transitionInfo.newLayout);

    /*DSHOWINFO("[", (void *)mCommandBuffers[mActiveCommandIndex], "]
       Transitioning image ", img->mImage, " from layout
       ", string_VkImageLayout(imageMemoryBarrier.oldLayout), " to ",
              string_VkImageLayout(imageMemoryBarrier.newLayout));*/
}

void CommandList::CopyWholeBufferToImage(Image *image, Buffer *buffer)
{
    ThrowIfFailed(image->mExtent2D.width * image->mExtent2D.height == buffer->mCount, "Invalid image");
    ThrowIfFailed(image->mCreateInfo.imageType == VK_IMAGE_TYPE_2D, "Can only copy 2d images");

    VkImageAspectFlags imageAspectFlags = 0;
    for (auto const &[key, value] : image->mImageViews)
    {
        imageAspectFlags |= key;
    }
    VkImageSubresourceLayers imageLayers = {};
    {
        imageLayers.mipLevel = 0;
        imageLayers.layerCount = image->mCreateInfo.arrayLayers;
        imageLayers.baseArrayLayer = 0;
        imageLayers.aspectMask = imageAspectFlags;
    }
    VkExtent3D imageExtent{.width = image->mExtent2D.width, .height = image->mExtent2D.height, .depth = 1};
    VkBufferImageCopy region{};
    {
        region.bufferImageHeight = image->mExtent2D.height;
        region.bufferOffset = 0;
        region.bufferRowLength = image->mExtent2D.width;
        region.imageExtent = imageExtent;
        region.imageOffset = VkOffset3D{.x = 0, .y = 0, .z = 0};
        region.imageSubresource = imageLayers;
    }
    jnrCmdCopyBufferToImage(mCommandBuffers[mActiveCommandIndex], buffer->mBuffer, image->mImage,
                            mLayoutTracker.GetImageLayout(*image), 1, &region);
}

void CommandList::BuildAccelerationStructures(
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> const &geometryInfo,
    std::vector<VkAccelerationStructureBuildRangeInfoKHR *> const &blasRangeInfo)
{
    CHECK_FATAL(blasRangeInfo.size() == geometryInfo.size(),
                "Ranges have the same number of elements as geometry info");

    jnrCmdBuildAccelerationStructuresKHR(mCommandBuffers[mActiveCommandIndex], geometryInfo.size(), geometryInfo.data(),
                                         blasRangeInfo.data());
}

u32 CommandList::GetCurrentBackbufferIndex()
{
    ThrowIfFailed(mImageIndex != -1, "Can't retrieve the backbuffer index without beginnig on a backbuffer");
    return mImageIndex;
}

#if USE_RENDERPASS
void CommandList::BeginRenderPassOnBackbuffer(RenderPass *rp, std::vector<Framebuffer *> const &fb,
                                              float const *clearColor)
{
    if (mBackbufferAvailableSyncIndex == -1)
        mBackbufferAvailableSyncIndex = GetNewSyncObjectIndex();

    auto renderer = Renderer::Get();
    mImageIndex = renderer->AcquireNextImage(mGPUSynchronizationObjects[mBackbufferAvailableSyncIndex]);

    VkClearValue clearValue = {};
    memcpy(clearValue.color.float32, clearColor, sizeof(float) * 4);

    auto pClearValue = &clearValue;
    VkRenderPassBeginInfo rpInfo = {};
    {
        rpInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpInfo.renderPass = rp->mRenderpass;
        rpInfo.framebuffer = fb[mImageIndex]->mFramebuffer;
        rpInfo.renderArea.offset = {0, 0};
        rpInfo.renderArea.extent = {fb[mImageIndex]->mWidth, fb[mImageIndex]->mHeight};
        rpInfo.clearValueCount = 1;
        rpInfo.pClearValues = pClearValue;
    }
    jnrCmdBeginRenderPass(mCommandBuffers[mActiveCommandIndex], &rpInfo, VK_SUBPASS_CONTENTS_INLINE);
}

void CommandList::EndRenderPass()
{
    jnrCmdEndRenderPass(mCommandBuffers[mActiveCommandIndex]);
}

#endif /* USE_RENDERPASS */

void CommandList::BeginRenderingOnBackbuffer(float const backgroundColor[4], Image *depth, bool useStencil,
                                             Image *multisampleColor)
{
    if (mBackbufferAvailableSyncIndex == -1) [[unlikely]]
        mBackbufferAvailableSyncIndex = GetNewSyncObjectIndex();

    /* TODO: Maybe batch all these transitions? */
    auto renderer = Renderer::Get();
    mImageIndex = renderer->AcquireNextImage(mGPUSynchronizationObjects[mBackbufferAvailableSyncIndex]);
    {
        TransitionInfo ti{};
        {
            ti.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            ti.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ti.srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            ti.dstStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        }
        TransitionBackbufferTo(ti);
    }

    if (depth)
    {
        /* Transition image to depth */
        TransitionInfo ti{};
        {
            ti.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            ti.newLayout = useStencil ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                      : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            ti.srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            ti.dstStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        }
        TransitionImageTo(depth, ti);
    }

    if (multisampleColor)
    {
        TransitionInfo ti{};
        ti.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        ti.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ti.srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        ti.dstStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        TransitionImageTo(multisampleColor, ti);
    }

    VkClearValue clearValue{};
    memcpy(clearValue.color.float32, backgroundColor, sizeof(float) * 4);
    VkRenderingAttachmentInfo colorAttachment{};
    {
        colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colorAttachment.imageView = multisampleColor
                                        ? multisampleColor->GetImageView(VK_IMAGE_ASPECT_COLOR_BIT).GetView()
                                        : renderer->GetSwapchainImageView(mImageIndex);
        colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorAttachment.clearValue = clearValue;
        if (multisampleColor)
        {
            colorAttachment.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            colorAttachment.resolveImageView = renderer->GetSwapchainImageView(mImageIndex);
            colorAttachment.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
    }

    VkImageAspectFlags depthAspectFlags = VK_IMAGE_ASPECT_DEPTH_BIT;
    depthAspectFlags |= useStencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0;
    auto depthImageView = depth->GetImageView(depthAspectFlags);
    VkRenderingAttachmentInfo depthAttachment{};
    {
        VkClearValue clearValue{};
        clearValue.depthStencil.depth = 1.0f;
        clearValue.depthStencil.stencil = 0;
        depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depthAttachment.imageLayout =
            useStencil ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depthAttachment.imageView = depthImageView.GetView();
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthAttachment.clearValue = clearValue;
    }
    VkRenderingInfo renderingInfo{};
    {
        renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        renderingInfo.colorAttachmentCount = 1;
        renderingInfo.pColorAttachments = &colorAttachment;
        renderingInfo.pDepthAttachment = depth != nullptr ? &depthAttachment : nullptr;
        renderingInfo.pStencilAttachment = useStencil ? &depthAttachment : nullptr;
        renderingInfo.renderArea = {.offset = VkOffset2D{.x = 0, .y = 0}, .extent = renderer->GetBackbufferExtent()};
        renderingInfo.viewMask = 0;
        renderingInfo.layerCount = 1;
    }

    jnrCmdBeginRendering(mCommandBuffers[mActiveCommandIndex], &renderingInfo);
}

void CommandList::BeginRenderingOnImage(Image *img, float const backgroundColor[4], Image *depth, bool useStencil)
{
    BeginRenderingOnImages({img}, backgroundColor, depth, useStencil);
}

void CommandList::BeginRenderingOnImages(std::vector<Image *> imgs, float const backgroundColor[4], Image *depth,
                                         bool useStencil)
{
    ThrowIfFailed(!imgs.empty(), "BeginRenderingOnImages requires at least one color attachment");
    ThrowIfFailed(imgs[0] != nullptr, "BeginRenderingOnImages received a null color attachment");
    VkExtent2D extent = imgs[0]->GetExtent2D();
    VkSampleCountFlagBits samples = imgs[0]->GetSampleCount();

    std::vector<VkRenderingAttachmentInfo> colorAttachments;
    colorAttachments.reserve(imgs.size());
    for (Image *image : imgs)
    {
        ThrowIfFailed(image != nullptr, "BeginRenderingOnImages received a null color attachment");
        VkExtent2D currentExtent = image->GetExtent2D();
        ThrowIfFailed(currentExtent.width == extent.width && currentExtent.height == extent.height,
                      "Color attachments must have matching extents");
        ThrowIfFailed(image->GetSampleCount() == samples, "Color attachments must have matching sample counts");

        TransitionInfo ti{};
        ti.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        ti.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ti.srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        ti.dstStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        TransitionImageTo(image, ti);

        VkRenderingAttachmentInfo attachment{};
        attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachment.imageView = image->GetImageView(VK_IMAGE_ASPECT_COLOR_BIT).GetView();
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        memcpy(attachment.clearValue.color.float32, backgroundColor, sizeof(float) * 4);
        colorAttachments.emplace_back(attachment);
    }

    VkRenderingAttachmentInfo depthAttachment{};
    if (depth)
    {
        VkExtent2D depthExtent = depth->GetExtent2D();
        ThrowIfFailed(depthExtent.width == extent.width && depthExtent.height == extent.height,
                      "Depth and color attachments must have matching extents");
        ThrowIfFailed(depth->GetSampleCount() == samples,
                      "Depth and color attachments must have matching sample counts");
        TransitionInfo ti{};
        ti.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        ti.newLayout =
            useStencil ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        ti.srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        ti.dstStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        TransitionImageTo(depth, ti);

        depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depthAttachment.imageLayout = ti.newLayout;
        depthAttachment.imageView =
            depth->GetImageView(VK_IMAGE_ASPECT_DEPTH_BIT | (useStencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)).GetView();
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthAttachment.clearValue.depthStencil = {1.0f, 0};
    }

    VkRenderingInfo renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    renderingInfo.renderArea = {.offset = {0, 0}, .extent = extent};
    renderingInfo.layerCount = 1;
    renderingInfo.colorAttachmentCount = (u32)colorAttachments.size();
    renderingInfo.pColorAttachments = colorAttachments.data();
    renderingInfo.pDepthAttachment = depth ? &depthAttachment : nullptr;
    renderingInfo.pStencilAttachment = (depth && useStencil) ? &depthAttachment : nullptr;
    jnrCmdBeginRendering(mCommandBuffers[mActiveCommandIndex], &renderingInfo);
}

void CommandList::EndRendering()
{
    jnrCmdEndRendering(mCommandBuffers[mActiveCommandIndex]);
}

void Vulkan::CommandList::ExecuteCallbackOnFinish(std::function<void()> callback)
{
    mCallbacksOnFinish.push_back(callback);
}

void Vulkan::CommandList::AddLocalBuffer(Buffer &&buffer)
{
    mMemoryTracker.AddBuffer(std::move(buffer));
}

void Vulkan::CommandList::AddLocalImage(Image &&image)
{
    mMemoryTracker.AddImage(std::move(image));
}

void CommandList::Submit(CPUSynchronizationObject const &signalWhenFinished)
{
    auto renderer = Renderer::Get();
    VkSubmitInfo submitInfo{};
    {
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount = (u32)mCommandBuffers.size();
        submitInfo.pCommandBuffers = mCommandBuffers.data();
        submitInfo.waitSemaphoreCount = 0;
        submitInfo.pWaitSemaphores = nullptr;
        submitInfo.pWaitDstStageMask = nullptr;
        submitInfo.signalSemaphoreCount = 0;
        submitInfo.pSignalSemaphores = nullptr;
    }

    if (mType == CommandListType::Graphics)
    {
        vkThrowIfFailed(jnrQueueSubmit(renderer->mGraphicsQueue, 1, &submitInfo, signalWhenFinished));
    }
    signalWhenFinished.ExecuteOnFinish([&] { mMemoryTracker.Flush(); });
    for (auto callback : mCallbacksOnFinish)
    {
        signalWhenFinished.ExecuteOnFinish(callback);
    }
}

void CommandList::SubmitToScreen(CPUSynchronizationObject const &signalWhenFinished)
{
    if (mRenderingFinishedSyncIndex == -1)
        mRenderingFinishedSyncIndex = GetNewSyncObjectIndex();

    auto renderer = Renderer::Get();
    {
        /* Submit the command buffers */
        VkSemaphore waitSemaphores[] = {mGPUSynchronizationObjects[mBackbufferAvailableSyncIndex]};
        VkSemaphore signalSemaphores[] = {mGPUSynchronizationObjects[mRenderingFinishedSyncIndex]};

        VkPipelineStageFlags waitStages[] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};

        VkSubmitInfo submitInfo{};
        {
            submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submitInfo.commandBufferCount = (u32)mCommandBuffers.size();
            submitInfo.pCommandBuffers = mCommandBuffers.data();
            submitInfo.waitSemaphoreCount = ARRAYSIZE(waitSemaphores);
            submitInfo.pWaitSemaphores = waitSemaphores;
            submitInfo.pWaitDstStageMask = waitStages;
            submitInfo.signalSemaphoreCount = ARRAYSIZE(signalSemaphores);
            submitInfo.pSignalSemaphores = signalSemaphores;
        }

        if (mType == CommandListType::Graphics)
        {
            vkThrowIfFailed(jnrQueueSubmit(renderer->mGraphicsQueue, 1, &submitInfo, signalWhenFinished));
        }
    }

    {
        VkSemaphore waitSemaphores[] = {mGPUSynchronizationObjects[mRenderingFinishedSyncIndex]};
        VkSwapchainKHR swapchains[] = {renderer->mSwapchain};
        u32 imageIndices[] = {(u32)mImageIndex};

        VkPresentInfoKHR presentInfo{};
        {
            presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            presentInfo.pWaitSemaphores = waitSemaphores;
            presentInfo.waitSemaphoreCount = ARRAYSIZE(waitSemaphores);
            presentInfo.swapchainCount = ARRAYSIZE(swapchains);
            presentInfo.pSwapchains = swapchains;
            presentInfo.pImageIndices = imageIndices;
        }

        vkThrowIfFailed(jnrQueuePresentKHR(renderer->mPresentQueue, &presentInfo));
    }
    signalWhenFinished.ExecuteOnFinish([&] { mMemoryTracker.Flush(); });
    for (auto callback : mCallbacksOnFinish)
    {
        signalWhenFinished.ExecuteOnFinish(callback);
    }
}

void CommandList::SubmitAndWait()
{
    CPUSynchronizationObject cpuWait;
    Submit(cpuWait);
    cpuWait.Wait();
}
