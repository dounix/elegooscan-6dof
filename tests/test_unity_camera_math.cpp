#include "unity_camera_math.h"

#include <cmath>
#include <cstdio>

using namespace elegoo6dof;

namespace {

constexpr double kPi = 3.14159265358979323846;

bool Near(double a, double b, double eps = 1e-6) {
  return std::fabs(a - b) <= eps;
}

bool NearVec(const Vec3& a, const Vec3& b, double eps = 1e-6) {
  return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps);
}

bool NearQuat(const Quat& a, const Quat& b, double eps = 1e-6) {
  const double dot =
      std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
  return std::fabs(1.0 - dot) <= eps;
}

Quat AxisAngle(Vec3 axis, double deg) {
  axis = Normalize(axis);
  const double half = (deg * kPi / 180.0) * 0.5;
  const double s = std::sin(half);
  return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

double Det3(const Mat4& m) {
  const Vec3 r0{m.m[0], m.m[1], m.m[2]};
  const Vec3 r1{m.m[4], m.m[5], m.m[6]};
  const Vec3 r2{m.m[8], m.m[9], m.m[10]};
  return Dot(r0, Cross(r1, r2));
}

int g_failures = 0;

#define CHECK(expr)                                                            \
  do {                                                                         \
    if (!(expr)) {                                                             \
      std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr);             \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

void TestIdentityPose() {
  UnityCameraState cam{};
  cam.position = {0.0, 0.0, -500.0};
  cam.rotation = {0.0, 0.0, 0.0, 1.0};
  cam.isOrthographic = true;
  cam.orthoSize = 120.0;

  AABB box{{-50.0, -50.0, -50.0}, {50.0, 50.0, 50.0}, true};
  const NavCameraFrame f = UnityToNavLib(cam, 1920, 1080, box);

  CHECK(Near(Det3(f.cameraMatrix), 1.0, 1e-9));
  // Position (0, 0, -500) in Unity -> (0, 0, +500) in NavLib
  CHECK(NearVec({f.cameraMatrix.m[12], f.cameraMatrix.m[13],
                 f.cameraMatrix.m[14]},
                {0.0, 0.0, 500.0}));
  // Basis is Identity in NavLib
  CHECK(NearVec({f.cameraMatrix.m[0], f.cameraMatrix.m[1], f.cameraMatrix.m[2]},
                {1.0, 0.0, 0.0}));
  CHECK(NearVec({f.cameraMatrix.m[4], f.cameraMatrix.m[5], f.cameraMatrix.m[6]},
                {0.0, 1.0, 0.0}));
  CHECK(NearVec({f.cameraMatrix.m[8], f.cameraMatrix.m[9], f.cameraMatrix.m[10]},
                {0.0, 0.0, 1.0}));
  CHECK(Near(f.extents.maxY, 120.0));
  CHECK(Near(f.extents.minY, -120.0));
  CHECK(Near(f.focusDistance, 500.0, 1e-4));

  const UnityCameraState rt =
      NavLibToUnity(f.cameraMatrix, &f.extents, nullptr, cam);
  CHECK(NearVec(rt.position, cam.position));
  CHECK(NearQuat(rt.rotation, cam.rotation));
  CHECK(Near(rt.orthoSize, cam.orthoSize));
}

void TestArbitraryPoseRoundTrip() {
  UnityCameraState cam{};
  cam.position = {125.5, -42.25, -310.75};
  cam.rotation = QuatNormalize(QuatMultiply(
      QuatMultiply(AxisAngle({0, 1, 0}, 37.0), AxisAngle({1, 0, 0}, -23.0)),
      AxisAngle({0, 0, 1}, 14.0)));
  cam.isOrthographic = true;
  cam.orthoSize = 75.5;

  AABB box{{-100, -80, -60}, {100, 80, 60}, true};
  const NavCameraFrame f = UnityToNavLib(cam, 1280, 720, box);
  CHECK(Near(Det3(f.cameraMatrix), 1.0, 1e-6));

  const UnityCameraState rt =
      NavLibToUnity(f.cameraMatrix, &f.extents, nullptr, cam);
  CHECK(NearVec(rt.position, cam.position, 1e-5));
  CHECK(NearQuat(rt.rotation, cam.rotation, 1e-5));
  CHECK(Near(rt.orthoSize, cam.orthoSize, 1e-5));
}

void TestSimultaneous6DofOrthoAndPersp() {
  UnityCameraState cam{};
  cam.position = {10.0, 20.0, -400.0};
  cam.rotation = AxisAngle({0, 1, 0}, 15.0);
  cam.isOrthographic = true;
  cam.orthoSize = 100.0;

  AABB box{{-50, -50, -50}, {50, 50, 50}, true};
  const NavCameraFrame f0 = UnityToNavLib(cam, 1600, 900, box);

  // Apply simultaneous yaw + pitch + roll + camera-relative pan + zoom in NavLib
  const Vec3 ex0{f0.cameraMatrix.m[0], f0.cameraMatrix.m[1],
                 f0.cameraMatrix.m[2]};
  const Vec3 ey0{f0.cameraMatrix.m[4], f0.cameraMatrix.m[5],
                 f0.cameraMatrix.m[6]};
  const Vec3 ez0{f0.cameraMatrix.m[8], f0.cameraMatrix.m[9],
                 f0.cameraMatrix.m[10]};
  const Vec3 p0{f0.cameraMatrix.m[12], f0.cameraMatrix.m[13],
                f0.cameraMatrix.m[14]};

  Quat dq = AxisAngle(ey0, 20.0);
  dq = QuatMultiply(dq, AxisAngle(ex0, -10.0));
  dq = QuatMultiply(dq, AxisAngle(ez0, 15.0));

  const Vec3 ex1 = Normalize(QuatRotateVec(dq, ex0));
  const Vec3 ey1 = Normalize(QuatRotateVec(dq, ey0));
  const Vec3 ez1 = Normalize(Cross(ex1, ey1));
  const Vec3 p1 = p0 + ex1 * 25.0 + ey1 * -15.0 + ez1 * 30.0;

  Mat4 m1{};
  m1.m[0] = ex1.x; m1.m[1] = ex1.y; m1.m[2] = ex1.z; m1.m[3] = 0.0;
  m1.m[4] = ey1.x; m1.m[5] = ey1.y; m1.m[6] = ey1.z; m1.m[7] = 0.0;
  m1.m[8] = ez1.x; m1.m[9] = ez1.y; m1.m[10] = ez1.z; m1.m[11] = 0.0;
  m1.m[12] = p1.x; m1.m[13] = p1.y; m1.m[14] = p1.z; m1.m[15] = 1.0;

  NavExtents ext1 = f0.extents;
  ext1.minX *= 0.5;
  ext1.maxX *= 0.5;
  ext1.minY *= 0.5;
  ext1.maxY *= 0.5;

  const UnityCameraState cam1 = NavLibToUnity(m1, &ext1, nullptr, cam);
  CHECK(Near(cam1.orthoSize, 50.0, 1e-5));
  CHECK(!NearVec(cam1.position, cam.position, 1.0));
  CHECK(!NearQuat(cam1.rotation, cam.rotation, 1e-3));

  // Verify round-trip back to NavLib matches m1
  const NavCameraFrame f1 = UnityToNavLib(cam1, 1600, 900, box);
  CHECK(Near(Det3(f1.cameraMatrix), 1.0, 1e-6));
  for (int i = 0; i < 16; ++i) {
    CHECK(Near(f1.cameraMatrix.m[i], m1.m[i], 1e-5));
  }

  // Perspective mode with FOV update
  UnityCameraState pcam = cam;
  pcam.isOrthographic = false;
  pcam.fovYDeg = 45.0;
  const double newFovRad = 60.0 * kPi / 180.0;
  const UnityCameraState pcam1 = NavLibToUnity(m1, nullptr, &newFovRad, pcam);
  CHECK(Near(pcam1.fovYDeg, 60.0, 1e-5));
  CHECK(NearVec(pcam1.position, cam1.position, 1e-5));
  CHECK(NearQuat(pcam1.rotation, cam1.rotation, 1e-5));
}

void TestRayAABB() {
  AABB box{{-10, -10, -10}, {10, 10, 10}, true};
  Vec3 hit{};
  CHECK(RayIntersectAABB({0, 0, 50}, {0, 0, -1}, box, hit));
  CHECK(NearVec(hit, {0, 0, 10}, 1e-6));
  CHECK(!RayIntersectAABB({0, 0, 50}, {0, 1, 0}, box, hit));
}

}  // namespace

int main() {
  TestIdentityPose();
  TestArbitraryPoseRoundTrip();
  TestSimultaneous6DofOrthoAndPersp();
  TestRayAABB();
  if (g_failures == 0) {
    std::printf("test_unity_camera_math: all tests passed\n");
    return 0;
  }
  std::fprintf(stderr, "test_unity_camera_math: %d failures\n", g_failures);
  return 1;
}
