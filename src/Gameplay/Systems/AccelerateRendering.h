#pragma once

#include "../Components/Mesh.h"
#include "Gameplay/Components/Base.h"
#include "Gameplay/Components/Update.h"
#include "Renderer/Vulkan/Buffer.h"
#include "Singletone.h"
#include "Utils/Constants.h"
#include "vulkan/vulkan_core.h"
#include <Renderer/Vulkan/CommandList.h>
#include <entt/entt.hpp>

namespace Systems
{
namespace AccelerateRendering
{
class AccelerationStructures : public Jnrlib::ISingletone<AccelerationStructures>
{
    MAKE_SINGLETONE_CAPABLE(AccelerationStructures);

private:
    AccelerationStructures() = default;
    ~AccelerationStructures();

    AccelerationStructures(const AccelerationStructures &) = delete;
    AccelerationStructures(AccelerationStructures &&) = delete;
    AccelerationStructures &operator=(const AccelerationStructures &) = delete;
    AccelerationStructures &operator=(AccelerationStructures &&) = delete;

public:
    void Bake(Vulkan::CommandList &cmdList, u32 currentFrameIndex, entt::registry &registry, u32 objectCount,
              Vulkan::Buffer *vertexBuffer, Vulkan::Buffer *indexBuffer);

    VkAccelerationStructureKHR GetTlas(u32 currentFrameIndex)
    {
        return mPerFrameData[currentFrameIndex].tlasAccelerationStructure;
    }

private:
    void CreateBlasAccelerationStructure(Vulkan::CommandList &cmdList, u32 currentFrameIndex,
                                         Components::Base const &base, Components::Update const &update,
                                         Components::Mesh const &mesh, Vulkan::Buffer *vertexBuffer,
                                         Vulkan::Buffer *indexBuffer);
    void CreateTlasAccelerationStructure(Vulkan::CommandList &cmdList, u32 currentFrameIndex, u32 objectCount);
    void ClearAccelerationStructures(u32 frameIndex);

    void UpdateTlas(Vulkan::CommandList &cmdList, u32 currentFrameIndex, u32 objectCount);

    VkTransformMatrixKHR GetTransformMatrix(glm::mat4x4 mat);

private:
    struct PerMeshInfo
    {
        Vulkan::Buffer blasBuffer;
        VkAccelerationStructureKHR accelerationStructure = VK_NULL_HANDLE;
        std::vector<VkAccelerationStructureInstanceKHR> instances;
    };
    struct PerApplicationFrame
    {
        std::vector<PerMeshInfo> perMeshInfo;

        Vulkan::Buffer instanceBuffer;
        Vulkan::Buffer tlasScratchBuffer;
        Vulkan::Buffer tlasBuffer;
        VkAccelerationStructureKHR tlasAccelerationStructure = VK_NULL_HANDLE;
    };
    std::array<PerApplicationFrame, Constants::MAX_IN_FLIGHT_FRAMES> mPerFrameData;

    Vulkan::Buffer mAccelerationStructureBuffer;
    VkAccelerationStructureKHR mTlasHandles;
};
} // namespace AccelerateRendering
} // namespace Systems
