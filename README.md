<div align="center">

# LanterniOS

**Green Lantern: Rise of the Manhunters for Xbox 360, recompiled to native ARM64 and rendered with Metal on an iPhone.**

![Platform](https://img.shields.io/badge/platform-iOS%2026-black)
![CPU](https://img.shields.io/badge/CPU-native%20ARM64-blue)
![Graphics](https://img.shields.io/badge/graphics-direct%20Metal-orange)
![Frame rate](https://img.shields.io/badge/iPhone%20Duo-30%20FPS-brightgreen)
![Status](https://img.shields.io/badge/status-experimental-yellow)

</div>

This is an experimental static recompilation of the Xbox 360 release of Green Lantern: Rise of the Manhunters (Double Helix Games, 2011), built with [ReXGlue](https://github.com/rexglue/rexglue-sdk). The game's PowerPC code is translated to C++ ahead of time and compiled for the phone, so no CPU is emulated at run time. Graphics go straight to Metal through the [XeniOS](https://github.com/xenios-jp/XeniOS) renderer. On an iPhone Duo the opening of the story plays at the game's 30 FPS cap.

This repository holds only the build recipe, the iOS app shell, the Metal driver glue and the runtime patches. It contains no game code or assets. You need your own disc image and your own iOS signing.

## Contents

- [Status](#status)
- [How it works](#how-it-works)
- [What you need](#what-you-need)
- [Build](#build)
- [Install and run](#install-and-run)
- [Controls, HUD and settings](#controls-hud-and-settings)
- [Performance](#performance)
- [Technical notes](#technical-notes)
- [Repository layout](#repository-layout)
- [License](#license)

## Status

| Area | State |
| --- | --- |
| Boot, title screen, menus | Working on macOS and on an iPhone Duo |
| Story | The first minutes of a new game on the iPhone Duo, with no crash. On macOS, all ten levels were opened with a test command and played for 20 to 60 seconds at a time by a script; no level was played from start to finish |
| Combat and flight | Ring constructs, melee and the flight levels work on macOS |
| Saves | The game saves by itself. **Continue** resumes after a relaunch on macOS |
| Leaving the app | The game pauses when the app leaves the foreground and goes on when it returns, see [Leaving and returning to the app](#leaving-and-returning-to-the-app) |
| Frame rate | 30.0 FPS, the game's cap, in all 22 gameplay windows on the iPhone Duo; see [Performance](#performance) |
| Second player | The game offers it; not tried |
| Shaders | Compiled before first use, and every stored pipeline built behind a progress screen at launch, see [Shader compilation](#shader-compilation) |

### Known issues

- A shader the bundled store does not hold is compiled the first time it is drawn, which pauses that frame. Each one pauses only once on a device.
- About 6% of the pictures on the iPhone Duo stayed up for longer than 50 ms, with a longest of 52 to 55 ms in most windows, although the average holds at 30.0 FPS. The cause has not been diagnosed.
- The touch layout is the generic one shared by these ports and has not been tuned for this game.

## How it works

```mermaid
flowchart LR
    A[default.xex<br/>PowerPC] -->|ReXGlue codegen| B[110 C++ files]
    B -->|clang, ARM64| C[Native game code]
    C --> D[ReXGlue runtime<br/>kernel, XAM, files, audio, input]
    C --> E[Xenos GPU emulation]
    E -->|direct Metal driver| F[iPhone GPU]
```

| Layer | Approach |
| --- | --- |
| CPU | Recompiled ahead of time to native ARM64. Nothing is interpreted or JIT-compiled. |
| GPU | Emulated. Xbox 360 graphics commands and shaders are translated straight to Metal by the bundled driver. |
| System | Reimplemented. ReXGlue provides the Xbox kernel, XAM, file system, audio and input. |

### Direct Metal driver

The app renders straight to Metal, without Vulkan or MoltenVK, using the XeniOS renderer packaged as a ReXGlue graphics driver in [metal-driver](metal-driver). It is the driver from [RivalsiOS](https://github.com/ibuhs/RivalsiOS) and [CODMW3iOS](https://github.com/ibuhs/CODMW3iOS), with two additions: it can build every stored pipeline before the game starts, and it can stop all GPU work while the app is away. The driver needs iOS 26.

When the driver is bundled the app uses it. Without it, or with `GREENLANTERN_GPU=vulkan` in the environment, the app falls back to ReXGlue's Vulkan driver on MoltenVK. That path has not been tested with this game.

## What you need

- An Apple Silicon Mac with Xcode, CMake, Ninja and Python 3.9 or later
- The [ReXGlue 0.13.1](https://github.com/rexglue/rexglue-sdk/releases/tag/v0.13.1) macOS ARM64 SDK
- The [MoltenVK 1.4.2](https://github.com/KhronosGroup/MoltenVK/releases/expanded_assets/v1.4.2) iOS release, which the runtime links
- A [XeniOS](https://github.com/xenios-jp/XeniOS) checkout built for iOS, for the Metal driver
- Your own Green Lantern disc image in the revision below
- An iOS development signing identity, or another way to sideload

### Verified disc revision

| Field | Value |
| --- | --- |
| Release | Green Lantern: Rise of the Manhunters, USA |
| Title ID | `575207E9` |
| Media ID | `20E053E5` |
| Executable version | `0.0.0.5` |
| Executable | `default.xex` |

[disc-manifest.json](disc-manifest.json) pins the hash of `default.xex`. `stage.py` refuses any other revision.

## Build

All commands run from the repository root. Everything generated lands in `local/`, which git ignores. Keep it private: it holds the original executable, the generated C++, the compiled game code and any recorded shaders.

### 1. Translate the game code

```sh
rexglue_sdk='/path/to/extracted/rexglue-sdk'
python3 stage.py '/path/to/Green Lantern.iso'
cd local && "$rexglue_sdk/bin/rexglue" codegen greenlantern_manifest.toml && cd ..
```

`stage.py` verifies the disc revision and the executable's hash, then stages it. Code generation writes 110 C++ files.

### 2. Build the iOS runtime

The released ReXGlue 0.13.1 libraries target macOS, so the runtime is built from source with the [runtime patches](runtime-patches) applied. Set `moltenvk_ios` to the full path of `static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a` in the MoltenVK package.

```sh
git clone --branch v0.13.1 --recurse-submodules \
  https://github.com/rexglue/rexglue-sdk.git local/rexglue-source
for patch in runtime-patches/*.patch; do
  git -C local/rexglue-source apply "$PWD/$patch" || break
done
moltenvk_ios='/path/to/ios-arm64/libMoltenVK.a'
ios_sdk=$(xcrun --sdk iphoneos --show-sdk-path)
cmake -S local/rexglue-source -B local/rexglue-source/out/build/ios-arm64 -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_MACOSX_BUNDLE=OFF \
  -DCMAKE_BUILD_TYPE=Release -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF \
  -DIconv_IS_BUILT_IN=OFF -DIconv_LIBRARY="$ios_sdk/usr/lib/libiconv.tbd" \
  -DREXGLUE_IOS_MOLTENVK_LIBRARY="$moltenvk_ios"
cmake --build local/rexglue-source/out/build/ios-arm64 --parallel 8 --target \
  rexapp rexxam rexxbdm rexfilesystem rexapu rexhid rexui rexgpu-xenos-vulkan \
  rexapu-sdl3 rexhid-sdl3 rexui-sdl3
```

The app expects the finished `.dylib` files in `local/rexglue-source/out/ios-arm64`.

### 3. Build the Metal driver

The driver compiles the XeniOS graphics sources unmodified against the stand-in headers in [metal-driver/shim](metal-driver/shim) and links XeniOS's own static libraries. Build XeniOS for iOS first, following its instructions, with Ninja in Release mode. This project was built against XeniOS commit `0761cac`.

```sh
XENIOS_SOURCE='/path/to/XeniOS' \
XENIOS_BUILD='/path/to/XeniOS/ios-release-build' \
REXGLUE_SDK="$rexglue_sdk" \
  metal-driver/build-ios.sh
```

The result is `local/xenios-gpu/ios/librexgpu-xenos-metal.dylib`.

### 4. Build the app

```sh
cmake -S ios-app -B local/build-ios -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=18.0 \
  -DCMAKE_BUILD_TYPE=Release -DREXGLUE_RECOMP_OPTIMIZATION=O1 \
  -DREXGLUE_SDK="$rexglue_sdk" -DREXGLUE_IOS_SOURCE="$PWD/local/rexglue-source" \
  -DGREENLANTERN_METAL_DRIVER="$PWD/local/xenios-gpu/ios/librexgpu-xenos-metal.dylib"
cmake --build local/build-ios --parallel 8
```

**Shader store.** Any `*.xsh` and `*.xpso` files in `local/shader-store` are copied into the app, and the app adds them to its shader cache at launch, see [Shader compilation](#shader-compilation). The folder is optional. Its files hold the game's own shader code, so they stay private like the rest of `local/`.

### Windowed macOS build for testing

`stage.py` also copies [mac-app](mac-app), [game_fixes.cpp](game_fixes.cpp) and [renderer_options.h](renderer_options.h) into `local/`, which makes `local/` a buildable source tree for the same translated code. It is the quickest way to check a change before touching a phone. For Metal on the Mac, build XeniOS for macOS, run `metal-driver/build-mac.sh` with the same variables as above, and copy `local/xenios-gpu/librexgpu-xenos-metal.dylib` next to the executable. The SDK's build step does not copy it.

```sh
cmake -S local -B local/build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DREXGLUE_RECOMP_OPTIMIZATION=O1 \
  -Drexglue_DIR="$rexglue_sdk/lib/cmake/rexglue"
cmake --build local/build-mac --parallel 10
local/build-mac/greenlantern --app.root="$PWD/local/mac-run" \
  --title.game_root='/path/to/Green Lantern.iso' \
  --gpu.driver=metal --apu.mute=true --ui.fullscreen=false \
  --hid.shared_pads=true --kernel.headless=true \
  --runtime.title_memory_mb=0
```

**Scripted gamepad.** With `GREENLANTERN_INPUT=/path/to/input.txt` in the environment, the macOS build attaches a virtual gamepad and plays that file whenever it appears, then deletes it: one command per line, such as `a 0.1`, `stick-up+a 0.2`, `hold lt` and `release lt` or `wait 2` ([mac-app/input_script.cpp](mac-app/input_script.cpp)). It drives the game without keyboard focus. `shot /path/to/picture.png` saves the game's current picture, and `pause 5` stops the renderer for five seconds, as the iOS app does when it leaves the foreground. `cmd level 4 2`, given before **Continue**, opens the second checkpoint of the fourth level instead, and `cmd god` switches damage off ([mac-app/test_commands.cpp](mac-app/test_commands.cpp)). The gamepad and these commands exist in the macOS build only.

## Install and run

1. Sign `local/build-ios/greenlantern.app` with your development identity, or sideload it. The bundle ID is `org.greenlanternrecomp.ios`. The bundle contains compiled game code, so keep it with your private build outputs.
2. Copy the verified disc image to `Documents/Green Lantern.iso` inside the app's container.
3. Launch **Green Lantern** from the home screen. The first launch builds the stored shaders behind a **Preparing shaders** screen.

Xbox Live features are not available.

**Icon.** To use your own icon, place an asset catalog with an `AppIcon.appiconset` at `local/AppIcon.xcassets` before configuring, or pass `-DGREENLANTERN_APP_ICON_ASSETS=/path/to/AppIcon.xcassets`.

**Memory.** The [entitlements file](ios-app/App.entitlements) requests the [Increased Memory Limit](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.developer.kernel.increased-memory-limit) entitlement. The test builds were signed with a wildcard development profile that does not grant it, and the game ran without it.

**System dialogs.** The app runs the runtime with `--kernel.headless=true`, so Xbox system dialogs (keyboard, message boxes) return their default answer instead of waiting on a window that touch and gamepad input cannot reach.

## Controls, HUD and settings

**Touch controls.** The landscape overlay provides two analog sticks, a D-pad, ABXY, both bumpers and triggers, stick clicks, View and Menu. Tap **Layout** to drag individual controls, then **Done** to play. Positions are saved, and **Reset** restores the default layout. A connected controller hides the touch controls.

**Fit and Fill.** The switch keeps the original aspect ratio (**Fit**) or stretches the image to the full display (**Fill**).

**Performance HUD.** The panel shows FPS, the app's CPU share, GPU use, memory footprint and the iOS [thermal state](https://developer.apple.com/documentation/foundation/processinfo/thermalstate-swift.enum). The gear button opens the settings panel, where the HUD can be turned off. The FPS figure covers half a second, so a single long frame shows as a brief drop to a few FPS.

**Recorded Shaders.** The settings panel shows how many shaders and pipelines the phone has recorded. **Share** sends a copy through the iOS share sheet (AirDrop, Messages, Mail, Files). **Import** takes store files someone else shared and adds what is new the next time the game starts, behind the **Preparing shaders** screen. Files recorded for another game or by another version of the app are refused.

**Background shader compilation.** This switch in the settings panel decides what happens to a shader the bundled store does not hold. Off, the default, compiles it before its first draw, which pauses that frame. On compiles it in the background, which can reduce pauses in new areas, though some draws still wait and effects can briefly be missing or look wrong. It takes effect after the game is fully closed and opened again. The stored shaders are built at launch either way.

## Performance

Measured on an iPhone Duo with the direct Metal driver, on 2026-12-12. The driver writes one line to `Documents/logs` for every 300 frames the game presents, a 10-second window at 30 FPS, with the frame rate, the longest frame, the share of time the GPU was busy, the busiest threads and the phone's thermal state. The figures below come from those lines, for the first launch after installing: the menus, then 3.7 minutes of a new game.

| Gameplay | |
| --- | --- |
| Windows | 22 (3.7 minutes) |
| Mean frame rate | 30.0 FPS |
| Slowest window | 30.0 FPS |
| Longest frame | 68 ms |
| Frames over 50 ms | 406 of 6,600 |
| GPU busy | 28–68% |
| Busiest thread | Main thread, at most 24% of a core |
| Whole app | 0.8 to 1.0 cores |
| Thermal state | 1 (fair) |

The session met no shader that the bundled store did not hold. The iPhone ran it with ReXGlue's default memory limit, which the app has since lifted, see [Title memory](#title-memory).

On a Mac, a 25-minute tour through all ten levels held 29.9 FPS or above in 159 of 163 windows, with the GPU at most 29% busy. The slowest window was 27.9 FPS.

**Launch.** The first launch copied the 412 shaders and 993 pipelines recorded on a Mac into the cache in 5 ms and built them in 6.4 s.

## Technical notes

### Recompilation

ReXGlue 0.13.1 generated 110 C++ files holding 23,130 functions from the verified `default.xex`. The [manifest](greenlantern_manifest.toml) names the C runtime's `setjmp` and `longjmp`, found by the registers they save and restore. No function had to be added by hand.

The local [registration template](templates/codegen/register_cpp.inja) walks the existing function mapping table instead of emitting one call per function, which keeps that unit quick to compile.

### Waits without a pause

Three of the game's waits ask again and again until something is ready. The pauses between the questions translate to next to nothing, so the waiting threads would spin. [game_fixes.cpp](game_fixes.cpp) adds short sleeps:

- **Waiting for the GPU.** The wait check of the Xbox Direct3D library (`sub_8259FC30`) yields during the first millisecond of a wait and sleeps 0.1 ms per check after that.
- **Waiting for the display.** The frame limiter and the occlusion-query wait give up their turn with a bare yield (`sub_82375480`), which returns at once here. With a 0.1 ms sleep the main thread went from 74–89% of a core to 4–10% in the menus on macOS.
- **The movie player's thread.** It sleeps 0.25 ms after a pass that found nothing to do, and went from 88–94% of a core to 6%.

### Sound requests at an even pace

The game's sound engine, FMOD, mixes into a short ring of blocks and looks at the play position to see which blocks are free. An audio device that takes many samples at once makes several requests back to back. The position then moves a whole turn between two looks, the mixer sees no movement, and every sound runs too slowly: spoken lines took 2 to 15 times as long on macOS, and the first gate scene waited for them without end. A hook on the render callback (`sub_825E5438`) spaces the requests 5 ms apart. `GREENLANTERN_AUDIO_PACING=0` in the environment turns it off.

### A sound file that stayed busy

Restarting the sixth level once ended in a black screen for good. The level change was waiting for a sound bank, and FMOD was waiting for a file whose "busy" bit stayed set with no read pending. FMOD keeps that bit and several others in one word, which its file thread and its reading threads change without a lock, so one can bring back a bit the other has just cleared. That this happened is inferred from the state the game was left in. The [manifest](greenlantern_manifest.toml) replaces all 32 places that change the word with atomic updates, and the hang has not come back.

### Movies one after another

Each movie has an audio client of its own, built at the address of the last one. The Xbox kernel uses the game's memory as the event itself, while ReXGlue keeps an event of its own per address and misses plain writes to it. The second movie therefore found its "stop" event still set, never played its sound, and froze after 35 frames. [game_fixes.cpp](game_fixes.cpp) brings the host's event up to date after the two functions that write one (`sub_825E52A0`, `sub_825E5530`).

### Title memory

ReXGlue limits a title to 480 MiB of memory by default. Under that limit the last checkpoint of the first level ran out of memory while it loaded and stayed on the loading screen, every time. With `--runtime.title_memory_mb=0` it loads. The app sets that option, and the macOS command above passes it.

### Leaving and returning to the app

iOS refuses GPU work from an app that is not in the foreground, and a game then waits without end for what was lost. The [driver](metal-driver/metal_driver.mm) has a call, `RexMetalSetPaused`, that finishes the submitted work, holds the thread that executes the game's graphics commands and stops presenting. [guest_hooks.mm](ios-app/guest_hooks.mm) makes it when the app leaves the foreground and lets the renderer go on when the app is active again. On the iPhone Duo the game returned to 30.0 FPS after 162 seconds in the background.

### Processor use in the log

[cpu_report.h](ios-app/cpu_report.h) adds a `CPU:` line to the log every 10 seconds: how many cores were busy, the share of that time on fast cores, the clocks, and how long threads that were ready to run waited for a core.

### Shader compilation

XeniOS compiles new shaders on background threads by default and meanwhile skips the draw or draws without the pixel shader, which shows as black flashes or wrong colours the first time something appears. With the **Background shader compilation** switch off, as it is by default, the app sets `--async_shader_compilation=false` ([renderer_options.h](renderer_options.h)), so each new shader is compiled before its first draw instead.

The app also sets `--metal_prebuild_stored_pipelines=true`, an option of this project's [driver](metal-driver/metal_driver.mm). At launch the driver builds every pipeline in the stored cache on its compile threads before the game starts, and the app shows a **Preparing shaders** screen with a progress bar. Compilation then returns to the synchronous mode for anything new.

The stored cache grows as the game is played. [shader_store_seed.h](ios-app/shader_store_seed.h) adds the shaders and pipelines bundled in the app to the cache on each launch, keeping what the device recorded itself, and [tools/merge_shader_store.py](tools/merge_shader_store.py) merges recordings from several devices into one store. It takes folders or the files players send from **Recorded Shaders**, recognising each file by its header and the title ID its name starts with. Imports in the app are staged and added at the next launch, because the driver appends to the store files while the game runs. The driver records pipelines per graphics API, so recordings from Vulkan or Direct3D emulators cannot be used.

### Audio

The [iOS audio driver](ios-app/remoteio.mm) feeds a stereo RemoteIO device from a ring buffer kept about 32 ms full. A mixer thread at the user-interactive scheduling class asks ReXGlue for one 256-sample period every 5.33 ms, matching the Xbox audio frame interval, and makes up periods it missed after a late wake-up. The device callback only copies what is there.

### Runtime patches

| Patch | Purpose |
| --- | --- |
| [0001](runtime-patches/0001-darwin-vm-region.patch) | Memory region queries on Darwin |
| [0002](runtime-patches/0002-ios-runtime-build.patch) | Build the runtime libraries for iPhoneOS |
| [0003](runtime-patches/0003-ios-metal-presentation.patch) | Present through the UIKit window's Metal layer |
| [0004](runtime-patches/0004-ios-guest-memory.patch) | Guest memory backing on iOS |
| [0005](runtime-patches/0005-stream-large-disc-images.patch) | Read large disc images in chunks when a whole-file mapping fails |
| [0006](runtime-patches/0006-ios-gpu-timing.patch) | GPU timing for the HUD |
| [0007](runtime-patches/0007-sdl-display-pixel-density.patch) | Selectable output pixel density |
| [0008](runtime-patches/0008-integer-resolve-destinations.patch) | Correct integer-format render-target copies |
| [0009](runtime-patches/0009-readback-size-limit.patch) | `gpu.xenos.readback_resolve_max_kb` |
| [0010](runtime-patches/0010-idle-yield-sleep.patch) | Idle workers sleep instead of spinning |
| [0011](runtime-patches/0011-guest-memory-uploads-at-submission-start.patch) | `gpu.vulkan.upload_guest_memory_at_submission_start` |
| [0012](runtime-patches/0012-pause-gpu-while-inactive.patch) | Stop the Vulkan driver's GPU work while the app is not active |
| [0013](runtime-patches/0013-resolve-to-texture.patch) | `gpu.xenos.resolve_to_texture` |
| [0014](runtime-patches/0014-no-placeholder-pipelines.patch) | No render-thread stalls for shader compilation |
| [0015](runtime-patches/0015-reset-gpu-ring-on-initialization.patch) | Reset both GPU ring positions when a ring is initialized again |
| [0016](runtime-patches/0016-memexport-readback-changed-words.patch) | Copy back only the words a shader export changed |
| [0017](runtime-patches/0017-stream-large-packages.patch) | Read large STFS packages in chunks when a whole-file mapping fails |

The patches are shared with the other ports they were written for. 0008, 0009 and 0011 to 0016 affect the Vulkan fallback driver only. 0017 is for games with large add-on packages, which this one does not use.

## Repository layout

| Path | Contents |
| --- | --- |
| [stage.py](stage.py), [tools/](tools) | Disc verification and staging, shader store merging |
| [greenlantern_manifest.toml](greenlantern_manifest.toml), [disc-manifest.json](disc-manifest.json) | Recompilation manifest and pinned disc hash |
| [game_fixes.cpp](game_fixes.cpp) | The wait, sound and movie fixes, shared by both hosts |
| [renderer_options.h](renderer_options.h) | Renderer options, shared by both hosts |
| [templates/](templates) | Code generation template |
| [ios-cpu/](ios-cpu) | Build of the recompiled executable |
| [ios-app/](ios-app) | App shell: entry point, touch overlay, settings, audio driver, pause while the app is away, processor use report, shader store seeding and sharing |
| [mac-app/](mac-app) | Windowed macOS host for testing, with the scripted gamepad and test commands |
| [metal-driver/](metal-driver) | Direct Metal graphics driver built on the XeniOS renderer |
| [runtime-patches/](runtime-patches) | Patches for the ReXGlue 0.13.1 runtime |
| [third-party/](third-party) | Upstream license notices |
| `local/` | Your private build outputs, ignored by git |

## License

The ReXGlue-derived patches and code generation template retain the [upstream license notice](third-party/ReXGlue-LICENSE). The Metal driver's stand-in headers mirror interfaces from XeniOS and Xenia, whose [license notice](third-party/XeniOS-LICENSE) is included.

Green Lantern and all related names and characters are the property of their respective owners. This project is not affiliated with or endorsed by them, ships none of their code or assets, and requires a disc you own.
