# Building xbased

xbased builds with clang and CMake on Windows (MSYS2) and Linux. The third-party
sources are fetched at pinned versions by `tools/fetch_deps.sh` into a `deps`
folder beside the repository:

```
<work>/
  xbased/      this repository
  deps/        third-party sources (tools/fetch_deps.sh)
  build/       build trees
```

The shader presets (the CRT filter's and the video signal's, `shaders/`) run
through librashader, a library loaded at run time from beside the executable;
the build copies it there from `deps/librashader`. On Windows
`tools/fetch_deps.sh` downloads its release's DLL. No Linux build of it is
published: `tools/fetch_deps.sh` builds it from source when Rust's `cargo` is
installed (https://rustup.rs), and without it the build simply has no presets.

The executable is built from the `xbased` target and named `xbased`.

## Windows (x64)

1. Install [MSYS2](https://www.msys2.org/) and open the **MSYS2 CLANG64** shell.
2. Install the toolchain:

   ```bash
   pacman -S --needed git mingw-w64-clang-x86_64-clang mingw-w64-clang-x86_64-lld \
     mingw-w64-clang-x86_64-cmake mingw-w64-clang-x86_64-ninja mingw-w64-clang-x86_64-python
   ```

3. Get the source, fetch the dependencies and build:

   ```bash
   git clone https://github.com/crazyriddler/xbased
   cd xbased
   tools/fetch_deps.sh
   cmake -S native -B ../build/win -G Ninja -DCMAKE_BUILD_TYPE=Release \
     -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
   cmake --build ../build/win --target xbased
   ```

`../build/win/xbased.exe` runs from the build folder (its fonts and mods are copied
beside it). It imports only system DLLs, so it runs on any Windows 10/11 x64 with a
Vulkan 1.1 driver.

To make the release folder and zip in `../dist` (PowerShell):

```powershell
tools\release\package_windows.ps1
```

## Linux (x86-64)

Ubuntu/Debian packages (other distributions: the same libraries' development packages):

```bash
sudo apt install git clang lld cmake ninja-build pkg-config python3 zlib1g-dev \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxfixes-dev \
  libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev libdecor-0-dev \
  libdrm-dev libgbm-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev \
  libdbus-1-dev libibus-1.0-dev
```

Then:

```bash
git clone https://github.com/crazyriddler/xbased
cd xbased
tools/fetch_deps.sh
cmake -S native -B ../build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build ../build/linux --target xbased
```

`../build/linux/xbased` runs from the build folder. Settings, saves and states go to
`~/.local/share/xbased` (or beside the executable when a `portable.txt` is there).
SDL3 is linked statically; at run time the system needs glibc 2.35 or newer and a
Vulkan driver (Mesa or the GPU vendor's).

To make the AppImage in `../dist`:

```bash
tools/release/package_linux.sh ../build/linux
```

The release AppImage is built on Ubuntu 22.04, so it runs on that and newer
distributions.

## Options

| CMake option | Default | Meaning |
| --- | --- | --- |
| `NC_DEPS` | `../deps` | where the third-party sources are |
| `XBASED_LTO` | `ON` | ThinLTO in Release builds |
| `XBASED_DEVCTL` | `OFF` | Windows: the development tools' control of a run (never in a release) |
| `XBASED_DIAG` | `OFF` | the run's statistics and traces, for investigating a game (never in a release) |
| `XBASED_CPU_DIAG` | `OFF` | the translator's diagnostics (never in a release) |
