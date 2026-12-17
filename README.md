# ElegooScan 6-DoF SpaceMouse Bridge

Native 3Dconnexion 3DxWare (`TDxNavLib.dll`) injector for **ElegooScan**, adding true simultaneous 6-DoF navigation (orbit, camera-relative pan, and zoom) directly on ElegooScan's Unity IL2CPP camera without mouse emulation.

## Requirements

- Windows 10/11 (x64)
- **ElegooScan** installed
- **3Dconnexion 3DxWare** driver installed (`TDxNavLib.dll`)

## Quick Start

Extract the release zip and run `elegooscan_6dof.exe` — it attaches if ElegooScan is already running, or launches and injects it if not.

```powershell
.\elegooscan_6dof.exe                         # Attach if running, else launch
.\elegooscan_6dof.exe --launch [--exe <path>] # Launch suspended, inject, resume
.\elegooscan_6dof.exe --attach [pid|name]     # Attach to a running instance
.\elegooscan_6dof.exe --status [pid|name]     # Check if DLL is loaded
.\elegooscan_6dof.exe --selftest [pid|name]   # Run live 6-DoF self-test
.\elegooscan_6dof.exe --unload [pid|name]     # Unload cleanly without closing app
```

## Configuration

Place `elegooscan_6dof.ini` next to the executable — see [config/elegooscan_6dof.ini](config/elegooscan_6dof.ini) for an example.

To override the ElegooScan executable path (in priority order):
1. `--exe "<path>"`
2. `ELEGOOSCAN_EXE` environment variable
3. `exe_path` in `elegooscan_6dof.ini`
4. Default: `C:\Program Files\ElegooScan\ElegooScan.exe`

Logs are written to `elegooscan_6dof.log` next to the DLL.

## Building Locally

Requires **Podman** (or Docker); no 3DxWare SDK is needed at build time.

```powershell
.\scripts\build.ps1
```
