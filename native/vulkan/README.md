# Powered Up Vulkan preview for Windows

This is the standalone, no-save PC version. The regular PoweredMaverick launcher still uses Direct3D for Powered Up. The Vulkan preview uses the same prepared development inputs as the adjacent PoweredUpNative project.

## Build and play

Use Python 3.11 or later on Windows x64 with Visual Studio Build Tools, a Vulkan driver, and the Vulkan SDK (VULKAN_SDK). The game build needs the sibling PoweredUpNative checkout, including its native.py, intro.pad, window-route.cmd, local/fast source and objects, local/extended-live.rsp, local/switch-full generated mixer, and prepared profile headers. Generated game code, binaries, ISOs and local logs stay outside this repository.

From this directory run the following commands.

    python pc_vulkan.py --build
    python pc_vulkan.py

PlayVulkan.cmd forces 3×. F3 toggles FPS and F4 cycles the internal resolution. Movies and menu frames without models remain native. The CPU maintains native color and depth while Vulkan draws the scaled scene. A single background presentation task waits for the GPU and blits through GDI. A missing loader or device falls back to software. Check vulkan.log inside the run folder.

## Check the New Style intro

    python pc_vulkan.py --verify
    python pc_vulkan.py --compare
    python pc_vulkan.py --replay
    python pc_vulkan.py --summary

The comparison command uses Pillow. Verification draws additional software references. Use separate timed replays and leave the window unminimized. Results go to PoweredUpNative/local/pc-vulkan. Measurements count completed window blits and include live sound.

Across polls 3361–4320 the GTX 1650 test machine averaged 57.37 and 57.99 FPS at 1440 × 816, up from 14.51 FPS in the earlier software run. Both Vulkan runs showed 960 frames and zero GPU fallbacks. All 12 sampled native frames matched the CPU reference. At the two HD checkpoints RGB channels differed by at most 3 levels out of 255. This is a scene-specific measurement. Performance varies with host load.
