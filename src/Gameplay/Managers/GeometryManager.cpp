#include "GeometryManager.h"
#include "Exceptions.h"
#include "FileHelpers.h"
#include "Gameplay/Managers/MaterialManager.h"
#include "Renderer/Vulkan/CommandList.h"
#include <glm/glm.hpp>

#include <string_view>

namespace Managers
{
Components::Mesh GeometryManager::Init(std::string_view type, std::string_view path)
{
    if (type == "quad")
    {
        return InitQuad();
    }
    else if (type == "cube")
    {
        return InitCube();
    }
    else if (type == "terrain")
    {
        return InitTerrain(path);
    }
    throw Jnrlib::Exceptions::JNRException(
        Format("Cannot resolve geometry type = ", type, ", path = ", path, " during GeometryManager::Init"));
}

Components::Mesh GeometryManager::InitQuad()
{
    static bool initialized = false;
    static Components::Mesh mesh = {};
    if (initialized)
    {
        return mesh;
    }

    u32 firstVertex = (u32)mStagedVertexBuffer.size();
    u32 firstIndex = (u32)mStagedIndexBuffer.size();

    mStagedVertexBuffer.reserve(mStagedVertexBuffer.size() + 4);
    mStagedIndexBuffer.reserve(mStagedIndexBuffer.size() + 6);

    mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
    mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
    mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
    mStagedIndexBuffer.emplace_back(0);
    mStagedIndexBuffer.emplace_back(1);
    mStagedIndexBuffer.emplace_back(2);
    mStagedIndexBuffer.emplace_back(0);
    mStagedIndexBuffer.emplace_back(2);
    mStagedIndexBuffer.emplace_back(3);

    mesh.path = "quad";
    mesh.indices.firstIndex = firstIndex;
    mesh.indices.firstVertex = firstVertex;
    mesh.indices.indexCount = 6;
    mesh.indices.vertexCount = 3;

    initialized = true;
    return mesh;
}

Components::Mesh GeometryManager::InitCube()
{

    static bool initialized = false;
    static Components::Mesh mesh = {};
    if (initialized)
    {
        return mesh;
    }

    u32 firstVertex = (u32)mStagedVertexBuffer.size();
    u32 firstIndex = (u32)mStagedIndexBuffer.size();
    constexpr u32 vertexCount = 24;
    constexpr u32 indexCount = 36;

    mStagedVertexBuffer.reserve(mStagedVertexBuffer.size() + vertexCount);
    mStagedIndexBuffer.reserve(mStagedIndexBuffer.size() + indexCount);

    // Define cube vertices (position + normal)
    // -Z (Back)
    mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, -1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, 1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 1.0f, 1.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f);

    // +Z (Front)
    mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f);

    // -Y (Bottom)
    mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, -1.0f, -1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 1.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 1.0f);

    // +Y (Top)
    mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f);

    // -X (Left)
    mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
    mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f);

    // +X (Right)
    mStagedVertexBuffer.emplace_back(1.0f, -1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, 1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f);
    mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
    mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);

    u32 indices[] = {
        0,  1,  2,  0,  2,  3,  // back
        4,  5,  6,  4,  6,  7,  // front
        8,  9,  10, 8,  10, 11, // bottom
        12, 13, 14, 12, 14, 15, // top
        16, 17, 18, 16, 18, 19, // left
        20, 21, 22, 20, 22, 23  // right
    };
    mStagedIndexBuffer.insert(mStagedIndexBuffer.end(), std::begin(indices), std::end(indices));

    mesh.path = "cube";
    mesh.indices.firstIndex = firstIndex;
    mesh.indices.firstVertex = firstVertex;
    mesh.indices.indexCount = indexCount;
    mesh.indices.vertexCount = vertexCount;

    initialized = true;
    return mesh;
}

Components::Mesh GeometryManager::InitTerrain(std::string_view path)
{
    std::string key = Format("terrain_", path);
    if (mMeshData.find(key) != mMeshData.end())
    {
        return mMeshData[key];
    }

    int width = 0, height = 0, channels = 0;
    unsigned char *pixels = MaterialManager::ReadImage(path, width, height, channels, 1);

    TerrainData *td = reinterpret_cast<TerrainData *>(mMemoryArena.Allocate(sizeof(TerrainData)));
    mMeshAdditionalData[key] = reinterpret_cast<void *>(td);
    td->height = (u32)height;
    td->width = (u32)width;
    td->minHeight = 0.0f;
    td->maxHeight = 12.0f;
    td->samples.resize(width * height);
    for (size_t i = 0; i < td->samples.size(); ++i)
    {
        td->samples[i] = (pixels[i] / 255.0f) * (td->maxHeight - td->minHeight);
    }

    constexpr float terrainHeightScale = 3.0f;
    Components::Mesh mesh{};
    mesh.path = key;
    mesh.indices.firstVertex = (u32)mStagedVertexBuffer.size();
    mesh.indices.firstIndex = (u32)mStagedIndexBuffer.size();
    mesh.indices.vertexCount = (u32)(width * height);
    mesh.indices.indexCount = (u32)((width - 1) * (height - 1) * 6);
    for (int z = 0; z < height; ++z)
    {
        for (int x = 0; x < width; ++x)
        {
            auto sample = [&](int sx, int sz) {
                sx = std::clamp(sx, 0, width - 1);
                sz = std::clamp(sz, 0, height - 1);
                return td->samples[sz * width + sx] * terrainHeightScale;
            };
            float h = sample(x, z);
            glm::vec3 normal = glm::normalize(
                glm::vec3(sample(x - 1, z) - sample(x + 1, z), 6.0f, sample(x, z - 1) - sample(x, z + 1)));
            mStagedVertexBuffer.emplace_back(x * 3.0f, h, z * 3.0f, normal.x, normal.y, normal.z, x / 8.0f, z / 8.0f);
        }
    }

    MaterialManager::FreeImage(pixels);

    for (u32 z = 0; z < (u32)height - 1; ++z)
    {
        for (u32 x = 0; x < (u32)width - 1; ++x)
        {
            u32 a = z * width + x;
            mStagedIndexBuffer.insert(mStagedIndexBuffer.end(), {a, a + 1, a + width, a + 1, a + width + 1, a + width});
        }
    }
    mMeshData[key] = mesh;
    return mesh;
}

void GeometryManager::Flush(Vulkan::CommandList &initCommandList)
{
    /* Create staged buffers and copy data into them */
    Vulkan::Buffer stagingVertexBuffer =
        Vulkan::Buffer(sizeof(decltype(mStagedVertexBuffer)::value_type), mStagedVertexBuffer.size(),
                       VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    stagingVertexBuffer.Copy(mStagedVertexBuffer.data());

    Vulkan::Buffer stagingIndexBuffer = Vulkan::Buffer(
        sizeof(u32), mStagedIndexBuffer.size(), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    stagingIndexBuffer.Copy(mStagedIndexBuffer.data());

    /* Create vertex & index buffer */
    mGlobalVertexBuffer = Vulkan::Buffer(sizeof(decltype(mStagedVertexBuffer)::value_type), mStagedVertexBuffer.size(),
                                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                             VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                                             VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);

    mGlobalIndexBuffer = Vulkan::Buffer(sizeof(u32), mStagedIndexBuffer.size(),
                                        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                            VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                                            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
                                        VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT);

    /* Perfom copy from staged buffer to actual buffers */
    initCommandList.CopyBuffer(mGlobalVertexBuffer, stagingVertexBuffer);
    initCommandList.CopyBuffer(mGlobalIndexBuffer, stagingIndexBuffer);

    /* Save temporary buffers in order to safely delete them later */
    initCommandList.AddLocalBuffer(std::move(stagingVertexBuffer));
    initCommandList.AddLocalBuffer(std::move(stagingIndexBuffer));
}

} // namespace Managers
