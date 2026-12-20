#pragma once

#include "Exceptions.h"
#include "MemoryArena.h"
#include "Renderer/Vulkan/CommandList.h"
#include "Singletone.h"

#include "../Components/Mesh.h"

#include "Renderer/Vulkan/Buffer.h"
#include "Utils/Vertex.h"

namespace Managers
{
class GeometryManager : public Jnrlib::ISingletone<GeometryManager>
{
    MAKE_SINGLETONE_CAPABLE(GeometryManager);

private:
    GeometryManager() = default;
    ~GeometryManager() = default;

    GeometryManager(const GeometryManager &) = delete;
    GeometryManager operator=(const GeometryManager &) = delete;
    GeometryManager(GeometryManager &&) = delete;
    GeometryManager operator=(GeometryManager &&) = delete;

public:
    Components::Mesh Init(std::string_view type, std::string_view path);
    Components::Mesh InitQuad();
    Components::Mesh InitCube();
    Components::Mesh InitTerrain(std::string_view path);

    void Flush(Vulkan::CommandList &initCommandList);

    Vulkan::Buffer &GetVertexBuffer()
    {
        return mGlobalVertexBuffer;
    }
    Vulkan::Buffer &GetIndexBuffer()
    {
        return mGlobalIndexBuffer;
    }

    std::vector<VertexPositionNormalTexture> &GetVertices()
    {
        return mStagedVertexBuffer;
    }

    std::vector<u32> GetIndices()
    {
        return mStagedIndexBuffer;
    }

    void *GetMeshAdditionalData(std::string type, std::string path)
    {
        std::string key = Format(type, "_", path);
        auto it = mMeshAdditionalData.find(key);
        if (it == mMeshAdditionalData.end())
        {
            throw Jnrlib::Exceptions::JNRException(Format("Cannot resolve geometry type = ", type, ", path = ", path,
                                                          " during GeometryManager::GetMeshAdditionalData"));
        }
        return it->second;
    };

    struct TerrainData
    {
        u32 width;
        u32 height;
        float minHeight;
        float maxHeight;
        std::vector<float> samples;
    };

private:
    Vulkan::Buffer mGlobalVertexBuffer;
    Vulkan::Buffer mGlobalIndexBuffer;
    std::vector<VertexPositionNormalTexture> mStagedVertexBuffer;
    std::vector<u32> mStagedIndexBuffer;

    std::unordered_map<std::string, Components::Mesh> mMeshData;
    std::unordered_map<std::string, void *> mMeshAdditionalData;
    MemoryArena<4096> mMemoryArena;
};
} // namespace Managers
