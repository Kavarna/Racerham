#pragma once

#include "VulkanLoader.h"

namespace Vulkan
{
class Image;

class LayoutTracker
{
public:
    LayoutTracker();
    ~LayoutTracker();

    LayoutTracker(LayoutTracker const &) = delete;
    LayoutTracker &operator=(LayoutTracker const &) = delete;

    LayoutTracker(LayoutTracker &&rhs)
    {
        *this = std::move(rhs);
    }
    LayoutTracker &operator=(LayoutTracker &&rhs)
    {
        if (this != &rhs)
        {
            std::swap(mImageLayouts, rhs.mImageLayouts);
            std::swap(mBackbufferLayouts, rhs.mBackbufferLayouts);
        }
        return *this;
    };

public:
    void TransitionBackBufferImage(u32 index, VkImageLayout newLayout);
    void TransitionImage(Image &img, VkImageLayout newLayout);

    VkImageLayout GetBackbufferImageLayout(u32 index);
    VkImageLayout GetImageLayout(Image &img);

    void Flush();

private:
    std::unordered_map<VkImage, VkImageLayout> mImageLayouts;
    /* Layouts should only be updated at flush, so just save the location that should be updated and updated them at
     * flush time; use the above for keeping track of layouts */
    std::unordered_map<VkImage, VkImageLayout *> mImageActualLayouts;
    std::unordered_map<u32, VkImageLayout> mBackbufferLayouts;
};

} // namespace Vulkan
