#pragma once

#include "Renderer/Vulkan/CommandList.h"
#include "Renderer/Vulkan/Image.h"

#include "Singletone.h"

#include <glm/glm.hpp>
#include <string_view>

namespace Managers
{
class MaterialManager : public Jnrlib::ISingletone<MaterialManager>
{
    MAKE_SINGLETONE_CAPABLE(MaterialManager);

public:
    MaterialManager() = default;
    ~MaterialManager() = default;

    struct Material
    {
        glm::vec4 color = glm::vec4(1.0);
        u32 textureIndex = -1;
    };

public:
    u32 LoadImage(std::string_view path, Vulkan::CommandList &cmdList);
    void Bake(Vulkan::CommandList &cmdList);

    Vulkan::Buffer const &GetMaterialBuffer() const
    {
        return mMaterialBuffer;
    }
    Vulkan::Image const &GetAtlasImage() const
    {
        return mImageAtlas;
    }

public:
    u32 AddMaterial(std::string_view name, Material &&mat)
    {
        u32 materialIndex = mMaterials.size();
        mMaterialMap[name] = materialIndex;
        mMaterials.emplace_back(std::move(mat));
        return materialIndex;
    }

    static unsigned char *ReadImage(std::string_view path, i32 &width, i32 &height, i32 &channels, u32 desiredChannels);
    static void FreeImage(unsigned char *);

private:
    /* TODO Move these somewhere common with the shaders */
    enum
    {
        MATERIAL_HAS_TEXTURE = (1 << 0)
    };
    struct ShaderMaterial
    {
        glm::vec4 color;

        float textureLeft;
        float textureRight;
        float textureBottom;

        u32 mask;
    };

    std::unordered_map<std::string_view, std::size_t> mMaterialMap;
    std::vector<Material> mMaterials;
    std::vector<Vulkan::Image> mImages;
    Vulkan::Buffer mMaterialBuffer;
    Vulkan::Image mImageAtlas;
};
} // namespace Managers
