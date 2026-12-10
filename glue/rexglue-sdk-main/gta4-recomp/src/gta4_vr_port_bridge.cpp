#include "gta4_vr_port_bridge.h"

#include <cmath>
#include <mutex>

namespace gta4::vr {
namespace {
std::mutex g_frame_mutex;
FrameSnapshot g_frame{};
bool g_has_frame = false;

bool Finite(float value) { return std::isfinite(value); }

bool ValidPose(const Pose& pose) {
  if (!pose.valid) return true;
  for (float value : pose.position) if (!Finite(value)) return false;
  float norm = 0.0f;
  for (float value : pose.orientation) {
    if (!Finite(value)) return false;
    norm += value * value;
  }
  return norm > 0.25f && norm < 2.25f;
}

bool ValidController(const Controller& controller) {
  if (!ValidPose(controller.aim) || !ValidPose(controller.grip)) return false;
  for (float value : controller.stick) if (!Finite(value) || value < -1.05f || value > 1.05f) return false;
  return Finite(controller.trigger) && controller.trigger >= 0.0f && controller.trigger <= 1.05f &&
         Finite(controller.squeeze) && controller.squeeze >= 0.0f && controller.squeeze <= 1.05f;
}

bool ValidEye(const EyeView& eye) {
  if (!ValidPose(eye.pose) || !eye.pose.valid) return false;
  return Finite(eye.fov.angle_left) && Finite(eye.fov.angle_right) &&
         Finite(eye.fov.angle_up) && Finite(eye.fov.angle_down) &&
         eye.fov.angle_left < 0.0f && eye.fov.angle_right > 0.0f &&
         eye.fov.angle_up > 0.0f && eye.fov.angle_down < 0.0f;
}
}  // namespace

bool PublishFrame(const FrameSnapshot& frame) {
  if (!frame.session_running || !frame.sequence || frame.predicted_display_time <= 0 ||
      !ValidEye(frame.eyes[0]) || !ValidEye(frame.eyes[1]) ||
      !ValidController(frame.controllers[0]) || !ValidController(frame.controllers[1]) ||
      (frame.floor_space_valid && !Finite(frame.floor_height))) {
    return false;
  }

  std::lock_guard lock(g_frame_mutex);
  if (g_has_frame && frame.sequence <= g_frame.sequence) return false;
  g_frame = frame;
  g_has_frame = true;
  return true;
}

bool ReadFrame(FrameSnapshot& frame) {
  std::lock_guard lock(g_frame_mutex);
  if (!g_has_frame || !g_frame.session_running) return false;
  frame = g_frame;
  return true;
}

void InvalidateFrame() {
  std::lock_guard lock(g_frame_mutex);
  g_frame = {};
  g_has_frame = false;
}

}  // namespace gta4::vr
