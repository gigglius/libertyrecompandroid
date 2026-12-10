#pragma once

// Platform-neutral contract for the GTA4VR port.
// Android OpenXR publishes one immutable snapshot per predicted display frame;
// game/render code reads the same snapshot without calling the runtime.
#include <array>
#include <cstdint>

namespace gta4::vr {

struct Pose {
  std::array<float, 3> position{};
  // OpenXR quaternion order: x, y, z, w.
  std::array<float, 4> orientation{0.0f, 0.0f, 0.0f, 1.0f};
  bool valid = false;
};

struct FieldOfView {
  float angle_left = 0.0f;
  float angle_right = 0.0f;
  float angle_up = 0.0f;
  float angle_down = 0.0f;
};

struct EyeView {
  Pose pose;
  FieldOfView fov;
};

struct Controller {
  Pose aim;
  Pose grip;
  std::array<float, 2> stick{};
  float trigger = 0.0f;
  float squeeze = 0.0f;
  bool select = false;
  bool menu = false;
  bool stick_click = false;
  bool active = false;
};

struct FrameSnapshot {
  uint64_t sequence = 0;
  int64_t predicted_display_time = 0;
  EyeView eyes[2]{};
  Controller controllers[2]{};
  bool session_running = false;
  bool focused = false;
  bool floor_space_valid = false;
  float floor_height = 0.0f;
};

// Publishes a complete frame atomically. The producer must call this only
// after xrWaitFrame/xrBeginFrame and successful view/action location.
// Returns false for malformed or non-monotonic snapshots.
bool PublishFrame(const FrameSnapshot& frame);

// Copies the latest complete frame. Returns false when XR is unavailable,
// stopped, or no frame has been published. No stale pose is fabricated.
bool ReadFrame(FrameSnapshot& frame);

// Invalidates the published frame on session loss, pause, or shutdown.
void InvalidateFrame();

}  // namespace gta4::vr
