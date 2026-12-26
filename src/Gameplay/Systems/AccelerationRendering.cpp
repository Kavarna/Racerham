#include "AccelerateRendering.h"

#include "Renderer/Vulkan/CommandList.h"
#include "Renderer/Vulkan/MemoryAllocator.h"
#include "Renderer/Vulkan/VulkanLoader.h"
#include "Utils/Constants.h"
#include "Utils/Vertex.h"
#include "vulkan/vulkan_core.h"

namespace Systems
{
namespace AccelerateRendering
{
AccelerationStructures::~AccelerationStructures()
{
    for (u32 i = 0; i < Constants::MAX_IN_FLIGHT_FRAMES; ++i)
    {
        ClearAccelerationStructures(i);
    }
}

void AccelerationStructures::Bake(Vulkan::CommandList &cmdList, u32 currentFrameIndex, entt::registry &registry,
                                  u32 objectCount, Vulkan::Buffer *vertexBuffer, Vulkan::Buffer *indexBuffer)
{
    auto &currentFrameData = mPerFrameData[currentFrameIndex];
    if (currentFrameData.perMeshInfo.size() != objectCount)
    {
        ClearAccelerationStructures(currentFrameIndex);
        currentFrameData.perMeshInfo.resize(objectCount);
        auto meshes = registry.view<Components::Base, Components::Update, Components::Mesh>();
        for (auto [entity, base, update, mesh] : meshes.each())
        {
            CreateBlasAccelerationStructure(cmdList, currentFrameIndex, base, update, mesh, vertexBuffer, indexBuffer);
        }
        CreateTlasAccelerationStructure(cmdList, currentFrameIndex, objectCount);
    }
    else
    {
        auto meshes = registry.view<Components::Base, Components::Update, Components::Mesh>();
        bool isDirty = false;
        for (auto [entity, base, update, mesh] : meshes.each())
        {
            if (update.dirtyFrames)
            {
                currentFrameData.perMeshInfo[update.bufferIndex].instances[0].transform =
                    GetTransformMatrix(base.world);

                auto *instanceData = reinterpret_cast<VkAccelerationStructureInstanceKHR *>(
                    currentFrameData.instanceBuffer.GetElement(update.bufferIndex));
                instanceData->transform = currentFrameData.perMeshInfo[update.bufferIndex].instances[0].transform;

                isDirty = true;
            }
        }
        if (isDirty)
        {
            UpdateTlas(cmdList, currentFrameIndex, objectCount);
        }
    }
}

void AccelerationStructures::ClearAccelerationStructures(u32 frameIndex)
{
    auto device = Vulkan::Renderer::Get()->GetDevice();
    auto &currentFrameData = mPerFrameData[frameIndex];
    for (auto &info : currentFrameData.perMeshInfo)
    {
        jnrDestroyAccelerationStructureKHR(device, info.accelerationStructure, nullptr);
    }
    jnrDestroyAccelerationStructureKHR(device, mPerFrameData[frameIndex].tlasAccelerationStructure, nullptr);
    currentFrameData.perMeshInfo.clear();
}

void AccelerationStructures::CreateBlasAccelerationStructure(Vulkan::CommandList &cmdList, u32 currentFrameIndex,
                                                             Components::Base const &base,
                                                             Components::Update const &update,
                                                             Components::Mesh const &mesh, Vulkan::Buffer *vertexBuffer,
                                                             Vulkan::Buffer *indexBuffer)
{
    auto renderer = Vulkan::Renderer::Get();
    VkDevice device = renderer->GetDevice();

    VkDeviceAddress indexBufferStart = indexBuffer->GetDeviceAddress();

    VkAccelerationStructureGeometryTrianglesDataKHR triangleData = {};
    {
        triangleData.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        triangleData.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        triangleData.vertexStride = sizeof(VertexPositionNormalTexture);
        triangleData.maxVertex = mesh.indices.vertexCount - 1;
        triangleData.indexType = VK_INDEX_TYPE_UINT32;
        triangleData.vertexData.deviceAddress =
            vertexBuffer->GetDeviceAddress() +
            (VkDeviceAddress)mesh.indices.firstVertex * sizeof(VertexPositionNormalTexture);
        triangleData.indexData.deviceAddress =
            indexBufferStart + (VkDeviceAddress)mesh.indices.firstIndex * sizeof(u32);
    }

    VkAccelerationStructureGeometryDataKHR geometryData = {};
    {
        geometryData.triangles = triangleData;
    }

    VkAccelerationStructureGeometryKHR blasGeometry = {};
    {
        blasGeometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        blasGeometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        blasGeometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
        blasGeometry.geometry = geometryData;
    }

    VkAccelerationStructureBuildGeometryInfoKHR blasBuildGeometryInfo = {};
    {
        blasBuildGeometryInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        blasBuildGeometryInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        blasBuildGeometryInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        blasBuildGeometryInfo.geometryCount = 1;
        blasBuildGeometryInfo.pGeometries = &blasGeometry;
    }

    u32 primitiveCount = mesh.indices.indexCount / 3;

    VkAccelerationStructureBuildSizesInfoKHR buildSizesInfo = {};
    {
        buildSizesInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    }
    jnrGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                             &blasBuildGeometryInfo, &primitiveCount, &buildSizesInfo);

    PerMeshInfo &meshInfo = mPerFrameData[currentFrameIndex].perMeshInfo[update.bufferIndex];
    Vulkan::Buffer scratchBuffer(1, buildSizesInfo.buildScratchSize,
                                 VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);

    VkDeviceAddress scratchAddress = scratchBuffer.GetDeviceAddress();

    blasBuildGeometryInfo.scratchData.deviceAddress = scratchAddress;
    meshInfo.blasBuffer = Vulkan::Buffer(1, buildSizesInfo.accelerationStructureSize,
                                         VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                                             VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT_KHR |
                                             VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);

    VkAccelerationStructureCreateInfoKHR blasCreateInfo = {};
    {
        blasCreateInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
        blasCreateInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        blasCreateInfo.buffer = meshInfo.blasBuffer.GetVulkanBuffer();
        blasCreateInfo.size = buildSizesInfo.accelerationStructureSize;
        blasCreateInfo.offset = 0;
    }

    vkThrowIfFailed(
        jnrCreateAccelerationStructureKHR(device, &blasCreateInfo, nullptr, &meshInfo.accelerationStructure));

    blasBuildGeometryInfo.dstAccelerationStructure = meshInfo.accelerationStructure;

    VkAccelerationStructureBuildRangeInfoKHR blasRangeInfo{
        .primitiveCount = primitiveCount,
        .primitiveOffset = 0,
        .firstVertex = 0,
        .transformOffset = 0,
    };

    cmdList.BuildAccelerationStructures({blasBuildGeometryInfo}, {&blasRangeInfo});

    cmdList.AddLocalBuffer(std::move(scratchBuffer));

    VkTransformMatrixKHR world = GetTransformMatrix(base.world);

    VkAccelerationStructureDeviceAddressInfoKHR blassAddressInfo = {
        .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR,
        .pNext = nullptr,
        .accelerationStructure = meshInfo.accelerationStructure};
    VkDeviceAddress blassAddress = jnrGetAccelerationStructureDeviceAddressKHR(device, &blassAddressInfo);
    VkAccelerationStructureInstanceKHR instance = {.transform = world,
                                                   .instanceCustomIndex = update.bufferIndex,
                                                   .mask = 0xFF,
                                                   .accelerationStructureReference = blassAddress};
    meshInfo.instances.push_back(instance);
}

void AccelerationStructures::CreateTlasAccelerationStructure(Vulkan::CommandList &cmdList, u32 currentFrameIndex,
                                                             u32 objectCount)
{
    auto renderer = Vulkan::Renderer::Get();
    VkDevice device = renderer->GetDevice();

    auto &perFrameData = mPerFrameData[currentFrameIndex];
    u32 totalInstances = objectCount; /* TODO: This should be better */
    perFrameData.instanceBuffer =
        Vulkan::Buffer(sizeof(VkAccelerationStructureInstanceKHR), totalInstances,
                       VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT_KHR |
                           VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
                       VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    for (u32 i = 0; i < perFrameData.perMeshInfo.size(); ++i)
    {
        CHECK_FATAL(perFrameData.perMeshInfo[i].instances.size() == 1,
                    "Blas can only be created from meshes with 1 instance per blas for now");
        auto *instance =
            reinterpret_cast<VkAccelerationStructureInstanceKHR *>(perFrameData.instanceBuffer.GetElement(i));

        *instance = perFrameData.perMeshInfo[i].instances[0];
    }

    VkDeviceAddress instanceAddress = perFrameData.instanceBuffer.GetDeviceAddress();
    VkAccelerationStructureGeometryInstancesDataKHR instancesData = {};
    {
        instancesData.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        instancesData.arrayOfPointers = VK_FALSE;
        instancesData.data.deviceAddress = instanceAddress;
    }

    VkAccelerationStructureGeometryDataKHR geometryData = {};
    {
        geometryData.instances = instancesData;
    }

    VkAccelerationStructureGeometryKHR tlasGeometry = {};
    {
        tlasGeometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        tlasGeometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        tlasGeometry.geometry = geometryData;
    }

    VkAccelerationStructureBuildGeometryInfoKHR tlasBuildGeometryInfo = {};
    {
        tlasBuildGeometryInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        tlasBuildGeometryInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        tlasBuildGeometryInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        tlasBuildGeometryInfo.geometryCount = 1;
        tlasBuildGeometryInfo.pGeometries = &tlasGeometry;
        tlasBuildGeometryInfo.flags = VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
    }

    u32 primitiveCount = objectCount;

    VkAccelerationStructureBuildSizesInfoKHR tlasBuildSizes = {};
    {
        tlasBuildSizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    }
    jnrGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                             &tlasBuildGeometryInfo, &primitiveCount, &tlasBuildSizes);

    perFrameData.tlasScratchBuffer =
        Vulkan::Buffer(1, tlasBuildSizes.buildScratchSize,
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT_KHR);
    tlasBuildGeometryInfo.scratchData.deviceAddress = perFrameData.tlasScratchBuffer.GetDeviceAddress();

    perFrameData.tlasBuffer = Vulkan::Buffer(1, tlasBuildSizes.accelerationStructureSize,
                                             VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                                                 VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT_KHR |
                                                 VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR);

    VkAccelerationStructureCreateInfoKHR tlasCreateInfo = {};
    {
        tlasCreateInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
        tlasCreateInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        tlasCreateInfo.buffer = perFrameData.tlasBuffer.GetVulkanBuffer();
        tlasCreateInfo.size = tlasBuildSizes.accelerationStructureSize;
        tlasCreateInfo.offset = 0;
    }

    vkThrowIfFailed(
        jnrCreateAccelerationStructureKHR(device, &tlasCreateInfo, nullptr, &perFrameData.tlasAccelerationStructure));

    tlasBuildGeometryInfo.dstAccelerationStructure = perFrameData.tlasAccelerationStructure;

    VkAccelerationStructureBuildRangeInfoKHR tlasRangeInfo{
        .primitiveCount = totalInstances,
        .primitiveOffset = 0,
        .firstVertex = 0,
        .transformOffset = 0,
    };

    cmdList.BuildAccelerationStructures({tlasBuildGeometryInfo}, {&tlasRangeInfo});
}

void AccelerationStructures::UpdateTlas(Vulkan::CommandList &cmdList, u32 currentFrameIndex, u32 objectCount)
{
    auto &currentFrameData = mPerFrameData[currentFrameIndex];
    u32 totalInstances = objectCount; /* TODO: This should be better */

    VkDeviceAddress instanceAddress = currentFrameData.instanceBuffer.GetDeviceAddress();
    VkAccelerationStructureGeometryInstancesDataKHR instancesData = {};
    {
        instancesData.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        instancesData.arrayOfPointers = VK_FALSE;
        instancesData.data.deviceAddress = instanceAddress;
    }

    VkAccelerationStructureGeometryDataKHR geometryData = {};
    {
        geometryData.instances = instancesData;
    }

    VkAccelerationStructureGeometryKHR tlasGeometry = {};
    {
        tlasGeometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        tlasGeometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        tlasGeometry.geometry = geometryData;
    }

    VkAccelerationStructureBuildGeometryInfoKHR tlasBuildGeometryInfo = {};
    {
        tlasBuildGeometryInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        tlasBuildGeometryInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        tlasBuildGeometryInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
        tlasBuildGeometryInfo.geometryCount = 1;
        tlasBuildGeometryInfo.pGeometries = &tlasGeometry;
        tlasBuildGeometryInfo.flags = VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
        tlasBuildGeometryInfo.srcAccelerationStructure = currentFrameData.tlasAccelerationStructure;
        tlasBuildGeometryInfo.dstAccelerationStructure = currentFrameData.tlasAccelerationStructure;
        tlasBuildGeometryInfo.scratchData.deviceAddress = currentFrameData.tlasScratchBuffer.GetDeviceAddress();
    }

    VkAccelerationStructureBuildRangeInfoKHR tlasRangeInfo{
        .primitiveCount = totalInstances,
        .primitiveOffset = 0,
        .firstVertex = 0,
        .transformOffset = 0,
    };

    auto cmdBuffer = cmdList.GetActiveCommandBuffer();

    VkMemoryBarrier preBarrier = {};
    {
        preBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        preBarrier.srcAccessMask =
            VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        preBarrier.dstAccessMask =
            VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    }
    jnrCmdPipelineBarrier(cmdBuffer,
                          VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_TRANSFER_BIT |
                              VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                          VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, 0, 1, &preBarrier, 0, nullptr, 0,
                          nullptr);

    cmdList.BuildAccelerationStructures({tlasBuildGeometryInfo}, {&tlasRangeInfo});

    VkMemoryBarrier postBarrier = {};
    {
        postBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        postBarrier.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        postBarrier.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_SHADER_READ_BIT;
    }
    jnrCmdPipelineBarrier(cmdBuffer, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                          VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR |
                              VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,
                          0, 1, &postBarrier, 0, nullptr, 0, nullptr);
}

VkTransformMatrixKHR AccelerationStructures::GetTransformMatrix(glm::mat4x4 mat)
{
    VkTransformMatrixKHR result = {};

    result.matrix[0][0] = mat[0][0];
    result.matrix[0][1] = mat[1][0];
    result.matrix[0][2] = mat[2][0];
    result.matrix[0][3] = mat[3][0];

    result.matrix[1][0] = mat[0][1];
    result.matrix[1][1] = mat[1][1];
    result.matrix[1][2] = mat[2][1];
    result.matrix[1][3] = mat[3][1];

    result.matrix[2][0] = mat[0][2];
    result.matrix[2][1] = mat[1][2];
    result.matrix[2][2] = mat[2][2];
    result.matrix[2][3] = mat[3][2];

    return result;
}

} // namespace AccelerateRendering
} // namespace Systems
