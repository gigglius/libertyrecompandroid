#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

#include "../../../gta4-recomp/src/vr/first_person_camera.h"

namespace camera = gta4::vr::camera;
using Catch::Approx;

namespace
{
constexpr float kHalfPi = 1.57079632679489661923f;

camera::Quaternion Yaw(float radians)
{
    return {0.0f, std::sin(radians * 0.5f), 0.0f, std::cos(radians * 0.5f)};
}
}

TEST_CASE("First-person camera composes headset pose relative to Niko's body anchor",
          "[gta4-vr][camera]")
{
    const camera::Pose body{{10.0f, 2.0f, 4.0f}, Yaw(kHalfPi)};
    const camera::Pose trackingOrigin{{0.0f, 1.65f, 0.0f}, {}};
    const camera::Pose head{{0.2f, 0.0f, 0.0f}, Yaw(0.25f)};

    const auto world = camera::ComposeWorldPose(body, trackingOrigin, head, 1.0f);

    REQUIRE(world.position.x == Approx(10.0f));
    REQUIRE(world.position.y == Approx(3.65f));
    REQUIRE(world.position.z == Approx(3.8f));

    const auto expectedRotation = camera::Multiply(Yaw(kHalfPi), Yaw(0.25f));
    REQUIRE(world.orientation.x == Approx(expectedRotation.x));
    REQUIRE(world.orientation.y == Approx(expectedRotation.y));
    REQUIRE(world.orientation.z == Approx(expectedRotation.z));
    REQUIRE(world.orientation.w == Approx(expectedRotation.w));
}

TEST_CASE("First-person camera applies the game-units-per-metre scale exactly once",
          "[gta4-vr][camera]")
{
    const camera::Pose body{{100.0f, 20.0f, -50.0f}, {}};
    const camera::Pose trackingOrigin{{0.0f, 1.7f, 0.0f}, {}};
    const camera::Pose head{{0.1f, 0.0f, -0.2f}, {}};

    const auto world = camera::ComposeWorldPose(body, trackingOrigin, head, 100.0f);

    REQUIRE(world.position.x == Approx(110.0f));
    REQUIRE(world.position.y == Approx(190.0f));
    REQUIRE(world.position.z == Approx(-70.0f));
}

TEST_CASE("Stereo eye poses preserve OpenXR-provided separation and converge through one anchor",
          "[gta4-vr][camera]")
{
    const camera::Pose body{{3.0f, 0.0f, 7.0f}, Yaw(kHalfPi)};
    const camera::Pose origin{{0.0f, 1.6f, 0.0f}, {}};
    const camera::Pose left{{-0.032f, 0.0f, 0.0f}, {}};
    const camera::Pose right{{0.032f, 0.0f, 0.0f}, {}};

    const auto stereo = camera::ComposeStereoWorldPoses(body, origin, left, right, 1.0f);
    const camera::Vec3 separation{
        stereo.right.position.x - stereo.left.position.x,
        stereo.right.position.y - stereo.left.position.y,
        stereo.right.position.z - stereo.left.position.z,
    };

    REQUIRE(std::sqrt(separation.x * separation.x +
                      separation.y * separation.y +
                      separation.z * separation.z) == Approx(0.064f));
    REQUIRE(separation.x == Approx(0.0f).margin(1.0e-5f));
    REQUIRE(separation.z == Approx(-0.064f));
    REQUIRE(stereo.left.position.y == Approx(1.6f));
    REQUIRE(stereo.right.position.y == Approx(1.6f));
}

TEST_CASE("Invalid world scale safely leaves the camera at the body anchor",
          "[gta4-vr][camera]")
{
    const camera::Pose body{{1.0f, 2.0f, 3.0f}, Yaw(0.5f)};
    const camera::Pose origin{{0.0f, 1.6f, 0.0f}, {}};
    const camera::Pose head{{0.2f, 0.1f, 0.0f}, Yaw(0.1f)};

    for (float scale : {0.0f, -1.0f, std::numeric_limits<float>::infinity(),
                        std::numeric_limits<float>::quiet_NaN()}) {
        const auto world = camera::ComposeWorldPose(body, origin, head, scale);
        REQUIRE(world.position.x == Approx(body.position.x));
        REQUIRE(world.position.y == Approx(body.position.y));
        REQUIRE(world.position.z == Approx(body.position.z));
        const auto expected = camera::Normalize(body.orientation);
        REQUIRE(world.orientation.y == Approx(expected.y));
        REQUIRE(world.orientation.w == Approx(expected.w));
    }
}

TEST_CASE("Quaternion normalization and rotation reject degenerate tracking orientation",
          "[gta4-vr][camera]")
{
    const auto normalized = camera::Normalize({0.0f, 0.0f, 0.0f, 0.0f});
    REQUIRE(normalized.x == Approx(0.0f));
    REQUIRE(normalized.y == Approx(0.0f));
    REQUIRE(normalized.z == Approx(0.0f));
    REQUIRE(normalized.w == Approx(1.0f));

    const auto rotated = camera::Rotate({0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 3.0f});
    REQUIRE(rotated.x == Approx(1.0f));
    REQUIRE(rotated.y == Approx(2.0f));
    REQUIRE(rotated.z == Approx(3.0f));
}
