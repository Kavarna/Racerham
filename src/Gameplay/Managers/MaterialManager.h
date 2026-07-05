#pragma once

#include "Renderer/Vulkan/CommandList.h"
#include "Renderer/Vulkan/Image.h"

#include "Singletone.h"

#include <glm/glm.hpp>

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
        glm::uvec4 textureIndexPadding = glm::uvec4(0xFFFFFF);
    };

public:
    u32 LoadImage(std::string_view path, Vulkan::CommandList &cmdList);
    void Bake(Vulkan::CommandList &cmdList);

    Vulkan::Buffer const &GetMaterialBuffer() const
    {
        return mMaterialBuffer;
    }

public:
    u32 AddMaterial(std::string_view name, Material &&mat)
    {
        u32 materialIndex = mMaterials.size();
        mMaterialMap[name] = materialIndex;
        mMaterials.emplace_back(std::move(mat));
        return materialIndex;
    }

private:
    std::unordered_map<std::string_view, std::size_t> mMaterialMap;
    std::vector<Material> mMaterials;
    std::vector<Vulkan::Image> mImages;
    Vulkan::Buffer mMaterialBuffer;
    Vulkan::DescriptorSet mTexturesDescriptorSet;
};
} // namespace Managers
