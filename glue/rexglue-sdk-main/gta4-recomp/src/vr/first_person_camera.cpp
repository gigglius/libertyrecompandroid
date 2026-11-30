#include "vr/first_person_camera.h"

#include <cmath>

namespace gta4::vr::camera
{
namespace
{
Vec3 Cross(Vec3 a, Vec3 b) noexcept
{
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}
}

Vec3 Add(Vec3 a, Vec3 b) noexcept
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 Scale(Vec3 value, float scalar) noexcept
{
    return {value.x * scalar, value.y * scalar, value.z * scalar};
}

Quaternion Normalize(Quaternion q) noexcept
{
    const float lengthSquared =
        q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!std::isfinite(lengthSquared) || lengthSquared < 1.0e-12f)
        return {};
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    return {
        q.x * inverseLength,
        q.y * inverseLength,
        q.z * inverseLength,
        q.w * inverseLength,
    };
}

Quaternion Multiply(Quaternion a, Quaternion b) noexcept
{
    a = Normalize(a);
    b = Normalize(b);
    return Normalize({
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    });
}

Vec3 Rotate(Quaternion rotation, Vec3 value) noexcept
{
    // Equivalent to q * v * conjugate(q), without constructing a temporary
    // quaternion. Normalize tracked rotations to remove small numerical error.
    const Quaternion q = Normalize(rotation);
    const Vec3 qVector{q.x, q.y, q.z};
    const Vec3 twiceCross = Scale(Cross(qVector, value), 2.0f);
    return Add(value, Add(Scale(twiceCross, q.w), Cross(qVector, twiceCross)));
}

Pose ComposeLocalPose(const Pose& parent, const Pose& child) noexcept
{
    const Quaternion parentRotation = Normalize(parent.orientation);
    return {
        Add(parent.position, Rotate(parentRotation, child.position)),
        Multiply(parentRotation, child.orientation),
    };
}

Pose ComposeWorldPose(
    const Pose& bodyWorld,
    const Pose& trackingOrigin,
    const Pose& trackedPose,
    float worldUnitsPerMeter) noexcept
{
    const Quaternion bodyRotation = Normalize(bodyWorld.orientation);
    if (!std::isfinite(worldUnitsPerMeter) || worldUnitsPerMeter <= 0.0f)
        return {bodyWorld.position, bodyRotation};

    const Pose localTrackingPose = ComposeLocalPose(trackingOrigin, trackedPose);
    return {
        Add(bodyWorld.position,
            Rotate(bodyRotation, Scale(localTrackingPose.position, worldUnitsPerMeter))),
        Multiply(bodyRotation, localTrackingPose.orientation),
    };
}

StereoWorldPoses ComposeStereoWorldPoses(
    const Pose& bodyWorld,
    const Pose& trackingOrigin,
    const Pose& leftEyeTrackingPose,
    const Pose& rightEyeTrackingPose,
    float worldUnitsPerMeter) noexcept
{
    return {
        ComposeWorldPose(bodyWorld, trackingOrigin, leftEyeTrackingPose, worldUnitsPerMeter),
        ComposeWorldPose(bodyWorld, trackingOrigin, rightEyeTrackingPose, worldUnitsPerMeter),
    };
}

} // namespace gta4::vr::camera
