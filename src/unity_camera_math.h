#pragma once

#include <cmath>
#include <cstdint>

namespace elegoo6dof {

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

struct Quat {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  double w = 1.0;
};

// Row-major 4x4 matrix matching 3DxWare NavLib row-vector convention:
//   row 0 = camera +X (right)
//   row 1 = camera +Y (up)
//   row 2 = camera +Z (out of screen / -forward)
//   row 3 = camera world position (x, y, z, 1)
struct Mat4 {
  double m[16] = {
      1, 0, 0, 0,
      0, 1, 0, 0,
      0, 0, 1, 0,
      0, 0, 0, 1,
  };
};

struct AABB {
  Vec3 min{0.0, 0.0, 0.0};
  Vec3 max{0.0, 0.0, 0.0};
  bool valid = false;
};

struct NavExtents {
  double minX = -100.0;
  double minY = -100.0;
  double minZ = -1000.0;
  double maxX = 100.0;
  double maxY = 100.0;
  double maxZ = 1000.0;
};

struct UnityCameraState {
  Vec3 position{0.0, 0.0, -500.0};
  Quat rotation{0.0, 0.0, 0.0, 1.0};
  bool isOrthographic = true;
  double orthoSize = 100.0;
  double fovYDeg = 45.0;
  double nearClip = 0.1;
  double farClip = 10000.0;
  double minOrthoSize = 0.01;
  double maxOrthoSize = 1e6;
};

struct NavCameraFrame {
  Mat4 cameraMatrix{};
  NavExtents extents{};
  double focusDistance = 100.0;
  double fovYRad = 0.7853981633974483;
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) {
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline Vec3 operator-(const Vec3& a, const Vec3& b) {
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline Vec3 operator-(const Vec3& a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 operator*(const Vec3& a, double s) {
  return {a.x * s, a.y * s, a.z * s};
}
inline Vec3 operator/(const Vec3& a, double s) {
  return {a.x / s, a.y / s, a.z / s};
}

double Dot(const Vec3& a, const Vec3& b);
Vec3 Cross(const Vec3& a, const Vec3& b);
double Length(const Vec3& a);
Vec3 Normalize(const Vec3& a);

Quat QuatNormalize(const Quat& q);
Quat QuatMultiply(const Quat& a, const Quat& b);
Vec3 QuatRotateVec(const Quat& q, const Vec3& v);

// Extracts camera basis (right, up, forward) from a Unity quaternion.
void UnityQuatToBasis(const Quat& q, Vec3& right, Vec3& up, Vec3& forward);

// Converts an orthonormal Unity camera basis (right, up, forward) to a
// unit quaternion.
Quat UnityBasisToQuat(const Vec3& right, const Vec3& up, const Vec3& forward);

// Coordinate-system reflection between Unity LH Y-up and NavLib RH Y-up:
//   (x, y, z) <-> (x, y, -z)
Vec3 UnityPointToNavLib(const Vec3& p);
Vec3 NavLibPointToUnity(const Vec3& p);
AABB UnityAABBToNavLib(const AABB& b);

// Converts a Unity camera state to NavLib camera matrix, view extents,
// focus distance, and vertical FOV.
NavCameraFrame UnityToNavLib(const UnityCameraState& cam, int viewW, int viewH,
                             const AABB& modelBBoxUnity);

// Converts a NavLib camera matrix (plus optional extents/FOV) back into a
// Unity camera state, preserving clip planes and orthographic bounds.
UnityCameraState NavLibToUnity(const Mat4& navMat, const NavExtents* extents,
                               const double* fovRad,
                               const UnityCameraState& current);

// Ray-AABB slab intersection in NavLib space (for IHit::GetHitLookAt).
bool RayIntersectAABB(const Vec3& origin, const Vec3& dir, const AABB& box,
                      Vec3& hitOut);

}  // namespace elegoo6dof
