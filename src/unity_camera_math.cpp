#include "unity_camera_math.h"

#include <algorithm>
#include <cmath>

namespace elegoo6dof {

namespace {

constexpr double kPi = 3.14159265358979323846;

double ClampAspect(int viewW, int viewH) {
  if (viewW <= 0 || viewH <= 0) {
    return 16.0 / 9.0;
  }
  return static_cast<double>(viewW) / static_cast<double>(viewH);
}

}  // namespace

double Dot(const Vec3& a, const Vec3& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
  return {
      a.y * b.z - a.z * b.y,
      a.z * b.x - a.x * b.z,
      a.x * b.y - a.y * b.x,
  };
}

double Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }

Vec3 Normalize(const Vec3& a) {
  const double len = Length(a);
  if (len <= 1e-12) {
    return {0.0, 0.0, 0.0};
  }
  return a / len;
}

Quat QuatNormalize(const Quat& q) {
  const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (n <= 1e-12) {
    return {0.0, 0.0, 0.0, 1.0};
  }
  return {q.x / n, q.y / n, q.z / n, q.w / n};
}

Quat QuatMultiply(const Quat& a, const Quat& b) {
  return {
      a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
      a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
      a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
      a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
  };
}

Vec3 QuatRotateVec(const Quat& q, const Vec3& v) {
  const Vec3 u{q.x, q.y, q.z};
  const double s = q.w;
  return u * (2.0 * Dot(u, v)) + v * (s * s - Dot(u, u)) +
         Cross(u, v) * (2.0 * s);
}

void UnityQuatToBasis(const Quat& qIn, Vec3& right, Vec3& up, Vec3& forward) {
  const Quat q = QuatNormalize(qIn);
  const double xx = q.x * q.x;
  const double yy = q.y * q.y;
  const double zz = q.z * q.z;
  const double xy = q.x * q.y;
  const double xz = q.x * q.z;
  const double yz = q.y * q.z;
  const double wx = q.w * q.x;
  const double wy = q.w * q.y;
  const double wz = q.w * q.z;

  // Columns of rotation matrix R(q):
  //   col 0 = R * (1, 0, 0) = right
  //   col 1 = R * (0, 1, 0) = up
  //   col 2 = R * (0, 0, 1) = forward
  right = {1.0 - 2.0 * (yy + zz), 2.0 * (xy + wz), 2.0 * (xz - wy)};
  up = {2.0 * (xy - wz), 1.0 - 2.0 * (xx + zz), 2.0 * (yz + wx)};
  forward = {2.0 * (xz + wy), 2.0 * (yz - wx), 1.0 - 2.0 * (xx + yy)};
}

Quat UnityBasisToQuat(const Vec3& rightIn, const Vec3& upIn,
                      const Vec3& forwardIn) {
  const Vec3 r = Normalize(rightIn);
  Vec3 f = Normalize(forwardIn);
  // In Unity's rotation matrix R(q), col0 x col1 = col2 (algebraic cross
  // product), so re-orthogonalize keeping right & forward clean:
  //   up = forward x right, forward = right x up
  Vec3 u = Normalize(Cross(f, r));
  if (Length(u) <= 1e-9) {
    u = Normalize(upIn);
  }
  f = Normalize(Cross(r, u));

  // Standard Shepperd conversion from rotation matrix M = [r, u, f]:
  const double m00 = r.x, m01 = u.x, m02 = f.x;
  const double m10 = r.y, m11 = u.y, m12 = f.y;
  const double m20 = r.z, m21 = u.z, m22 = f.z;

  Quat q{};
  const double tr = m00 + m11 + m22;
  if (tr > 0.0) {
    const double s = std::sqrt(tr + 1.0) * 2.0;
    q.w = 0.25 * s;
    q.x = (m21 - m12) / s;
    q.y = (m02 - m20) / s;
    q.z = (m10 - m01) / s;
  } else if (m00 > m11 && m00 > m22) {
    const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
    q.w = (m21 - m12) / s;
    q.x = 0.25 * s;
    q.y = (m01 + m10) / s;
    q.z = (m02 + m20) / s;
  } else if (m11 > m22) {
    const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
    q.w = (m02 - m20) / s;
    q.x = (m01 + m10) / s;
    q.y = 0.25 * s;
    q.z = (m12 + m21) / s;
  } else {
    const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
    q.w = (m10 - m01) / s;
    q.x = (m02 + m20) / s;
    q.y = (m12 + m21) / s;
    q.z = 0.25 * s;
  }
  return QuatNormalize(q);
}

Vec3 UnityPointToNavLib(const Vec3& p) { return {p.x, p.y, -p.z}; }

Vec3 NavLibPointToUnity(const Vec3& p) { return {p.x, p.y, -p.z}; }

AABB UnityAABBToNavLib(const AABB& b) {
  AABB out{};
  out.valid = b.valid;
  if (!b.valid) {
    return out;
  }
  out.min = {b.min.x, b.min.y, -b.max.z};
  out.max = {b.max.x, b.max.y, -b.min.z};
  return out;
}

NavCameraFrame UnityToNavLib(const UnityCameraState& cam, int viewW, int viewH,
                             const AABB& modelBBoxUnity) {
  Vec3 rightU{}, upU{}, forwardU{};
  UnityQuatToBasis(cam.rotation, rightU, upU, forwardU);

  // Reflect along Z and flip forward -> backward (-forward) to map Unity LH
  // camera basis into NavLib RH camera basis (det = +1).
  const Vec3 exNav{rightU.x, rightU.y, -rightU.z};
  const Vec3 eyNav{upU.x, upU.y, -upU.z};
  const Vec3 ezNav{-forwardU.x, -forwardU.y, forwardU.z};
  const Vec3 posNav = UnityPointToNavLib(cam.position);

  NavCameraFrame frame{};
  frame.cameraMatrix.m[0] = exNav.x;
  frame.cameraMatrix.m[1] = exNav.y;
  frame.cameraMatrix.m[2] = exNav.z;
  frame.cameraMatrix.m[3] = 0.0;

  frame.cameraMatrix.m[4] = eyNav.x;
  frame.cameraMatrix.m[5] = eyNav.y;
  frame.cameraMatrix.m[6] = eyNav.z;
  frame.cameraMatrix.m[7] = 0.0;

  frame.cameraMatrix.m[8] = ezNav.x;
  frame.cameraMatrix.m[9] = ezNav.y;
  frame.cameraMatrix.m[10] = ezNav.z;
  frame.cameraMatrix.m[11] = 0.0;

  frame.cameraMatrix.m[12] = posNav.x;
  frame.cameraMatrix.m[13] = posNav.y;
  frame.cameraMatrix.m[14] = posNav.z;
  frame.cameraMatrix.m[15] = 1.0;

  const double aspect = ClampAspect(viewW, viewH);
  const double fovDeg = std::clamp(cam.fovYDeg, 1.0, 175.0);
  frame.fovYRad = fovDeg * kPi / 180.0;

  double focusDist = 0.0;
  if (modelBBoxUnity.valid) {
    const AABB boxNav = UnityAABBToNavLib(modelBBoxUnity);
    const Vec3 centerNav = (boxNav.min + boxNav.max) * 0.5;
    const Vec3 toCenter = centerNav - posNav;
    // Camera looks along -ezNav, so positive distance in front of camera is
    // Dot(toCenter, -ezNav).
    focusDist = Dot(toCenter, -ezNav);
    if (focusDist <= 1e-3) {
      focusDist = Length(toCenter);
    }
  }

  if (cam.isOrthographic) {
    const double halfH = std::max(cam.orthoSize, 1e-6);
    const double halfW = halfH * aspect;
    const double depth =
        std::max(cam.farClip - cam.nearClip, halfH * 10.0);
    frame.extents.minX = -halfW;
    frame.extents.maxX = halfW;
    frame.extents.minY = -halfH;
    frame.extents.maxY = halfH;
    frame.extents.minZ = -depth;
    frame.extents.maxZ = depth;
    frame.focusDistance = focusDist > 1e-3 ? focusDist : (halfH * 2.0);
  } else {
    const double nearZ = cam.nearClip > 1e-6 ? cam.nearClip : 0.1;
    const double farZ = cam.farClip > nearZ ? cam.farClip : 10000.0;
    const double halfH = nearZ * std::tan(frame.fovYRad * 0.5);
    const double halfW = halfH * aspect;
    frame.extents.minX = -halfW;
    frame.extents.maxX = halfW;
    frame.extents.minY = -halfH;
    frame.extents.maxY = halfH;
    frame.extents.minZ = -farZ;
    frame.extents.maxZ = -nearZ;
    frame.focusDistance = focusDist > 1e-3 ? focusDist : 500.0;
  }

  return frame;
}

UnityCameraState NavLibToUnity(const Mat4& navMat, const NavExtents* extents,
                               const double* fovRad,
                               const UnityCameraState& current) {
  UnityCameraState out = current;

  const Vec3 exNav = Normalize({navMat.m[0], navMat.m[1], navMat.m[2]});
  const Vec3 eyNav = Normalize({navMat.m[4], navMat.m[5], navMat.m[6]});
  Vec3 ezNav = Normalize({navMat.m[8], navMat.m[9], navMat.m[10]});
  if (Length(ezNav) <= 1e-9) {
    ezNav = Normalize(Cross(exNav, eyNav));
  }
  const Vec3 posNav{navMat.m[12], navMat.m[13], navMat.m[14]};

  const Vec3 rightU{exNav.x, exNav.y, -exNav.z};
  const Vec3 upU{eyNav.x, eyNav.y, -eyNav.z};
  const Vec3 forwardU{-ezNav.x, -ezNav.y, ezNav.z};

  out.position = NavLibPointToUnity(posNav);
  out.rotation = UnityBasisToQuat(rightU, upU, forwardU);

  if (current.isOrthographic && extents) {
    const double halfH = 0.5 * (extents->maxY - extents->minY);
    if (halfH > 1e-6 && std::isfinite(halfH)) {
      const double lo = current.minOrthoSize > 1e-6 ? current.minOrthoSize : 1e-4;
      const double hi =
          current.maxOrthoSize > lo ? current.maxOrthoSize : 1e6;
      out.orthoSize = std::clamp(halfH, lo, hi);
    }
  }

  if (!current.isOrthographic && fovRad && std::isfinite(*fovRad) &&
      *fovRad > 1e-4) {
    out.fovYDeg = std::clamp((*fovRad) * 180.0 / kPi, 1.0, 175.0);
  }

  return out;
}

bool RayIntersectAABB(const Vec3& origin, const Vec3& dirIn, const AABB& box,
                      Vec3& hitOut) {
  if (!box.valid) {
    return false;
  }
  const Vec3 dir = Normalize(dirIn);
  if (Length(dir) <= 1e-12) {
    return false;
  }

  double tmin = -1e30;
  double tmax = 1e30;
  const double o[3] = {origin.x, origin.y, origin.z};
  const double d[3] = {dir.x, dir.y, dir.z};
  const double bmin[3] = {box.min.x, box.min.y, box.min.z};
  const double bmax[3] = {box.max.x, box.max.y, box.max.z};

  for (int i = 0; i < 3; ++i) {
    if (std::fabs(d[i]) < 1e-12) {
      if (o[i] < bmin[i] || o[i] > bmax[i]) {
        return false;
      }
    } else {
      double t1 = (bmin[i] - o[i]) / d[i];
      double t2 = (bmax[i] - o[i]) / d[i];
      if (t1 > t2) {
        std::swap(t1, t2);
      }
      tmin = std::max(tmin, t1);
      tmax = std::min(tmax, t2);
      if (tmin > tmax) {
        return false;
      }
    }
  }

  const double t = (tmin >= 0.0) ? tmin : tmax;
  if (t < 0.0) {
    return false;
  }
  hitOut = origin + dir * t;
  return true;
}

}  // namespace elegoo6dof
