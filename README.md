# ElegooScan Native 6-DoF SpaceMouse Bridge

Native 3Dconnexion 3DxWare NavLib (`TDxNavLib.dll`) injector for **ElegooScan** (`C:\Program Files\ElegooScan\ElegooScan.exe`), enabling true **simultaneous 6-DoF navigation** (orbit yaw/pitch/roll + camera-relative pan X/Y + zoom) directly on ElegooScan's Unity IL2CPP camera without mouse emulation.

---

## Features

- **True simultaneous 6-DoF**: Combine orbit (yaw/pitch/roll), camera-relative pan (left/right/up/down), and zoom in a single fluid motion.
- **Native 3DxWare NavLib integration**: Loads `TDxNavLib.dll` at runtime with profile `"ElegooScan"`, so 3Dconnexion Properties (axis speeds, inversions, Horizon Lock, dominant mode, Fit button) work natively.
- **Self-healing Unity IL2CPP integration**: Resolves `CameraControllerBase`, `UnityEngine.Camera`, `UnityEngine.Transform`, methods, and field offsets dynamically via `GameAssembly.dll`'s IL2CPP reflection C API — zero hardcoded struct offsets.
- **Single-click launcher**: `elegooscan_6dof.exe` automatically attaches if ElegooScan is already running, or launches and injects at startup if not.
- **Clean unload**: Unload the DLL at any time without closing ElegooScan (`elegooscan_6dof.exe --unload`).
- **Zero external runtime DLLs**: Statically linked MinGW-w64 x64 binaries importing only `KERNEL32.dll`, `msvcrt.dll`, and `USER32.dll`.

---

## Requirements

- Windows 10/11 (x64)
- **ElegooScan** installed at `C:\Program Files\ElegooScan\ElegooScan.exe` (configurable)
- **3Dconnexion 3DxWare** driver installed (provides `TDxNavLib.dll` at runtime)

---

## Quick Start

Extract the release zip (`elegooscan_6dof.exe`, `elegooscan_6dof.dll`, `elegooscan_6dof.ini`) to a folder, then run:

```powershell
# Auto mode: attaches if ElegooScan is running, otherwise launches it with the bridge injected
.\elegooscan_6dof.exe
```

### CLI Options

```powershell
.\elegooscan_6dof.exe                                   # Attach if running, else launch
.\elegooscan_6dof.exe --launch [--exe <path>]           # Launch suspended, inject, resume
.\elegooscan_6dof.exe --attach [pid|name]               # Attach to a running ElegooScan
.\elegooscan_6dof.exe --status [pid|name]               # Check whether DLL is loaded (exit 0/3)
.\elegooscan_6dof.exe --selftest [pid|name]             # Run live simultaneous 6-DoF self-test
.\elegooscan_6dof.exe --unload [pid|name]               # Unload cleanly without closing ElegooScan
```

### Runtime Configuration (`elegooscan_6dof.ini`)

Place `elegooscan_6dof.ini` next to `elegooscan_6dof.exe` / `elegooscan_6dof.dll`:

```ini
[elegooscan_6dof]
enabled=1
allow_roll=1
selftest=0
log_level=info
profile=ElegooScan
exe_path=C:\Program Files\ElegooScan\ElegooScan.exe
```

#### Configuring the ElegooScan Executable Path

If ElegooScan is installed in a non-default location, configure the path using any of these options (in priority order, highest first):

1. **CLI flag**: `.\elegooscan_6dof.exe --exe "D:\Apps\ElegooScan\ElegooScan.exe"`
2. **Environment variable**: `$env:ELEGOOSCAN_EXE = "D:\Apps\ElegooScan\ElegooScan.exe"`
3. **Config file (`elegooscan_6dof.ini`)**: set `exe_path=D:\Apps\ElegooScan\ElegooScan.exe` under `[elegooscan_6dof]`
4. **Default**: `C:\Program Files\ElegooScan\ElegooScan.exe`

Runtime logs are written to `elegooscan_6dof.log` next to the DLL.

---

## Building Locally (Podman Container)

The build runs entirely inside a Debian `bookworm-slim` MinGW-w64 container with **no proprietary 3DxWare SDK required at build time** (`TDxNavLib.dll` is loaded dynamically at runtime from the installed 3Dconnexion driver).

```powershell
cd E:\temp\spacemouse\elegooscan-6dof
.\scripts\build.ps1
```

---

## CI/CD, Supply-Chain Security & Releases

- **DepsGuard (`arnica/depsguard`)**: [ci.yml](.github/workflows/ci.yml) and [release.yml](.github/workflows/release.yml) run `depsguard scan` on every build and release.
- **Pinned GitHub Actions**: Every `uses:` reference is pinned to an immutable 40-character commit SHA and enforced in CI.
- **Dependabot with Cooldown**: [.github/dependabot.yml](.github/dependabot.yml) monitors `github-actions` and `docker` with a 7-day release cooldown.
- **Semantic Versioning**: Tracked in [VERSION](VERSION) starting at `0.0.1`; push a `v*.*.*` tag or run `workflow_dispatch` on the Release workflow.
