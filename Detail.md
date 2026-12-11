# Look At My CPS - Detail (findings, risks, tests)

Last updated: 2026-12-11. VERIFIED = checked by disassembly/host test/real source. UNVERIFIED = not checked on a device.

## Architecture (VERIFIED, see Information Dump "Injecting mouse and key input")
Hook on exported android_app_swap_input_buffers (game thread). Before calling the original, Injector::onSwap appends fake GameActivity motion/key events to the current input buffer. Mouse buttons are encoded in buttonState (1 left, 2 right, 4 middle); each press/release is an action 11/12 event carrying the bitmask. Layout fingerprint (34 instructions) must match or the hook is skipped. No game offsets are used. The injection itself was confirmed working on the user's device on 2026-12-11.

## Fast mine mode (added 2026-12-11)
- Config: fastMine (bool, default false), fastMineHoldMs (50-1000, default 200), fastMineGapMs (10-300, default 30). Menu labels: "Fast mine mode (turns auto clicker off)", "Fast mine: release after (ms)", "Fast mine: press again after (ms)".
- Behaviour: when on, the normal trigger (Left Alt / keybind / toggle mode) drives ONLY the left button as pulses: press, stay down holdMs, release, stay up gapMs, press... Right/middle/spam-key slots are forced off, and any of them currently down is released. CPS, Hold click mode and the left/right/middle/key toggles are ignored while it is on. Turning it off restores the auto clicker. Switching the mode resets the toggle-mode latch.
- Timing is driven by the game loop (one onSwap per frame), so values quantize to the frame time (host test at 16 ms frames: 200 ms setting -> 208 ms hold, 30 ms gap -> 32 ms). Release and the next press are never emitted in the same frame (the game could merge them). Hold below ~50 ms may fall between 20 Hz game ticks, hence the 50 ms slider minimum.
- Do not hold the physical left button while fast mine runs: the real buttonState (mRealButtons) is OR-ed into injected events, so the game would never see a release. Hold only the trigger key.
- Why it should help (partly VERIFIED from Mojira MCPE-128863, MCPE-152680): Bedrock applies a ~6 tick (~300 ms) mining delay after a block is broken while the destroy button is held, and releasing then pressing again cancels it; single clicks/pulses mine faster than a held button. UNVERIFIED: the exact reason releasing BEFORE the block breaks is faster for the user, whether break progress survives a release, and the best values. Best release time is probably just after the block's break time for the player's tool; too short may stop blocks from breaking, too long wastes time. The user must tune the two sliders on a device.
- Not done: automatic detection of the break moment (would need game offsets, not used by this mod).

## Rename and icon
- Strings changed: module name, module id (look_at_my_cps.main), diagnostic file names (LookAtMyCPS_diagnostic.txt in Download or app data dir), CMake MOD_ID/MOD_NAME/MOD_LIBRARY_NAME/MOD_VERSION.
- icon.png: 512x512, dark background, coral Claude-style spark, white "CPS" text with dark outline (drawn with Python/PIL, DejaVu Sans Bold; the spark is an approximation, not the official asset). CMake copies it into the package when icon.png sits next to CMakeLists.txt; if missing it only warns and builds without an icon. manifest.json.in already had the "icon" field.

## Tests done 2026-12-11 (host only)
- InputInject.cpp compiled with g++ 13 -std=c++20 -fsanitize=address,undefined against a fake android_app. Passed: left-only pulses (17 presses in 4 s at 200/30), no same-frame press+release, no events for other buttons or keys, switch from right-click hold mode releases right then pulses left, deactivation releases, click mode still 40 presses in 2 s at 20 CPS, extreme slider values clamp safely.
- The uploaded libminecraftpe was decoded (nested 7z, 4 layers) and its GNU build-id equals e96ddd68..., so the verified layouts still apply.

## NOT verified
- NDK/Android compile of AutoClickerMod.cpp and Config.h (this session had no network, no cmake and no SDK headers); the edited parts copy patterns that already compiled.
- CMake icon packaging (cmake was not available here; it mirrors the Antimony project's icon logic).
- Runtime behaviour of fast mine on a device or on servers.

## Reconstruction notes (be careful)
The 2026-12-10 session saved only 6 files to Drive. On 2026-12-11 these were rebuilt from the Command Macro template and may differ from the user's repo copies: Config.h (original not in Drive; fields inferred from the code: enabled, cps, holdMode, holdPercent, left, right, middle, spamKey, toggleMode; defaults enabled=true, cps=10, hold off, holdPercent=80, right=true), main.cpp, manifest.json.in, config_generator.cpp, build.yml. If the build fails on one of them, ask the user for the failing log.
