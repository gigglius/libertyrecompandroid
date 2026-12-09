#pragma once

#include "vr/first_person_camera.h"

#include <cmath>
#include <cstdint>

namespace gta4::vr
{
// Renderer-facing, platform-neutral description of one OpenXR stereo frame.
// The Android/OpenXR adapter fills this from xrWaitFrame/xrLocateViews and
// runtime swapchain acquisition. No OpenXR or Vulkan headers leak into the
// decomp/game layer.
struct EyeView
{
    camera::Pose worldPose{};
    // OpenXR-derived projection matrix, column-major (16 floats). The adapter
    // must preserve each eye's asymmetric FOV; do not synthesize this matrix.
    float projection[16]{};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t arrayLayer = 0;
};

struct StereoFrame
{
    std::uint64_t frameIndex = 0;
    // OpenXR predicted display time, represented in nanoseconds by the adapter.
    std::int64_t predictedDisplayTimeNs = 0;
    EyeView left{};
    EyeView right{};
};

// Validate the data crossing from the platform XR backend into the game
// renderer. This intentionally does not validate runtime handles or Vulkan
// synchronization; those remain owned by the Android/OpenXR backend.
inline bool IsUsableStereoFrame(const StereoFrame& frame) noexcept
{
    const auto validEye = [](const EyeView& eye) noexcept {
        if (eye.width == 0 || eye.height == 0)
            return false;
        const auto& p = eye.worldPose.position;
        const auto& q = eye.worldPose.orientation;
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
            !std::isfinite(q.x) || !std::isfinite(q.y) ||
            !std::isfinite(q.z) || !std::isfinite(q.w))
            return false;

        bool hasProjectionData = false;
        for (float value : eye.projection) {
            if (!std::isfinite(value))
                return false;
            hasProjectionData = hasProjectionData || value != 0.0f;
        }
        return hasProjectionData;
    };

    return frame.predictedDisplayTimeNs > 0 &&
           validEye(frame.left) && validEye(frame.right);
}
} // namespace gta4::vr
