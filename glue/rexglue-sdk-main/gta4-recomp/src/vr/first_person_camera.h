#pragma once

namespace gta4::vr::camera
{
// All positions use the game's world coordinate system unless explicitly
// described as tracking-space metres. The adapter must supply a body anchor
// whose orientation contains yaw only; head pitch/yaw/roll stay independent.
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

Vec3 Add(Vec3 a, Vec3 b) noexcept;
Vec3 Scale(Vec3 value, float scalar) noexcept;
Quaternion Normalize(Quaternion q) noexcept;
Quaternion Multiply(Quaternion a, Quaternion b) noexcept;
Vec3 Rotate(Quaternion rotation, Vec3 value) noexcept;
Pose ComposeLocalPose(const Pose& parent, const Pose& child) noexcept;

// Convert a tracked headset/eye pose into game world space.
//
// bodyWorld: Niko's world-space body anchor; orientation must be yaw-only.
// trackingOrigin: calibrated tracking-space origin relative to that anchor.
// trackedPose: headset/eye pose relative to OpenXR tracking space, in metres.
// worldUnitsPerMeter: measured game-world units per physical metre.
Pose ComposeWorldPose(
    const Pose& bodyWorld,
    const Pose& trackingOrigin,
    const Pose& trackedPose,
    float worldUnitsPerMeter) noexcept;

// OpenXR supplies a distinct located pose for each eye. Transform both poses
// through the same body/tracking anchors; do not synthesize eye separation.
StereoWorldPoses ComposeStereoWorldPoses(
    const Pose& bodyWorld,
    const Pose& trackingOrigin,
    const Pose& leftEyeTrackingPose,
    const Pose& rightEyeTrackingPose,
    float worldUnitsPerMeter) noexcept;

} // namespace gta4::vr::camera
