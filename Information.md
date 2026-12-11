# Look At My CPS (was "Auto Clicker Mod") - Information

Last updated: 2026-12-11. Levi Launcher native mod for Minecraft Bedrock Android 1.26.66.1 (libminecraftpe build-id e96ddd68541814923c35460f8b99f27a66c51232, re-checked 2026-12-11 against the user's uploaded .so: same build).

## What the user asked for (in order)
1. (2026-12-10) Auto-click mod: trigger key (default Left Alt) + spammed button (e.g. right click); CPS 1-100 set by the user; everything in the Levi Mod menu (no custom UI); two modes for the spammed button: Click mode (normal click) and Hold click mode (press, hold, release, press again; meant for breaking blocks while holding). User confirmed on 2026-12-11 that it works.
2. (2026-12-11) Add "Fast mine mode": separate from the auto clicker; when it is on the auto clicker is off. User's observation: when mining a block, holding left click and releasing before the block is broken is somehow faster than just holding, and it works on almost every Bedrock server.
3. (2026-12-11) Rename the mod to "look at my cps". Logo: just the text "CPS" with the Claude logo in the background (icon.png in the repo root, 512x512, generated; see icon note in Detail.md).

## Naming (current)
- Display name: Look At My CPS. MOD_ID look_at_my_cps. Library LookAtMyCPS (libLookAtMyCPS.so). Version 1.1.0. Menu module id look_at_my_cps.main.
- Internal C++ names and source file names are unchanged on purpose (namespace autoclick, class AutoClickerMod, AutoClickerMod.cpp/.h, InputInject.cpp/.h) so the user only re-uploads files, no renames on the phone.
- The MOD_ID changed, so settings of the old "Auto Clicker" mod do not carry over, and the OLD mod must be removed/disabled in Levi Launcher (two copies would hook the same function).

## How the user builds (phone, GitHub Actions) - see Information Dump "GitHub Actions and phone workflow"
Flat repo, no folders (except .github/workflows/build.yml). Same-name upload replaces the file. Repo files: main.cpp, Config.h, Config.cpp, config_generator.cpp, AutoClickerMod.h, AutoClickerMod.cpp, InputInject.h, InputInject.cpp, CMakeLists.txt, manifest.json.in, icon.png, .github/workflows/build.yml.
Files changed for the 2026-12-11 update (user must re-upload): AutoClickerMod.cpp, InputInject.cpp, InputInject.h, Config.h, CMakeLists.txt, plus NEW icon.png. Unchanged: AutoClickerMod.h, Config.cpp, main.cpp, manifest.json.in, config_generator.cpp, build.yml (its file copy uses a *.levipack glob so the new name works; only the artifact label may still say the old name).
Output appears in repo -> Actions -> latest run -> Artifacts.

## Drive layout
Project Data/ holds every source file listed above (+ build.yml, which belongs at .github/workflows/build.yml in the repo). Detail.md has findings, tests, risks.
