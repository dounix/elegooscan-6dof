#pragma once

#include "il2cpp_abi.h"
#include "unity_camera_math.h"

#include <atomic>
#include <cstdint>
#include <mutex>

namespace elegoo6dof {

struct CameraSnapshot {
  bool valid = false;
  bool locked = false;
  uint64_t seq = 0;
  int frameCount = 0;
  int viewW = 1280;
  int viewH = 720;
  UnityCameraState cam{};
  AABB modelBBox{};
};

struct PendingCameraPose {
  bool valid = false;
  UnityCameraState cam{};
};

class UnityBridge {
 public:
  static UnityBridge& Get();

  bool Initialize(std::atomic<bool>& stopFlag, uint32_t timeoutMs);
  void Shutdown();

  CameraSnapshot GetSnapshot() const;
  void SubmitPendingPose(const PendingCameraPose& pose);
  void RequestResetCamera();
  void WakeViewport();

 private:
  UnityBridge() = default;

  static il2cpp::Il2CppObject* HookIl2CppRuntimeInvoke(
      const il2cpp::MethodInfo* method, void* obj, void** params,
      il2cpp::Il2CppException** exc);

  bool FindAndHookInvokeSlot(HMODULE unityPlayer, HMODULE gameAssembly);
  void ResolveUnitySymbolsOnMainThread();
  void TickOnMainThread(const il2cpp::MethodInfo* method, void* obj);

  il2cpp::Il2CppObject* ResolveActiveCamera();
  il2cpp::Il2CppObject* GetCameraFromController(il2cpp::Il2CppObject* ctrl);
  bool IsUnityObjectAlive(il2cpp::Il2CppObject* obj);
  bool IsBehaviourActiveAndEnabled(il2cpp::Il2CppObject* behav);
  bool ReadCameraState(il2cpp::Il2CppObject* camObj,
                       il2cpp::Il2CppObject* ctrlObj, CameraSnapshot& out);
  void ApplyPendingPose(il2cpp::Il2CppObject* camObj,
                        il2cpp::Il2CppObject* ctrlObj,
                        const PendingCameraPose& pose);

  il2cpp::Api api_{};
  void** invokeSlot_ = nullptr;
  il2cpp::RuntimeInvokeFn origInvoke_ = nullptr;
  std::atomic<bool> hooked_{false};
  std::atomic<bool> shuttingDown_{false};
  std::atomic<int> inFlight_{0};

  // Main-thread state (only touched on Unity main thread)
  DWORD mainThreadId_ = 0;
  bool symbolsResolved_ = false;
  int lastTickFrame_ = -1;
  uint64_t lastTickMs_ = 0;
  uint64_t lastCtrlScanMs_ = 0;
  bool loggedZeroCams_ = false;
  int loggedCamCount_ = 0;

  // Resolved UnityEngine.CoreModule symbols
  il2cpp::Il2CppClass* clsObject_ = nullptr;
  il2cpp::Il2CppClass* clsComponent_ = nullptr;
  il2cpp::Il2CppClass* clsBehaviour_ = nullptr;
  il2cpp::Il2CppClass* clsGameObject_ = nullptr;
  il2cpp::Il2CppClass* clsTransform_ = nullptr;
  il2cpp::Il2CppClass* clsCamera_ = nullptr;
  il2cpp::Il2CppClass* clsTime_ = nullptr;
  il2cpp::Il2CppClass* clsArray_ = nullptr;

  const il2cpp::MethodInfo* mObjectOpImplicitBool_ = nullptr;
  const il2cpp::MethodInfo* mObjectFindObjectsOfType_ = nullptr;
  const il2cpp::MethodInfo* mComponentGetTransform_ = nullptr;
  const il2cpp::MethodInfo* mComponentGetGameObject_ = nullptr;
  const il2cpp::MethodInfo* mBehaviourGetActiveAndEnabled_ = nullptr;
  const il2cpp::MethodInfo* mGameObjectGetComponentType_ = nullptr;
  const il2cpp::MethodInfo* mTransformGetPosition_ = nullptr;
  const il2cpp::MethodInfo* mTransformSetPosition_ = nullptr;
  const il2cpp::MethodInfo* mTransformGetRotation_ = nullptr;
  const il2cpp::MethodInfo* mTransformSetRotation_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetMain_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetAllCameras_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetOrthographic_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetOrthoSize_ = nullptr;
  const il2cpp::MethodInfo* mCameraSetOrthoSize_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetFov_ = nullptr;
  const il2cpp::MethodInfo* mCameraSetFov_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetNear_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetFar_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetPixelW_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetPixelH_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetDepth_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetCullingMask_ = nullptr;
  const il2cpp::MethodInfo* mCameraGetTargetTexture_ = nullptr;
  const il2cpp::MethodInfo* mTimeGetFrameCount_ = nullptr;
  const il2cpp::MethodInfo* mArrayGetValue_ = nullptr;
  il2cpp::Il2CppObject* typeCameraObj_ = nullptr;
  il2cpp::Il2CppObject* typeCameraControllerBaseObj_ = nullptr;

  // Resolved ElegooScan camera controller symbols
  il2cpp::Il2CppClass* clsCameraControllerBase_ = nullptr;
  const il2cpp::MethodInfo* mCtrlResetCamera_ = nullptr;
  const il2cpp::MethodInfo* mCtrlEnsureBounds_ = nullptr;
  const il2cpp::MethodInfo* mCtrlSetOrthoSize_ = nullptr;
  size_t offCtrlBounds_ = 0;
  size_t offCtrlTarget_ = 0;
  size_t offCtrlModelSize_ = 0;
  size_t offCtrlMinOrtho_ = 0;
  size_t offCtrlMaxOrtho_ = 0;
  size_t offCtrlLock_ = 0;
  size_t offCtrlCameraField_ = 0;

  il2cpp::Il2CppObject* activeController_ = nullptr;
  il2cpp::Il2CppObject* activeCamera_ = nullptr;
  bool loggedBoundsOnce_ = false;

  // Cross-thread shared state
  mutable std::mutex snapshotMutex_;
  CameraSnapshot snapshot_{};
  uint64_t seqCounter_ = 0;

  std::mutex pendingMutex_;
  PendingCameraPose pendingPose_{};
  bool pendingReset_ = false;
};

}  // namespace elegoo6dof
