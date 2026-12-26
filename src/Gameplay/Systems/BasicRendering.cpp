#include "BasicRendering.h"

#include "Application.h"

#include "Check.h"
#include "Gameplay/Components/Base.h"
#include "Gameplay/Components/Mesh.h"
#include "Gameplay/Components/Renderable.h"
#include "Gameplay/Components/Update.h"
#include "Gameplay/Managers/MaterialManager.h"
#include "Renderer/ShaderStructs.h"
#include "Renderer/Vulkan/CommandList.h"
#include "Renderer/Vulkan/Renderer.h"
#include "Utils/Constants.h"
#include "Utils/Vertex.h"

namespace Systems
{
namespace BasicRendering
{

RenderSystem::RenderSystem() : mPipeline("SimplePipeline")
{
    mPerFrameBuffer = Vulkan::Buffer(sizeof(glm::mat4x4), 1, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                     VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    mPerSceneBuffer = Vulkan::Buffer(sizeof(PerSceneBuffer), 1, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    StateInit();
}

void RenderSystem::StateInit()
{
    /* Create a simple root signature*/
    {
        mDescriptorSet.AddStorageBuffer(0, 1);
        mDescriptorSet.AddInputBuffer(1, 1);
        mDescriptorSet.AddInputBuffer(2, 1);
        mDescriptorSet.AddStorageBuffer(3, 1);
        mDescriptorSet.AddCombinedImageSampler(4, nullptr);
        mDescriptorSet.Bake(Constants::MAX_IN_FLIGHT_FRAMES);
    }
    {
        mRootSignature.AddPushRange<BasicPushConstant>(0, 1);
        mRootSignature.AddDescriptorSet(&mDescriptorSet);
    }
    mRootSignature.Bake();
    OnResize();
}

void RenderSystem::OnResize()
{
    /* Create simple mPipeline */
    glm::vec2 windowDimensions = Application::Get()->GetWindowDimensions();
    VkViewport viewport = {};
    {
        viewport.width = windowDimensions.x;
        viewport.height = windowDimensions.y;
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        viewport.x = 0;
        viewport.y = 0;
    }
    VkRect2D scissor = {};
    {
        scissor.offset = {0, 0};
        scissor.extent = {(u32)windowDimensions.x, (u32)windowDimensions.y};
    }

    auto renderer = Vulkan::Renderer::Get();
    mPipeline.Clear();
    {
        mPipeline.SetRootSignature(&mRootSignature);
        mPipeline.SetRasterizationSamples(renderer->GetMsaaSamples());
        mPipeline.AddShader("basic.vert.spv");
        mPipeline.AddShader("basic.frag.spv");
    }
    {
        auto &viewportState = mPipeline.GetViewportStateCreateInfo();
        viewportState.viewportCount = 1;
        viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1;
        viewportState.pScissors = &scissor;
    }
    {
        /* TODO: Cull back faces */
        auto &rasterizationState = mPipeline.GetRasterizationStateCreateInfo();
        rasterizationState.cullMode = VkCullModeFlagBits::VK_CULL_MODE_NONE;
    }
    VkPipelineColorBlendAttachmentState attachmentInfo{};
    {
        auto &blendState = mPipeline.GetColorBlendStateCreateInfo();
        attachmentInfo.blendEnable = VK_FALSE;
        attachmentInfo.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

        blendState.attachmentCount = 1;
        blendState.pAttachments = &attachmentInfo;
    }
    auto vertexPositionAttributeDescription = VertexPositionNormalTexture::GetInputAttributeDescription();
    auto vertexPositionBindingDescription = VertexPositionNormalTexture::GetInputBindingDescription();
    {
        auto &vertexInput = mPipeline.GetVertexInputStateCreateInfo();
        vertexInput.vertexAttributeDescriptionCount = (u32)vertexPositionAttributeDescription.size();
        vertexInput.pVertexAttributeDescriptions = vertexPositionAttributeDescription.data();
        vertexInput.vertexBindingDescriptionCount = (u32)vertexPositionBindingDescription.size();
        vertexInput.pVertexBindingDescriptions = vertexPositionBindingDescription.data();
    }
    {
        auto &depthState = mPipeline.GetDepthStencilStateCreateInfo();
        depthState.depthTestEnable = VK_TRUE;
        depthState.depthWriteEnable = VK_TRUE;
        depthState.depthBoundsTestEnable = VK_TRUE;
        depthState.depthCompareOp = VK_COMPARE_OP_LESS;
        depthState.depthBoundsTestEnable = VK_TRUE;
        depthState.minDepthBounds = 0.0f;
        depthState.maxDepthBounds = 1.0f;
    }
    /* Render directly to the backbuffer and depth stencil but they must have
     * been bound before actully rendering */
    mPipeline.AddBackbufferColorOutput();
    mPipeline.SetBackbufferDepthStencilOutput();
    mPipeline.Bake();
}

void RenderSystem::UpdateCamera(Camera const &camera)
{
    auto viewProjectionMatrix = camera.GetProjection() * camera.GetView();
    mPerFrameBuffer.Copy(&viewProjectionMatrix);
}

void RenderSystem::ResizeWorldBufferIfNeeded(u32 objectCount, u32 currentFrameIndex)
{
    auto &currentWorldBuffer = mPerApplicationFrame[currentFrameIndex].worldBuffer;
    if (objectCount > currentWorldBuffer.GetCount()) [[unlikely]]
    {
        currentWorldBuffer = Vulkan::Buffer(sizeof(BasicPerObjectInfo), objectCount, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
        mIsDirty = true;
    }
}

void RenderSystem::Render(Vulkan::CommandList &cmdList, u32 currentFrameIndex, entt::registry const &registry,
                          u32 objectCount)
{
    ResizeWorldBufferIfNeeded(objectCount, currentFrameIndex);

    auto &currentWorldBuffer = mPerApplicationFrame[currentFrameIndex].worldBuffer;

    auto updatables = registry.view<const Components::Base, const Components::Update>();
    for (auto const &[entity, base, update] : updatables.each())
    {
        if (update.dirtyFrames)
        {
            auto *info = (BasicPerObjectInfo *)currentWorldBuffer.GetElement(update.bufferIndex);
            info->world = base.world;
        }
    }

    CHECK_FATAL(mVertexBuffer, "A vertex buffer was not specified");
    CHECK_FATAL(mIndexBuffer, "A index buffer was not specified");

    if (mIsDirty) [[unlikely]]
    {
        /* TODO: To research if recording everything in a secondary command
         * buffer and just executing that instead of re-recording makes sense */

        auto materialManager = Managers::MaterialManager::Get();
        auto renderer = Vulkan::Renderer::Get();
        mDescriptorSet.SetActiveInstance(currentFrameIndex);
        mDescriptorSet.BindStorageBuffer(currentWorldBuffer, 0);
        mDescriptorSet.BindInputBuffer(mPerFrameBuffer, 1);
        mDescriptorSet.BindInputBuffer(mPerSceneBuffer, 2);
        mDescriptorSet.BindStorageBuffer(materialManager->GetMaterialBuffer(), 3);
        mDescriptorSet.BindCombinedImageSampler(4, materialManager->GetAtlasImage(), VK_IMAGE_ASPECT_COLOR_BIT,
                                                renderer->GetLinearSampler());
        mIsDirty = false;
    }

    cmdList.BindVertexBuffer(*mVertexBuffer, 0);
    cmdList.BindIndexBuffer(*mIndexBuffer);
    cmdList.BindPipeline(mPipeline);
    cmdList.BindDescriptorSet(mDescriptorSet, currentFrameIndex, mRootSignature);

    auto meshes = registry.view<const Components::Update, const Components::Mesh, const Components::Renderable>();
    for (auto const &[entity, update, mesh, render] : meshes.each())
    {
        BasicPushConstant pushConstant{.objectIndex = update.bufferIndex, .materialIndex = render.materialIndex};
        cmdList.BindPushRange<BasicPushConstant>(mRootSignature, 0, 1, &pushConstant);
        cmdList.DrawIndexedInstanced(mesh.indices.indexCount, mesh.indices.firstIndex, mesh.indices.firstVertex);
    }
}

} // namespace BasicRendering
} // namespace Systems
