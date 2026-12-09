# Nintendo Switch Port Architecture

This branch (`switch-port-rewrite`) is a clean, lean reimplementation of the Nintendo Switch homebrew port built on `upstream/main` (`v2.0.2`).

## Design Overview

- **Graphics (`switch-nvk` + Plume + RT64):**
  - Statically linked Mesa 25.0.7 NVK Vulkan driver (`libvulkan.a`) with zero-copy block-linear `NWindow` scanout (`NvKind_Generic_16BX2`).
  - Zero-copy swapchains disable Mesa's `WSI_SWAPCHAIN_BUFFER_BLIT` and release unused CPU blit buffers so `vkQueuePresentKHR` submits zero blit work.
  - `drm_shim.c` uses bounded async GPU pipelining (4 in-flight submits), hardware FIFO dependency elision on the same channel, blocking `nvFenceWait` outside `g_dev.lock`, explicit GM20B cache maintenance (`SET_REFERENCE` + L2/TIC/TSC flushes), and native channel fault detection.
  - Plume runs without `queue->mutex` contention during `waitForCommandFence()`, clamps negative GM20B scissor/clear rects, cleans/flushes CPU caches on upload buffer unmap, and persists `VkPipelineCache` to SD card.
  - RT64 keeps framebuffers on the GPU by default (`renderToRAM = false`), uses a single-submit direct `UploadBuffer -> Texture2D` CPU TMEM decoder in `TextureCache`, overlaps `State::fullSync` staging uploads asynchronously, skips redundant swapchain clears/timestamp queries, uses 8 MiB pthread stacks and condition-variable queue barriers, persists raster shader descriptions, and uses Horizon `ApmCpuBoostMode_FastLoad` during shader warmup.
- **Audio (`switch/switch_audio.cpp`):**
  - Direct libnx `audren`/`audrv` 48 kHz stereo `int16` backend (3×512-frame hardware wavebuf ring) with single-pass resampling and smooth backlog catch-up. Eliminates `SDL_AudioCVT`, private SDL ABI overrides, and `-Wl,--allow-multiple-definition`.
- **Runtime & UI (`N64ModernRuntime` + `RecompFrontend`):**
  - 64 MiB eager RDRAM allocation (down from 512 MiB), real Horizon thread priorities via `svcSetThreadPriority`, 4 ms main loop cadence, joinable timer thread, vectorized PI/RSP DMA, and Horizon-safe atomic `.temp`/`.bak` save replacement.
  - `LiveRecomp`/`sljit` disabled on Switch (eliminates `sys/mman.h` shims).
  - Single-sampled RmlUi UI pass with opt-in **Show FPS** toggle in Graphics settings (off by default so gameplay skips RmlUi completely).
  - Proper Nintendo A↔B / X↔Y face-button mapping and Horizon applet exit-message draining.

## Usage

1. Build `switch-nvk` once: `./scripts/build-switch-nvk.sh`
2. Build NRO & SD ZIP: `./scripts/switch-build.sh`
3. Copy `build/switch/full/sdcard/switch/snowboardkids2-recompiled/` (or extract `snowboardkids2-switch.zip`) to your SD card, place your `snowboardkids2.z64` inside that folder, and launch via Homebrew Menu **title takeover**.
