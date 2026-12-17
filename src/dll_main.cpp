#include "common/log.h"
#include "common/win_util.h"
#include "navlib_controller.h"
#include "unity_bridge.h"

#include <windows.h>

#include <atomic>
#include <iterator>
#include <string>

namespace {

HMODULE g_module = nullptr;
std::atomic<bool> g_dllMainReturned{false};
std::atomic<bool> g_stop{false};

std::wstring StopEventName(DWORD pid) {
  return L"Local\\ElegooScan6DofStop_" + std::to_wstring(pid);
}

std::wstring SelfTestEventName(DWORD pid) {
  return L"Local\\ElegooScan6DofSelfTest_" + std::to_wstring(pid);
}

std::wstring InstanceMutexName(DWORD pid) {
  return L"Local\\ElegooScan6DofMutex_" + std::to_wstring(pid);
}

elegoo6dof::BridgeConfig LoadConfig(const std::wstring& iniPath) {
  elegoo6dof::BridgeConfig cfg;
  wchar_t buf[128]{};

  GetPrivateProfileStringW(L"elegooscan_6dof", L"log_level", L"info", buf,
                           static_cast<DWORD>(std::size(buf)), iniPath.c_str());
  cfg.logLevel = elegoo6dof::WideToUtf8(buf);

  cfg.enabled = GetPrivateProfileIntW(L"elegooscan_6dof", L"enabled", 1,
                                      iniPath.c_str()) != 0;
  cfg.allowRoll = GetPrivateProfileIntW(L"elegooscan_6dof", L"allow_roll", 1,
                                        iniPath.c_str()) != 0;
  cfg.selfTestOnStart = GetPrivateProfileIntW(L"elegooscan_6dof", L"selftest",
                                              0, iniPath.c_str()) != 0;

  GetPrivateProfileStringW(L"elegooscan_6dof", L"profile", L"ElegooScan",
                           buf, static_cast<DWORD>(std::size(buf)),
                           iniPath.c_str());
  if (buf[0] != L'\0') {
    cfg.profileHint = elegoo6dof::WideToUtf8(buf);
  }
  return cfg;
}

void SetThreadName(const wchar_t* name) {
  using SetThreadDescriptionFn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
  HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
  if (!k32) {
    return;
  }
  auto fn = reinterpret_cast<SetThreadDescriptionFn>(
      reinterpret_cast<void*>(GetProcAddress(k32, "SetThreadDescription")));
  if (fn) {
    fn(GetCurrentThread(), name);
  }
}

DWORD WINAPI WorkerThread(LPVOID) {
  while (!g_dllMainReturned.load(std::memory_order_acquire)) {
    Sleep(1);
  }
  Sleep(25);
  SetThreadName(L"ElegooScan6DofWorker");

  const DWORD pid = GetCurrentProcessId();
  const std::wstring moduleDir = elegoo6dof::GetModuleDirectory(g_module);
  const std::wstring iniPath = moduleDir + L"\\elegooscan_6dof.ini";
  const std::wstring logPath = moduleDir + L"\\elegooscan_6dof.log";

  const elegoo6dof::BridgeConfig cfg = LoadConfig(iniPath);
  elegoo6dof::Logger::Get().Open(logPath, cfg.logLevel);
  LOG_INF("elegooscan_6dof starting pid=%lu dir=\"%s\"",
          static_cast<unsigned long>(pid),
          elegoo6dof::WideToUtf8(moduleDir).c_str());

  HANDLE mutex = CreateMutexW(nullptr, TRUE, InstanceMutexName(pid).c_str());
  if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    LOG_WRN("instance mutex already exists; exiting duplicate worker");
    CloseHandle(mutex);
    elegoo6dof::Logger::Get().Close();
    FreeLibraryAndExitThread(g_module, 0);
  }

  HANDLE stopEvent =
      CreateEventW(nullptr, TRUE, FALSE, StopEventName(pid).c_str());
  HANDLE selfTestEvent =
      CreateEventW(nullptr, FALSE, FALSE, SelfTestEventName(pid).c_str());

  if (!elegoo6dof::UnityBridge::Get().Initialize(g_stop, 30000)) {
    LOG_ERR("UnityBridge initialization failed; unloading");
    if (stopEvent) CloseHandle(stopEvent);
    if (selfTestEvent) CloseHandle(selfTestEvent);
    if (mutex) CloseHandle(mutex);
    elegoo6dof::Logger::Get().Close();
    FreeLibraryAndExitThread(g_module, 1);
  }

  elegoo6dof::NavlibController navlib;
  if (!navlib.Initialize(cfg)) {
    LOG_ERR("NavlibController initialization failed; unloading");
    elegoo6dof::UnityBridge::Get().Shutdown();
    if (stopEvent) CloseHandle(stopEvent);
    if (selfTestEvent) CloseHandle(selfTestEvent);
    if (mutex) CloseHandle(mutex);
    elegoo6dof::Logger::Get().Close();
    FreeLibraryAndExitThread(g_module, 1);
  }

  if (cfg.selfTestOnStart) {
    navlib.RunSimultaneous6DofSelfTest();
  }

  while (!g_stop.load(std::memory_order_acquire)) {
    if (stopEvent && WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) {
      LOG_INF("stop event signaled");
      break;
    }
    if (selfTestEvent &&
        WaitForSingleObject(selfTestEvent, 0) == WAIT_OBJECT_0) {
      navlib.RunSimultaneous6DofSelfTest();
    }

    const bool focused = elegoo6dof::IsProcessForeground(pid);
    navlib.SetForegroundFocus(focused);

    Sleep(50);
  }

  navlib.Shutdown();
  elegoo6dof::UnityBridge::Get().Shutdown();

  if (stopEvent) CloseHandle(stopEvent);
  if (selfTestEvent) CloseHandle(selfTestEvent);
  if (mutex) {
    ReleaseMutex(mutex);
    CloseHandle(mutex);
  }
  LOG_INF("elegooscan_6dof unloaded cleanly");
  elegoo6dof::Logger::Get().Close();
  FreeLibraryAndExitThread(g_module, 0);
  return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_module = module;
    DisableThreadLibraryCalls(module);
    HANDLE thread = CreateThread(nullptr, 0, WorkerThread, nullptr, 0, nullptr);
    if (thread) {
      CloseHandle(thread);
    }
    g_dllMainReturned.store(true, std::memory_order_release);
  } else if (reason == DLL_PROCESS_DETACH) {
    g_stop.store(true, std::memory_order_release);
  }
  return TRUE;
}
