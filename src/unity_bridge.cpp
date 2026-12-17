#include "unity_bridge.h"

#include "common/log.h"
#include "common/win_util.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace elegoo6dof {

namespace {

thread_local bool t_inHook = false;

bool GetModuleRange(HMODULE mod, uintptr_t& baseOut, uintptr_t& endOut) {
  if (!mod) return false;
  auto* base = reinterpret_cast<const uint8_t*>(mod);
  auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
  auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
  baseOut = reinterpret_cast<uintptr_t>(base);
  endOut = baseOut + nt->OptionalHeader.SizeOfImage;
  return true;
}

template <typename T>
bool UnboxValue(const il2cpp::Api& api, il2cpp::Il2CppObject* boxed, T& out) {
  if (!boxed || !api.object_unbox) return false;
  void* ptr = api.object_unbox(boxed);
  if (!ptr) return false;
  std::memcpy(&out, ptr, sizeof(T));
  return true;
}

}  // namespace

UnityBridge& UnityBridge::Get() {
  static UnityBridge instance;
  return instance;
}

bool UnityBridge::FindAndHookInvokeSlot(HMODULE unityPlayer,
                                        HMODULE gameAssembly) {
  uintptr_t gaBase = 0, gaEnd = 0;
  if (!GetModuleRange(gameAssembly, gaBase, gaEnd)) {
    LOG_ERR("Failed to inspect GameAssembly.dll PE header");
    return false;
  }

  void* targetFn = reinterpret_cast<void*>(api_.runtime_invoke);
  if (!targetFn) {
    return false;
  }

  auto* upBase = reinterpret_cast<uint8_t*>(unityPlayer);
  auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(upBase);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
  auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(upBase + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

  const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
  void** bestSlot = nullptr;
  int bestScore = -1;

  for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
    if ((sec->Characteristics & IMAGE_SCN_MEM_WRITE) == 0) {
      continue;
    }
    const size_t secSize = sec->Misc.VirtualSize;
    if (secSize < sizeof(void*)) continue;

    auto* start = reinterpret_cast<void**>(upBase + sec->VirtualAddress);
    const size_t count = secSize / sizeof(void*);
    for (size_t idx = 0; idx < count; ++idx) {
      if (start[idx] != targetFn) continue;

      // Score by how many neighboring pointers also point into GameAssembly.dll
      int score = 0;
      const size_t lo = idx >= 8 ? idx - 8 : 0;
      const size_t hi = std::min(count, idx + 9);
      for (size_t j = lo; j < hi; ++j) {
        if (j == idx) continue;
        const uintptr_t p = reinterpret_cast<uintptr_t>(start[j]);
        if (p >= gaBase && p < gaEnd) {
          ++score;
        }
      }
      LOG_DBG("Candidate il2cpp_runtime_invoke slot at %p (rva=0x%zx score=%d)",
              static_cast<void*>(&start[idx]),
              static_cast<size_t>(reinterpret_cast<uint8_t*>(&start[idx]) -
                                  upBase),
              score);
      if (score > bestScore) {
        bestScore = score;
        bestSlot = &start[idx];
      }
    }
  }

  if (!bestSlot) {
    LOG_ERR("Could not locate il2cpp_runtime_invoke slot in UnityPlayer.dll");
    return false;
  }

  invokeSlot_ = bestSlot;
  origInvoke_ = api_.runtime_invoke;
  void* prev = InterlockedExchangePointer(
      invokeSlot_,
      reinterpret_cast<void*>(&UnityBridge::HookIl2CppRuntimeInvoke));
  hooked_.store(true, std::memory_order_release);
  LOG_INF(
      "Hooked UnityPlayer!il2cpp_runtime_invoke slot=%p (score=%d prev=%p)",
      static_cast<void*>(invokeSlot_), bestScore, prev);
  return true;
}

bool UnityBridge::Initialize(std::atomic<bool>& stopFlag, uint32_t timeoutMs) {
  shuttingDown_.store(false, std::memory_order_release);

  const ULONGLONG deadline = GetTickCount64() + timeoutMs;
  HMODULE unityPlayer = nullptr;
  HMODULE gameAssembly = nullptr;

  while (!stopFlag.load(std::memory_order_acquire)) {
    unityPlayer = GetModuleHandleW(L"UnityPlayer.dll");
    gameAssembly = GetModuleHandleW(L"GameAssembly.dll");
    if (unityPlayer && gameAssembly) {
      break;
    }
    if (GetTickCount64() >= deadline) {
      LOG_ERR("Timed out waiting for UnityPlayer.dll / GameAssembly.dll");
      return false;
    }
    Sleep(50);
  }

  if (stopFlag.load(std::memory_order_acquire)) {
    return false;
  }

  if (!api_.Resolve(gameAssembly)) {
    LOG_ERR("Failed to resolve required IL2CPP exports from GameAssembly.dll");
    return false;
  }

  // Wait briefly for UnityPlayer.dll to finish populating its IL2CPP function
  // pointer table if we injected at process startup (CREATE_SUSPENDED).
  while (!stopFlag.load(std::memory_order_acquire)) {
    if (FindAndHookInvokeSlot(unityPlayer, gameAssembly)) {
      return true;
    }
    if (GetTickCount64() >= deadline) {
      return false;
    }
    Sleep(100);
  }
  return false;
}

void UnityBridge::Shutdown() {
  shuttingDown_.store(true, std::memory_order_release);
  if (hooked_.exchange(false, std::memory_order_acq_rel) && invokeSlot_ &&
      origInvoke_) {
    InterlockedExchangePointer(invokeSlot_,
                               reinterpret_cast<void*>(origInvoke_));
    LOG_INF("Restored UnityPlayer!il2cpp_runtime_invoke slot=%p",
            static_cast<void*>(invokeSlot_));
  }

  for (int i = 0; i < 100 && inFlight_.load(std::memory_order_acquire) > 0;
       ++i) {
    Sleep(10);
  }
  invokeSlot_ = nullptr;
  origInvoke_ = nullptr;
}

CameraSnapshot UnityBridge::GetSnapshot() const {
  std::lock_guard<std::mutex> lock(snapshotMutex_);
  return snapshot_;
}

void UnityBridge::SubmitPendingPose(const PendingCameraPose& pose) {
  std::lock_guard<std::mutex> lock(pendingMutex_);
  pendingPose_ = pose;
}

void UnityBridge::RequestResetCamera() {
  std::lock_guard<std::mutex> lock(pendingMutex_);
  pendingReset_ = true;
}

void UnityBridge::WakeViewport() {
  HWND hwnd = FindMainWindowByPid(GetCurrentProcessId());
  if (hwnd) {
    InvalidateRect(hwnd, nullptr, FALSE);
  }
}

il2cpp::Il2CppObject* UnityBridge::HookIl2CppRuntimeInvoke(
    const il2cpp::MethodInfo* method, void* obj, void** params,
    il2cpp::Il2CppException** exc) {
  UnityBridge& self = UnityBridge::Get();
  self.inFlight_.fetch_add(1, std::memory_order_acq_rel);

  il2cpp::RuntimeInvokeFn orig = self.origInvoke_;
  il2cpp::Il2CppObject* ret =
      orig ? orig(method, obj, params, exc) : nullptr;

  if (!t_inHook && !self.shuttingDown_.load(std::memory_order_acquire) &&
      method && orig) {
    t_inHook = true;
    self.TickOnMainThread(method, obj);
    t_inHook = false;
  }

  self.inFlight_.fetch_sub(1, std::memory_order_acq_rel);
  return ret;
}

void UnityBridge::ResolveUnitySymbolsOnMainThread() {
  symbolsResolved_ = true;
  il2cpp::Il2CppDomain* domain = api_.domain_get();
  if (!domain) {
    LOG_ERR("il2cpp_domain_get returned null");
    return;
  }

  size_t asmCount = 0;
  const il2cpp::Il2CppAssembly** asms =
      api_.domain_get_assemblies(domain, &asmCount);
  if (!asms || asmCount == 0) {
    LOG_ERR("il2cpp_domain_get_assemblies returned empty");
    return;
  }

  for (size_t i = 0; i < asmCount; ++i) {
    const il2cpp::Il2CppImage* img = api_.assembly_get_image(asms[i]);
    if (!img) continue;
    const char* name = api_.image_get_name(img);
    if (!name) continue;

    if (std::strcmp(name, "UnityEngine.CoreModule.dll") == 0) {
      clsObject_ = api_.class_from_name(img, "UnityEngine", "Object");
      clsComponent_ = api_.class_from_name(img, "UnityEngine", "Component");
      clsBehaviour_ = api_.class_from_name(img, "UnityEngine", "Behaviour");
      clsGameObject_ = api_.class_from_name(img, "UnityEngine", "GameObject");
      clsTransform_ = api_.class_from_name(img, "UnityEngine", "Transform");
      clsCamera_ = api_.class_from_name(img, "UnityEngine", "Camera");
      clsTime_ = api_.class_from_name(img, "UnityEngine", "Time");
    } else if (std::strcmp(name, "mscorlib.dll") == 0) {
      clsArray_ = api_.class_from_name(img, "System", "Array");
    }

    // Search for ElegooScan's CameraControllerBase in any assembly/namespace
    if (!clsCameraControllerBase_ && api_.image_get_class_count &&
        api_.image_get_class) {
      if (std::strncmp(name, "System", 6) != 0 &&
          std::strncmp(name, "Unity", 5) != 0 &&
          std::strcmp(name, "mscorlib.dll") != 0) {
        const size_t clsCount = api_.image_get_class_count(img);
        for (size_t c = 0; c < clsCount; ++c) {
          auto* cls = const_cast<il2cpp::Il2CppClass*>(
              api_.image_get_class(img, c));
          if (!cls) continue;
          const char* cname = api_.class_get_name(cls);
          if (cname && std::strcmp(cname, "CameraControllerBase") == 0) {
            clsCameraControllerBase_ = cls;
            const char* ns = api_.class_get_namespace(cls);
            LOG_INF("Found CameraControllerBase in %s (ns=\"%s\")", name,
                    ns ? ns : "");
            break;
          }
        }
      }
    }
  }

  if (clsObject_) {
    mObjectOpImplicitBool_ =
        api_.class_get_method_from_name(clsObject_, "op_Implicit", 1);
    // Pick exact UnityEngine.Object.FindObjectsOfType(System.Type) overload
    // (avoiding generic FindObjectsOfType<T>(bool) which also has 1 param).
    if (api_.class_get_methods && api_.method_get_param_count &&
        api_.method_get_param && api_.type_get_name) {
      void* iter = nullptr;
      while (const il2cpp::MethodInfo* m =
                 api_.class_get_methods(clsObject_, &iter)) {
        const char* mn = api_.method_get_name(m);
        if (!mn || std::strcmp(mn, "FindObjectsOfType") != 0) continue;
        if (api_.method_get_param_count(m) != 1) continue;
        const il2cpp::Il2CppType* pt = api_.method_get_param(m, 0);
        if (!pt) continue;
        char* tn = api_.type_get_name(pt);
        const bool isSysType = (tn && std::strcmp(tn, "System.Type") == 0);
        if (tn && api_.free_fn) api_.free_fn(tn);
        if (isSysType) {
          mObjectFindObjectsOfType_ = m;
          break;
        }
      }
    }
    if (!mObjectFindObjectsOfType_) {
      mObjectFindObjectsOfType_ =
          api_.class_get_method_from_name(clsObject_, "FindObjectsOfType", 1);
    }
  }
  if (clsComponent_) {
    mComponentGetTransform_ =
        api_.class_get_method_from_name(clsComponent_, "get_transform", 0);
    mComponentGetGameObject_ =
        api_.class_get_method_from_name(clsComponent_, "get_gameObject", 0);
  }
  if (clsBehaviour_) {
    mBehaviourGetActiveAndEnabled_ = api_.class_get_method_from_name(
        clsBehaviour_, "get_isActiveAndEnabled", 0);
  }
  if (clsGameObject_) {
    mGameObjectGetComponentType_ =
        api_.class_get_method_from_name(clsGameObject_, "GetComponent", 1);
  }
  if (clsTransform_) {
    mTransformGetPosition_ =
        api_.class_get_method_from_name(clsTransform_, "get_position", 0);
    mTransformSetPosition_ =
        api_.class_get_method_from_name(clsTransform_, "set_position", 1);
    mTransformGetRotation_ =
        api_.class_get_method_from_name(clsTransform_, "get_rotation", 0);
    mTransformSetRotation_ =
        api_.class_get_method_from_name(clsTransform_, "set_rotation", 1);
  }
  if (clsCamera_) {
    mCameraGetMain_ =
        api_.class_get_method_from_name(clsCamera_, "get_main", 0);
    mCameraGetAllCameras_ =
        api_.class_get_method_from_name(clsCamera_, "get_allCameras", 0);
    mCameraGetOrthographic_ =
        api_.class_get_method_from_name(clsCamera_, "get_orthographic", 0);
    mCameraGetOrthoSize_ =
        api_.class_get_method_from_name(clsCamera_, "get_orthographicSize", 0);
    mCameraSetOrthoSize_ =
        api_.class_get_method_from_name(clsCamera_, "set_orthographicSize", 1);
    mCameraGetFov_ =
        api_.class_get_method_from_name(clsCamera_, "get_fieldOfView", 0);
    mCameraSetFov_ =
        api_.class_get_method_from_name(clsCamera_, "set_fieldOfView", 1);
    mCameraGetNear_ =
        api_.class_get_method_from_name(clsCamera_, "get_nearClipPlane", 0);
    mCameraGetFar_ =
        api_.class_get_method_from_name(clsCamera_, "get_farClipPlane", 0);
    mCameraGetPixelW_ =
        api_.class_get_method_from_name(clsCamera_, "get_pixelWidth", 0);
    mCameraGetPixelH_ =
        api_.class_get_method_from_name(clsCamera_, "get_pixelHeight", 0);
    mCameraGetDepth_ =
        api_.class_get_method_from_name(clsCamera_, "get_depth", 0);
    mCameraGetCullingMask_ =
        api_.class_get_method_from_name(clsCamera_, "get_cullingMask", 0);
    mCameraGetTargetTexture_ =
        api_.class_get_method_from_name(clsCamera_, "get_targetTexture", 0);

    if (api_.class_get_type && api_.type_get_object) {
      const il2cpp::Il2CppType* camType = api_.class_get_type(clsCamera_);
      if (camType) {
        typeCameraObj_ = api_.type_get_object(camType);
      }
    }
  }
  if (clsTime_) {
    mTimeGetFrameCount_ =
        api_.class_get_method_from_name(clsTime_, "get_frameCount", 0);
  }
  if (clsArray_) {
    mArrayGetValue_ =
        api_.class_get_method_from_name(clsArray_, "GetValue", 1);
  }

  if (clsCameraControllerBase_) {
    if (api_.class_get_type && api_.type_get_object) {
      const il2cpp::Il2CppType* ctrlType =
          api_.class_get_type(clsCameraControllerBase_);
      if (ctrlType) {
        typeCameraControllerBaseObj_ = api_.type_get_object(ctrlType);
      }
    }
    mCtrlResetCamera_ = api_.class_get_method_from_name(
        clsCameraControllerBase_, "ResetCamera", 1);
    mCtrlEnsureBounds_ = api_.class_get_method_from_name(
        clsCameraControllerBase_, "EnsureBoundsInFrontOfNearClipPlane", 0);
    mCtrlSetOrthoSize_ = api_.class_get_method_from_name(
        clsCameraControllerBase_, "SetOrthographicSize", 1);

    auto probeField = [&](const char* fname, size_t& offOut) {
      il2cpp::FieldInfo* f =
          api_.class_get_field_from_name(clsCameraControllerBase_, fname);
      if (f) {
        offOut = api_.field_get_offset(f);
        LOG_DBG("CameraControllerBase.%s offset=0x%zx", fname, offOut);
      }
    };
    probeField("_bounds", offCtrlBounds_);
    probeField("target", offCtrlTarget_);
    probeField("_modelSize", offCtrlModelSize_);
    probeField("minOrthoSize", offCtrlMinOrtho_);
    probeField("maxOrthoSize", offCtrlMaxOrtho_);
    probeField("_lock", offCtrlLock_);

    // Inspect fields to locate any UnityEngine.Camera reference field
    if (api_.class_get_fields && api_.field_get_type && api_.type_get_name) {
      void* iter = nullptr;
      while (il2cpp::FieldInfo* f =
                 api_.class_get_fields(clsCameraControllerBase_, &iter)) {
        const il2cpp::Il2CppType* ft = api_.field_get_type(f);
        if (!ft) continue;
        char* tname = api_.type_get_name(ft);
        if (tname) {
          if (std::strcmp(tname, "UnityEngine.Camera") == 0 &&
              offCtrlCameraField_ == 0) {
            offCtrlCameraField_ = api_.field_get_offset(f);
            const char* fn =
                api_.field_get_name ? api_.field_get_name(f) : "?";
            LOG_INF("CameraControllerBase Camera field: %s (offset=0x%zx)", fn,
                    offCtrlCameraField_);
          }
          if (api_.free_fn) api_.free_fn(tname);
        }
      }
    }
  }

  LOG_INF(
      "IL2CPP symbols resolved: Camera=%p Transform=%p Time=%p "
      "CameraControllerBase=%p (ResetCamera=%p EnsureBounds=%p)",
      static_cast<void*>(clsCamera_), static_cast<void*>(clsTransform_),
      static_cast<void*>(clsTime_),
      static_cast<void*>(clsCameraControllerBase_),
      static_cast<const void*>(mCtrlResetCamera_),
      static_cast<const void*>(mCtrlEnsureBounds_));
}

bool UnityBridge::IsUnityObjectAlive(il2cpp::Il2CppObject* obj) {
  if (!obj || !origInvoke_) return false;
  if (!mObjectOpImplicitBool_) return true;
  void* args[1] = {obj};
  il2cpp::Il2CppException* exc = nullptr;
  il2cpp::Il2CppObject* res =
      origInvoke_(mObjectOpImplicitBool_, nullptr, args, &exc);
  if (exc || !res) return false;
  uint8_t alive = 0;
  return UnboxValue(api_, res, alive) && alive != 0;
}

bool UnityBridge::IsBehaviourActiveAndEnabled(il2cpp::Il2CppObject* behav) {
  if (!behav || !origInvoke_ || !mBehaviourGetActiveAndEnabled_) return false;
  il2cpp::Il2CppException* exc = nullptr;
  il2cpp::Il2CppObject* res =
      origInvoke_(mBehaviourGetActiveAndEnabled_, behav, nullptr, &exc);
  if (exc || !res) return false;
  uint8_t active = 0;
  return UnboxValue(api_, res, active) && active != 0;
}

il2cpp::Il2CppObject* UnityBridge::GetCameraFromController(
    il2cpp::Il2CppObject* ctrl) {
  if (!ctrl || !origInvoke_) return nullptr;

  // 1. Direct UnityEngine.Camera field on CameraControllerBase (if found)
  if (offCtrlCameraField_ != 0) {
    auto* camPtr = *reinterpret_cast<il2cpp::Il2CppObject**>(
        reinterpret_cast<uint8_t*>(ctrl) + offCtrlCameraField_);
    if (IsUnityObjectAlive(camPtr)) {
      return camPtr;
    }
  }

  // 2. GetComponent(typeof(UnityEngine.Camera)) on controller's GameObject
  if (mComponentGetGameObject_ && mGameObjectGetComponentType_ &&
      typeCameraObj_) {
    il2cpp::Il2CppException* exc = nullptr;
    il2cpp::Il2CppObject* go =
        origInvoke_(mComponentGetGameObject_, ctrl, nullptr, &exc);
    if (!exc && IsUnityObjectAlive(go)) {
      void* args[1] = {typeCameraObj_};
      il2cpp::Il2CppObject* cam =
          origInvoke_(mGameObjectGetComponentType_, go, args, &exc);
      if (!exc && IsUnityObjectAlive(cam)) {
        return cam;
      }
    }
  }
  return nullptr;
}

il2cpp::Il2CppObject* UnityBridge::ResolveActiveCamera() {
  // Prefer camera belonging to the cached CameraControllerBase, as long as
  // both the controller and its attached Camera are still alive and active.
  // If the user switches views/modes and the old camera is disabled, clear
  // activeController_ immediately so we re-discover the new active controller.
  il2cpp::Il2CppObject* fallbackCtrlCam = nullptr;
  if (activeController_) {
    if (IsReadable(activeController_, 16) &&
        IsUnityObjectAlive(activeController_)) {
      il2cpp::Il2CppObject* ctrlCam = GetCameraFromController(activeController_);
      if (ctrlCam && IsBehaviourActiveAndEnabled(ctrlCam)) {
        if (IsBehaviourActiveAndEnabled(activeController_)) {
          return ctrlCam;
        }
        // Controller is alive with an active camera, but disabled; allow the
        // periodic scan below to promote a newly-enabled controller if one exists.
        fallbackCtrlCam = ctrlCam;
      } else {
        LOG_INF("Cached CameraControllerBase=%p camera became inactive; re-scanning",
                static_cast<void*>(activeController_));
        activeController_ = nullptr;
        lastCtrlScanMs_ = 0;
      }
    } else {
      activeController_ = nullptr;
      lastCtrlScanMs_ = 0;
    }
  }

  // Query UnityEngine.Object.FindObjectsOfType(typeof(CameraControllerBase))
  // when no enabled controller is cached.
  if ((!activeController_ || fallbackCtrlCam) && mObjectFindObjectsOfType_ &&
      typeCameraControllerBaseObj_) {
    const uint64_t nowMs = GetTickCount64();
    if (nowMs - lastCtrlScanMs_ >= 1000) {
      lastCtrlScanMs_ = nowMs;
      void* args[1] = {typeCameraControllerBaseObj_};
      il2cpp::Il2CppException* exc = nullptr;
      auto* arr = reinterpret_cast<il2cpp::Il2CppArray*>(
          origInvoke_(mObjectFindObjectsOfType_, nullptr, args, &exc));
      if (!exc && arr) {
        const uint32_t len = api_.array_length(arr);
        LOG_DBG("FindObjectsOfType(CameraControllerBase) count=%u", len);
        auto** elems = reinterpret_cast<il2cpp::Il2CppObject**>(
            reinterpret_cast<uint8_t*>(arr) + 32);
        il2cpp::Il2CppObject* bestCtrl = nullptr;
        il2cpp::Il2CppObject* bestCam = nullptr;
        int64_t bestScore = -1;
        for (uint32_t i = 0; i < len && i < 32; ++i) {
          il2cpp::Il2CppObject* c = elems[i];
          if (!c || !IsReadable(c, 16)) continue;
          const bool alive = IsUnityObjectAlive(c);
          const bool enabled = alive && IsBehaviourActiveAndEnabled(c);
          il2cpp::Il2CppObject* cam = alive ? GetCameraFromController(c) : nullptr;
          const bool camActive = cam && IsBehaviourActiveAndEnabled(cam);
          const char* cname = api_.class_get_name(api_.object_get_class(c));
          LOG_DBG("  ctrl[%u]=%p (%s) alive=%d enabled=%d cam=%p camActive=%d", i,
                  static_cast<void*>(c), cname ? cname : "?", alive ? 1 : 0,
                  enabled ? 1 : 0, static_cast<void*>(cam), camActive ? 1 : 0);
          if (camActive) {
            int32_t pw = 0, ph = 0;
            if (mCameraGetPixelW_) {
              auto* r = origInvoke_(mCameraGetPixelW_, cam, nullptr, &exc);
              if (!exc) UnboxValue(api_, r, pw);
            }
            if (mCameraGetPixelH_) {
              auto* r = origInvoke_(mCameraGetPixelH_, cam, nullptr, &exc);
              if (!exc) UnboxValue(api_, r, ph);
            }
            const int64_t score =
                (enabled ? 1000000000LL : 0LL) +
                static_cast<int64_t>(pw) * static_cast<int64_t>(ph);
            if (score > bestScore) {
              bestScore = score;
              bestCtrl = c;
              bestCam = cam;
            }
          }
        }
        if (bestCtrl && bestCam) {
          if (bestCtrl != activeController_) {
            activeController_ = bestCtrl;
            loggedBoundsOnce_ = false;
            const char* cname =
                api_.class_get_name(api_.object_get_class(bestCtrl));
            LOG_INF("Discovered active CameraControllerBase=%p (%s) cam=%p",
                    static_cast<void*>(bestCtrl), cname ? cname : "?",
                    static_cast<void*>(bestCam));
          }
          return bestCam;
        }
      }
    }
  }

  if (fallbackCtrlCam) {
    return fallbackCtrlCam;
  }

  // Next, scan Camera.allCameras for an active 3D viewport camera
  if (mCameraGetAllCameras_) {
    il2cpp::Il2CppException* exc = nullptr;
    auto* arr = reinterpret_cast<il2cpp::Il2CppArray*>(
        origInvoke_(mCameraGetAllCameras_, nullptr, nullptr, &exc));
    if (!exc && arr) {
      const uint32_t len = api_.array_length(arr);
      if (len == 0) {
        if (!loggedZeroCams_) {
          LOG_DBG("Camera.allCameras length=0 (waiting for scene)");
          loggedZeroCams_ = true;
        }
      } else if (loggedCamCount_ == 0) {
        LOG_DBG("Camera.allCameras length=%u", len);
      }
      // Standard x64 Il2CppArray header is 32 bytes (Il2CppObject[16] +
      // bounds*[8] + max_length[8]), followed by Il2CppObject* elements.
      auto** elems = reinterpret_cast<il2cpp::Il2CppObject**>(
          reinterpret_cast<uint8_t*>(arr) + 32);
      il2cpp::Il2CppObject* best = nullptr;
      int bestArea = -1;
      for (uint32_t i = 0; i < len && i < 32; ++i) {
        il2cpp::Il2CppObject* cam = elems[i];
        if (!cam || !IsReadable(cam, 16)) continue;
        if (api_.object_get_class(cam) != clsCamera_) continue;
        if (!IsUnityObjectAlive(cam)) continue;
        if (!IsBehaviourActiveAndEnabled(cam)) continue;

        int32_t pw = 0, ph = 0;
        if (mCameraGetPixelW_) {
          auto* r = origInvoke_(mCameraGetPixelW_, cam, nullptr, &exc);
          if (!exc) UnboxValue(api_, r, pw);
        }
        if (mCameraGetPixelH_) {
          auto* r = origInvoke_(mCameraGetPixelH_, cam, nullptr, &exc);
          if (!exc) UnboxValue(api_, r, ph);
        }
        float depth = 0.0f;
        if (mCameraGetDepth_) {
          auto* r = origInvoke_(mCameraGetDepth_, cam, nullptr, &exc);
          if (!exc) UnboxValue(api_, r, depth);
        }
        uint8_t ortho = 0;
        if (mCameraGetOrthographic_) {
          auto* r = origInvoke_(mCameraGetOrthographic_, cam, nullptr, &exc);
          if (!exc) UnboxValue(api_, r, ortho);
        }
        int32_t mask = 0;
        if (mCameraGetCullingMask_) {
          auto* r = origInvoke_(mCameraGetCullingMask_, cam, nullptr, &exc);
          if (!exc) UnboxValue(api_, r, mask);
        }
        il2cpp::Il2CppObject* targetTex = nullptr;
        if (mCameraGetTargetTexture_) {
          targetTex = origInvoke_(mCameraGetTargetTexture_, cam, nullptr, &exc);
          if (exc) targetTex = nullptr;
        }

        il2cpp::Il2CppObject* ctrlOnCam = nullptr;
        if (mComponentGetGameObject_ && mGameObjectGetComponentType_ &&
            typeCameraControllerBaseObj_) {
          il2cpp::Il2CppObject* go =
              origInvoke_(mComponentGetGameObject_, cam, nullptr, &exc);
          if (!exc && IsUnityObjectAlive(go)) {
            void* args[1] = {typeCameraControllerBaseObj_};
            il2cpp::Il2CppObject* c =
                origInvoke_(mGameObjectGetComponentType_, go, args, &exc);
            if (!exc && IsUnityObjectAlive(c) &&
                IsBehaviourActiveAndEnabled(c)) {
              ctrlOnCam = c;
            }
          }
        }

        if (loggedCamCount_ < 16) {
          LOG_DBG(
              "Camera[%u]=%p vp=%dx%d ortho=%d depth=%.1f mask=0x%x rt=%p "
              "ctrl=%p",
              i, static_cast<void*>(cam), pw, ph, ortho ? 1 : 0, depth,
              static_cast<unsigned>(mask), static_cast<void*>(targetTex),
              static_cast<void*>(ctrlOnCam));
          ++loggedCamCount_;
        }

        // Strongly prefer cameras that have an active CameraControllerBase
        // component attached; otherwise fall back to largest pixel area.
        const int score = (ctrlOnCam ? 100000000 : 0) + (pw * ph);
        if (score > bestArea) {
          bestArea = score;
          best = cam;
          if (ctrlOnCam) {
            activeController_ = ctrlOnCam;
          }
        }
      }
      if (best) return best;
    }
  }

  // Fallback: Camera.main
  if (mCameraGetMain_) {
    il2cpp::Il2CppException* exc = nullptr;
    il2cpp::Il2CppObject* cam =
        origInvoke_(mCameraGetMain_, nullptr, nullptr, &exc);
    if (!exc && IsUnityObjectAlive(cam)) {
      return cam;
    }
  }

  return nullptr;
}

bool UnityBridge::ReadCameraState(il2cpp::Il2CppObject* camObj,
                                  il2cpp::Il2CppObject* ctrlObj,
                                  CameraSnapshot& out) {
  if (!camObj || !mComponentGetTransform_ || !mTransformGetPosition_ ||
      !mTransformGetRotation_) {
    return false;
  }

  il2cpp::Il2CppException* exc = nullptr;
  il2cpp::Il2CppObject* xform =
      origInvoke_(mComponentGetTransform_, camObj, nullptr, &exc);
  if (exc || !IsUnityObjectAlive(xform)) {
    return false;
  }

  il2cpp::Vector3f pos{};
  il2cpp::Quaternionf rot{0.0f, 0.0f, 0.0f, 1.0f};
  {
    auto* r = origInvoke_(mTransformGetPosition_, xform, nullptr, &exc);
    if (exc || !UnboxValue(api_, r, pos)) return false;
  }
  {
    auto* r = origInvoke_(mTransformGetRotation_, xform, nullptr, &exc);
    if (exc || !UnboxValue(api_, r, rot)) return false;
  }

  uint8_t isOrtho = 1;
  if (mCameraGetOrthographic_) {
    auto* r = origInvoke_(mCameraGetOrthographic_, camObj, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, isOrtho);
  }
  float orthoSize = 100.0f;
  if (mCameraGetOrthoSize_) {
    auto* r = origInvoke_(mCameraGetOrthoSize_, camObj, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, orthoSize);
  }
  float fov = 45.0f;
  if (mCameraGetFov_) {
    auto* r = origInvoke_(mCameraGetFov_, camObj, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, fov);
  }
  float nearClip = 0.1f;
  if (mCameraGetNear_) {
    auto* r = origInvoke_(mCameraGetNear_, camObj, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, nearClip);
  }
  float farClip = 10000.0f;
  if (mCameraGetFar_) {
    auto* r = origInvoke_(mCameraGetFar_, camObj, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, farClip);
  }
  int32_t pw = 1280, ph = 720;
  if (mCameraGetPixelW_) {
    auto* r = origInvoke_(mCameraGetPixelW_, camObj, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, pw);
  }
  if (mCameraGetPixelH_) {
    auto* r = origInvoke_(mCameraGetPixelH_, camObj, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, ph);
  }

  out.valid = true;
  out.locked = false;
  out.viewW = pw > 0 ? pw : 1280;
  out.viewH = ph > 0 ? ph : 720;
  out.cam.position = {pos.x, pos.y, pos.z};
  out.cam.rotation = QuatNormalize({rot.x, rot.y, rot.z, rot.w});
  out.cam.isOrthographic = (isOrtho != 0);
  out.cam.orthoSize = orthoSize;
  out.cam.fovYDeg = fov;
  out.cam.nearClip = nearClip;
  out.cam.farClip = farClip;
  out.cam.minOrthoSize = 0.01;
  out.cam.maxOrthoSize = 1e6;
  out.modelBBox.valid = false;

  if (ctrlObj && IsReadable(ctrlObj, 16) && IsUnityObjectAlive(ctrlObj) &&
      GetCameraFromController(ctrlObj) == camObj) {
    auto* base = reinterpret_cast<const uint8_t*>(ctrlObj);
    // Note: intentionally do not gate SpaceMouse input on CameraControllerBase._lock,
    // which ElegooScan sets when the mouse leaves the 3D viewport or a UI panel is active.
    if (offCtrlMinOrtho_ != 0) {
      const float v = *reinterpret_cast<const float*>(base + offCtrlMinOrtho_);
      if (std::isfinite(v) && v > 0.0f) out.cam.minOrthoSize = v;
    }
    if (offCtrlMaxOrtho_ != 0) {
      const float v = *reinterpret_cast<const float*>(base + offCtrlMaxOrtho_);
      if (std::isfinite(v) && v > out.cam.minOrthoSize) {
        out.cam.maxOrthoSize = v;
      }
    }
    if (offCtrlBounds_ != 0) {
      il2cpp::Boundsf b{};
      std::memcpy(&b, base + offCtrlBounds_, sizeof(b));
      if (std::isfinite(b.center.x) && std::isfinite(b.extents.x) &&
          (b.extents.x > 1e-4f || b.extents.y > 1e-4f ||
           b.extents.z > 1e-4f)) {
        out.modelBBox.valid = true;
        out.modelBBox.min = {b.center.x - b.extents.x,
                             b.center.y - b.extents.y,
                             b.center.z - b.extents.z};
        out.modelBBox.max = {b.center.x + b.extents.x,
                             b.center.y + b.extents.y,
                             b.center.z + b.extents.z};
      }
    }

    // Fallback: if _bounds is empty, use target Transform position + _modelSize
    if (!out.modelBBox.valid && offCtrlTarget_ != 0 && mTransformGetPosition_) {
      auto* tgtObj = *reinterpret_cast<il2cpp::Il2CppObject* const*>(
          base + offCtrlTarget_);
      if (tgtObj && IsReadable(tgtObj, 16) && IsUnityObjectAlive(tgtObj)) {
        il2cpp::Il2CppObject* tgtXform = tgtObj;
        if (api_.object_get_class(tgtObj) != clsTransform_ &&
            mComponentGetTransform_) {
          tgtXform = origInvoke_(mComponentGetTransform_, tgtObj, nullptr, &exc);
          if (exc) tgtXform = nullptr;
        }
        if (tgtXform && IsUnityObjectAlive(tgtXform)) {
          il2cpp::Vector3f tpos{};
          auto* r = origInvoke_(mTransformGetPosition_, tgtXform, nullptr, &exc);
          if (!exc && UnboxValue(api_, r, tpos) && std::isfinite(tpos.x)) {
            float half = 50.0f;
            if (offCtrlModelSize_ != 0) {
              const float ms =
                  *reinterpret_cast<const float*>(base + offCtrlModelSize_);
              if (std::isfinite(ms) && ms > 1e-3f) half = ms * 0.5f;
            }
            out.modelBBox.valid = true;
            out.modelBBox.min = {tpos.x - half, tpos.y - half, tpos.z - half};
            out.modelBBox.max = {tpos.x + half, tpos.y + half, tpos.z + half};
          }
        }
      }
    }

    if (!loggedBoundsOnce_ && out.modelBBox.valid) {
      loggedBoundsOnce_ = true;
      const Vec3 c = (out.modelBBox.min + out.modelBBox.max) * 0.5;
      const Vec3 e = (out.modelBBox.max - out.modelBBox.min) * 0.5;
      LOG_INF(
          "CameraControllerBase bounds: center=(%.2f, %.2f, %.2f) "
          "extents=(%.2f, %.2f, %.2f) camPos=(%.2f, %.2f, %.2f) ortho=%d "
          "size=%.2f",
          c.x, c.y, c.z, e.x, e.y, e.z, out.cam.position.x, out.cam.position.y,
          out.cam.position.z, out.cam.isOrthographic ? 1 : 0,
          out.cam.orthoSize);
    }
  }
  return true;
}

void UnityBridge::ApplyPendingPose(il2cpp::Il2CppObject* camObj,
                                   il2cpp::Il2CppObject* ctrlObj,
                                   const PendingCameraPose& pose) {
  if (!pose.valid || !camObj || !mComponentGetTransform_ ||
      !mTransformSetPosition_ || !mTransformSetRotation_) {
    return;
  }

  il2cpp::Il2CppException* exc = nullptr;
  il2cpp::Il2CppObject* xform =
      origInvoke_(mComponentGetTransform_, camObj, nullptr, &exc);
  if (exc || !IsUnityObjectAlive(xform)) {
    return;
  }

  il2cpp::Vector3f pos{static_cast<float>(pose.cam.position.x),
                       static_cast<float>(pose.cam.position.y),
                       static_cast<float>(pose.cam.position.z)};
  il2cpp::Quaternionf rot{static_cast<float>(pose.cam.rotation.x),
                          static_cast<float>(pose.cam.rotation.y),
                          static_cast<float>(pose.cam.rotation.z),
                          static_cast<float>(pose.cam.rotation.w)};

  void* posArgs[1] = {&pos};
  origInvoke_(mTransformSetPosition_, xform, posArgs, &exc);

  void* rotArgs[1] = {&rot};
  origInvoke_(mTransformSetRotation_, xform, rotArgs, &exc);

  if (pose.cam.isOrthographic) {
    float sz = static_cast<float>(pose.cam.orthoSize);
    if (std::isfinite(sz) && sz > 1e-6f) {
      if (ctrlObj && mCtrlSetOrthoSize_ && IsUnityObjectAlive(ctrlObj)) {
        void* szArgs[1] = {&sz};
        origInvoke_(mCtrlSetOrthoSize_, ctrlObj, szArgs, &exc);
      } else if (mCameraSetOrthoSize_) {
        void* szArgs[1] = {&sz};
        origInvoke_(mCameraSetOrthoSize_, camObj, szArgs, &exc);
      }
    }
    if (ctrlObj && mCtrlEnsureBounds_ && IsUnityObjectAlive(ctrlObj)) {
      origInvoke_(mCtrlEnsureBounds_, ctrlObj, nullptr, &exc);
    }
  } else if (mCameraSetFov_) {
    float fov = static_cast<float>(pose.cam.fovYDeg);
    if (std::isfinite(fov) && fov >= 1.0f && fov <= 175.0f) {
      void* fovArgs[1] = {&fov};
      origInvoke_(mCameraSetFov_, camObj, fovArgs, &exc);
    }
  }
}

void UnityBridge::TickOnMainThread(const il2cpp::MethodInfo* method,
                                   void* obj) {
  const char* mname = api_.method_get_name(method);
  if (!mname) return;

  const bool isLateUpdate = (std::strcmp(mname, "LateUpdate") == 0);
  const bool isUpdate = (std::strcmp(mname, "Update") == 0);
  if (!isLateUpdate && !isUpdate) {
    return;
  }

  const DWORD tid = GetCurrentThreadId();
  if (mainThreadId_ == 0) {
    mainThreadId_ = tid;
    LOG_INF("Captured Unity main thread tid=%lu on %s",
            static_cast<unsigned long>(tid), mname);
  } else if (tid != mainThreadId_) {
    return;
  }

  if (!symbolsResolved_) {
    ResolveUnitySymbolsOnMainThread();
  }

  // Track active CameraControllerBase instances as they tick
  if (obj && clsCameraControllerBase_) {
    auto* ilObj = reinterpret_cast<il2cpp::Il2CppObject*>(obj);
    il2cpp::Il2CppClass* objCls = api_.object_get_class(ilObj);
    if (objCls &&
        (objCls == clsCameraControllerBase_ ||
         api_.class_is_subclass_of(objCls, clsCameraControllerBase_, false))) {
      if (activeController_ != ilObj && IsBehaviourActiveAndEnabled(ilObj)) {
        activeController_ = ilObj;
        const char* cname = api_.class_get_name(objCls);
        LOG_INF("Captured active CameraControllerBase=%p (%s)",
                static_cast<void*>(ilObj), cname ? cname : "?");
      }
    }
  }

  // Run at most once per Unity frame (prefer LateUpdate; allow Update if frame
  // advanced and LateUpdate hasn't fired yet)
  int frameCount = -1;
  if (mTimeGetFrameCount_) {
    il2cpp::Il2CppException* exc = nullptr;
    auto* r = origInvoke_(mTimeGetFrameCount_, nullptr, nullptr, &exc);
    if (!exc) UnboxValue(api_, r, frameCount);
  }
  const uint64_t nowMs = GetTickCount64();
  if (frameCount >= 0) {
    if (frameCount == lastTickFrame_) {
      return;
    }
    lastTickFrame_ = frameCount;
  } else {
    if (nowMs - lastTickMs_ < 8) {
      return;
    }
    lastTickMs_ = nowMs;
    frameCount = static_cast<int>(seqCounter_ + 1);
  }

  il2cpp::Il2CppObject* camObj = ResolveActiveCamera();
  if (!camObj) {
    return;
  }
  if (camObj != activeCamera_) {
    activeCamera_ = camObj;
    LOG_INF("Active UnityEngine.Camera=%p (controller=%p)",
            static_cast<void*>(activeCamera_),
            static_cast<void*>(activeController_));
  }

  // Drain pending reset / pose
  PendingCameraPose poseToApply{};
  bool doReset = false;
  {
    std::lock_guard<std::mutex> lock(pendingMutex_);
    if (pendingReset_) {
      doReset = true;
      pendingReset_ = false;
      pendingPose_.valid = false;
    } else if (pendingPose_.valid) {
      poseToApply = pendingPose_;
      pendingPose_.valid = false;
    }
  }

  if (doReset && activeController_ && mCtrlResetCamera_ &&
      IsUnityObjectAlive(activeController_)) {
    uint8_t refreshBounds = 0;
    void* args[1] = {&refreshBounds};
    il2cpp::Il2CppException* exc = nullptr;
    origInvoke_(mCtrlResetCamera_, activeController_, args, &exc);
    LOG_INF("Invoked CameraControllerBase.ResetCamera(false)");
  } else if (poseToApply.valid) {
    ApplyPendingPose(camObj, activeController_, poseToApply);
  }

  CameraSnapshot snap{};
  if (ReadCameraState(camObj, activeController_, snap)) {
    std::lock_guard<std::mutex> lock(snapshotMutex_);
    snap.seq = ++seqCounter_;
    snap.frameCount = frameCount;
    snapshot_ = snap;
  }
}

}  // namespace elegoo6dof
