#pragma once

#include <cmath>

namespace gta4::vr::camera
{
// All positions use the game's world coordinate system unless explicitly
// described as tracking-space metres. The adapter is responsible for
// supplying a body anchor whose orientation contains yaw only.
struct Vec3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quaternion
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct Pose
{
    Vec3 position{};
    Quaternion orientation{};
};

struct StereoWorldPoses
{
    Pose left{};
    Pose right{};
};

inline Vec3 Add(Vec3 a, Vec3 b) noexcept
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vec3 Scale(Vec3 value, float scalar) noexcept
{
    return {value.x * scalar, value.y * scalar, value.z * scalar};
}

inline Vec3 Cross(Vec3 a, Vec3 b) noexcept
{
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline Quaternion Normalize(Quaternion q) noexcept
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

inline Quaternion Multiply(Quaternion a, Quaternion b) noexcept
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

inline Vec3 Rotate(Quaternion rotation, Vec3 value) noexcept
{
    // Equivalent to q * v * conjugate(q), without constructing a temporary
    // quaternion. Normalizing here makes the helper safe for tracked poses
    // whose input quaternion has accumulated small numerical error.
    const Quaternion q = Normalize(rotation);
    const Vec3 qVector{q.x, q.y, q.z};
    const Vec3 twiceCross = Scale(Cross(qVector, value), 2.0f);
    return Add(value, Add(Scale(twiceCross, q.w), Cross(qVector, twiceCross)));
}

// Compose a child pose expressed in its parent's local coordinate system.
inline Pose ComposeLocalPose(const Pose& parent, const Pose& child) noexcept
{
    const Quaternion parentRotation = Normalize(parent.orientation);
    return {
        Add(parent.position, Rotate(parentRotation, child.position)),
        Multiply(parentRotation, child.orientation),
    };
}

// Convert a tracked pose (or one OpenXR eye pose) into game world space.
//
// bodyWorld: Niko's world-space body anchor; orientation must be yaw-only.
// trackingOrigin: calibrated tracking-space origin relative to that anchor.
// trackedPose: headset/eye pose relative to the OpenXR tracking space, in metres.
// worldUnitsPerMeter: measured game-world units per physical metre.
inline Pose ComposeWorldPose(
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

// OpenXR supplies a distinct located pose for each eye. Transform both poses
// through the same body/tracking anchors; do not synthesize eye separation.
inline StereoWorldPoses ComposeStereoWorldPoses(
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
