#include "AutoClickerMod.h"

#include <dlfcn.h>
#include <link.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <tuple>
#include <type_traits>

#include <pl/Input.hpp>
#include <pl/ModMenu.hpp>
#include <pl/memory/Hook.hpp>

namespace autoclick {
namespace {

constexpr const char* kModuleId = "look_at_my_cps.main";
constexpr const char* kBuildIdKnown = "e96ddd68541814923c35460f8b99f27a66c51232";  // 1.26.66.1 (layouts verified)

// First 34 instructions of android_app_swap_input_buffers on the verified build. BL words are masked.
// They encode the android_app offsets used by InputInject.cpp, so a match proves the layout.
constexpr std::uint32_t kSwapPrint[34] = {
    0xa9bd7bfd, 0xf9000bf5, 0xa9024ff4, 0x910003fd, 0x91032013, 0xaa0003f4, 0xaa1303e0, 0x95949e67, 0xb980c288,
    0x52800609, 0x9b095109, 0xf940352a, 0xb50000aa, 0x5280060a, 0x9b0a510a, 0xf940414a, 0xb400020a, 0x91018135,
    0x11000509, 0x1100090a, 0x7100013f, 0x1a88b548, 0x121f7908, 0x4b080128, 0xb900c288, 0xaa1303e0, 0x95949e55,
    0xaa1503e0, 0xa9424ff4, 0xf9400bf5, 0xa8c37bfd, 0xd65f03c0, 0xaa1f03f5, 0x17fffff8};
constexpr std::uint32_t kClearMotionMovz = 0x5280dc14;  // movz w20,#0x6e0 (sizeof GameActivityMotionEvent) at clear_motion_events+0x18

using SwapFn = void* (*)(void*);
void* gOrigSwap = nullptr;

std::atomic<int> gDiagLines{0};

double nowMs() {
  using namespace std::chrono;
  static const auto t0 = steady_clock::now();
  return duration<double, std::milli>(steady_clock::now() - t0).count() + 1000.0;
}

template <class T>
std::string asText(const T& v) {
  if constexpr (std::is_convertible_v<const T&, std::string_view>) return std::string(std::string_view(v));
  else return std::to_string(v);
}
bool asBool(const std::string& v) { return v == "true" || v == "1" || v == "True" || v == "on"; }

std::string trim(std::string s) {
  const char* ws = " \t\r\n";
  auto a = s.find_first_not_of(ws);
  if (a == std::string::npos) return {};
  auto b = s.find_last_not_of(ws);
  return s.substr(a, b - a + 1);
}

// Android AKEYCODE from a typed name. 0 = none/unknown.
int parseKey(std::string text) {
  text = trim(std::move(text));
  if (text.empty()) return 0;
  std::string u;
  for (char c : text) u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
  if (u.size() == 1) {
    char c = u[0];
    if (c >= 'A' && c <= 'Z') return 29 + (c - 'A');
    if (c >= '0' && c <= '9') return 7 + (c - '0');
  }
  if (u == "SPACE") return 62;
  if (u == "ENTER") return 66;
  if (u == "TAB") return 61;
  if (u == "ESC" || u == "ESCAPE") return 111;
  if (u == "SHIFT") return 59;
  if (u == "CTRL" || u == "CONTROL") return 113;
  if (u == "ALT") return 57;
  if (u == "BACKSPACE" || u == "DEL") return 67;
  if (u.size() >= 2 && u[0] == 'F') {
    int n = 0;
    for (size_t i = 1; i < u.size(); ++i) { if (!std::isdigit(static_cast<unsigned char>(u[i]))) { n = -1; break; } n = n * 10 + (u[i] - '0'); }
    if (n >= 1 && n <= 12) return 131 + (n - 1);
  }
  bool digits = true;
  for (char c : u) if (!std::isdigit(static_cast<unsigned char>(c))) digits = false;
  if (digits) { int n = std::atoi(u.c_str()); if (n > 0 && n < 400) return n; }
  return 0;
}

struct ModuleInfoLite { bool found = false; std::string path; std::string buildId; };

int phdrCb(dl_phdr_info* info, std::size_t, void* user) {
  auto* out = static_cast<ModuleInfoLite*>(user);
  if (!info->dlpi_name || !std::strstr(info->dlpi_name, "libminecraftpe.so")) return 0;
  out->found = true;
  out->path = info->dlpi_name;
  const auto base = static_cast<std::uintptr_t>(info->dlpi_addr);
  for (int i = 0; i < info->dlpi_phnum; ++i) {
    const auto& ph = info->dlpi_phdr[i];
    if (ph.p_type != PT_NOTE) continue;
    const auto* p = reinterpret_cast<const unsigned char*>(base + ph.p_vaddr);
    const auto* end = p + ph.p_memsz;
    while (p + 12 <= end) {
      std::uint32_t ns = 0, ds = 0, ty = 0;
      std::memcpy(&ns, p, 4); std::memcpy(&ds, p + 4, 4); std::memcpy(&ty, p + 8, 4);
      const unsigned char* name = p + 12;
      const unsigned char* desc = name + ((ns + 3u) & ~3u);
      const unsigned char* next = desc + ((ds + 3u) & ~3u);
      if (next > end) break;
      if (ty == 3 && ns == 4 && std::memcmp(name, "GNU", 4) == 0) {
        static const char* d = "0123456789abcdef";
        for (std::uint32_t k = 0; k < ds; ++k) { out->buildId.push_back(d[desc[k] >> 4]); out->buildId.push_back(d[desc[k] & 15]); }
        return 1;
      }
      p = next;
    }
  }
  return 1;
}

bool verifyLayout(const void* swapFn, const void* clearFn, std::string& why) {
  const auto* w = static_cast<const std::uint32_t*>(swapFn);
  for (int i = 0; i < 34; ++i) {
    const bool isBl = (kSwapPrint[i] & 0xFC000000u) == 0x94000000u;
    const std::uint32_t a = isBl ? (w[i] & 0xFC000000u) : w[i];
    const std::uint32_t b = isBl ? (kSwapPrint[i] & 0xFC000000u) : kSwapPrint[i];
    if (a != b) { why = "android_app_swap_input_buffers differs from the verified build at instruction " + std::to_string(i); return false; }
  }
  if (clearFn) {
    const auto* c = static_cast<const std::uint32_t*>(clearFn);
    if (c[6] != kClearMotionMovz) { why = "android_app_clear_motion_events: event size constant differs"; return false; }
  }
  return true;
}

void* detourSwap(void* app) {
  try { AutoClickerMod::instance().injector().onSwap(app, nowMs()); } catch (...) {}
  auto orig = reinterpret_cast<SwapFn>(gOrigSwap);
  return orig ? orig(app) : nullptr;
}

template <class F>
int callHook(F&& f) {
  if constexpr (std::is_void_v<std::invoke_result_t<F>>) { f(); return 0; }
  else return static_cast<int>(f());
}

}  // namespace

AutoClickerMod& AutoClickerMod::instance() {
  static AutoClickerMod inst;
  return inst;
}

AutoClickerMod::AutoClickerMod() : mSelf(*ll::mod::NativeMod::current()) {}

void AutoClickerMod::log(const std::string& raw) {
  if (gDiagLines.fetch_add(1) > 400) return;
  const std::string line = "[+" + std::to_string(static_cast<long long>(nowMs())) + "ms] " + raw;
  std::error_code ec;
  std::filesystem::create_directories(getSelf().getDataDir(), ec);
  { std::ofstream f(getSelf().getDataDir() / "diagnostic.txt", std::ios::app); if (f) f << line << '\n'; }
  static const char* const kPub[] = {"/storage/emulated/0/Download/LookAtMyCPS_diagnostic.txt",
                                     "/storage/emulated/0/LookAtMyCPS_diagnostic.txt",
                                     "/sdcard/Download/LookAtMyCPS_diagnostic.txt"};
  for (const char* p : kPub) { std::ofstream pf(p, std::ios::app); if (pf) { pf << line << '\n'; break; } }
}

void AutoClickerMod::applyConfig() {
  const auto& c = mCfgFile.value();
  mSettings.enabled = c.enabled;
  mSettings.cps = std::clamp(c.cps, 1, 100);
  mSettings.hold = c.holdMode;
  mSettings.holdPercent = std::clamp(c.holdPercent, 5, 98);
  mSettings.left = c.left;
  mSettings.right = c.right;
  mSettings.middle = c.middle;
  mSettings.keyCode = parseKey(c.spamKey);
  mSettings.fastMine = c.fastMine;
  mSettings.fmHoldMs = std::clamp(c.fastMineHoldMs, 50, 1000);
  mSettings.fmGapMs = std::clamp(c.fastMineGapMs, 10, 300);
  mToggleMode = c.toggleMode;
  recomputeActive();
}

void AutoClickerMod::recomputeActive() {
  const bool down = mAltDown.load() || mBindDown.load();
  mSettings.active = mToggleMode.load() ? mToggled.load() : down;
}

void AutoClickerMod::setSource(int which, bool down) {
  const bool before = mAltDown.load() || mBindDown.load();
  if (which == 0) mAltDown = down; else mBindDown = down;
  const bool after = mAltDown.load() || mBindDown.load();
  if (mToggleMode.load() && after && !before) mToggled = !mToggled.load();
  recomputeActive();
  static std::atomic<int> n{0};
  if (after != before && n.fetch_add(1) < 30) log(std::string("trigger ") + (after ? "down" : "up") + " via " + (which == 0 ? "default Alt" : "keybind") + ", active=" + (mSettings.active.load() ? "1" : "0"));
}

void AutoClickerMod::onKeyCallback(int keyCode, bool down) {
  if (mBindSet.load()) return;  // user bound their own key: ignore default Alt
  if (keyCode == 57 || keyCode == 58) setSource(0, down);  // AKEYCODE_ALT_LEFT / ALT_RIGHT
}

void AutoClickerMod::onKeybind(const std::string& key, bool down) {
  if (key != "triggerKey") return;
  setSource(1, down);
}

void AutoClickerMod::markDirty() {
  const auto now = std::chrono::steady_clock::now();
  if (now - mLastSave > std::chrono::milliseconds(800)) { mCfgFile.save(); mLastSave = now; mDirty = false; }
  else mDirty = true;
}

void AutoClickerMod::onConfigChanged(const std::string& key, const std::string& v) {
  auto& c = mCfgFile.value();
  log("config " + key + "=" + v);
  try {
    if (key == "cps") c.cps = std::clamp(std::stoi(v), 1, 100);
    else if (key == "holdMode") c.holdMode = asBool(v);
    else if (key == "holdPercent") c.holdPercent = std::clamp(std::stoi(v), 5, 98);
    else if (key == "left") c.left = asBool(v);
    else if (key == "right") c.right = asBool(v);
    else if (key == "middle") c.middle = asBool(v);
    else if (key == "spamKey") c.spamKey = trim(v);
    else if (key == "fastMine") { c.fastMine = asBool(v); mToggled = false; }
    else if (key == "fastMineHoldMs") c.fastMineHoldMs = std::clamp(std::stoi(v), 50, 1000);
    else if (key == "fastMineGapMs") c.fastMineGapMs = std::clamp(std::stoi(v), 10, 300);
    else if (key == "toggleMode") { c.toggleMode = asBool(v); mToggled = false; }
    else if (key == "triggerKey") { mBindSet = !trim(v).empty(); return; }
    else return;
  } catch (...) { return; }
  applyConfig();
  markDirty();
}

bool AutoClickerMod::installHook() {
  if (mHookTried) return mHooked;
  mHookTried = true;
  ModuleInfoLite mod;
  dl_iterate_phdr(&phdrCb, &mod);
  if (!mod.found) { log("libminecraftpe.so not loaded - auto clicker cannot work."); return false; }
  log("libminecraftpe build-id " + (mod.buildId.empty() ? std::string("<none>") : mod.buildId) +
      (mod.buildId == kBuildIdKnown ? " (verified build)" : " (NOT the verified build; relying on layout fingerprint)"));

  void* h = dlopen("libminecraftpe.so", RTLD_NOW | RTLD_NOLOAD);
  if (!h) h = dlopen(mod.path.c_str(), RTLD_NOW | RTLD_NOLOAD);
  if (!h) { log(std::string("dlopen(NOLOAD) failed: ") + (dlerror() ? dlerror() : "?")); return false; }
  void* swapFn = dlsym(h, "android_app_swap_input_buffers");
  void* clearFn = dlsym(h, "android_app_clear_motion_events");
  if (!swapFn) { log("android_app_swap_input_buffers not found in libminecraftpe.so"); return false; }
  std::string why;
  if (!verifyLayout(swapFn, clearFn, why)) {
    log("Layout check failed, NOT hooking: " + why + ". This Minecraft build needs the layouts re-checked (see Detail.md).");
    return false;
  }
  const int rc = callHook([&] { return pl::memory::hook(swapFn, reinterpret_cast<void*>(&detourSwap), &gOrigSwap, pl::memory::HookPriority::Normal); });
  if (rc != 0 || !gOrigSwap) { log("pl::memory::hook failed, status " + std::to_string(rc)); return false; }
  mHooked = true;
  log("hooked android_app_swap_input_buffers - ready");
  return true;
}

bool AutoClickerMod::load() {
  auto& self = getSelf();
  log(std::string("---- build ") + __DATE__ + " " + __TIME__ + " ----");
  std::error_code ec;
  std::filesystem::create_directories(self.getConfigDir(), ec);
  const auto path = self.getConfigDir() / "config.json";
  mCfgFile = pl::config::ConfigFile<ModConfig>(ModConfig{}, path, path.parent_path() / "config.schema.json");
  if (!mCfgFile.load()) self.getLogger().warn("Could not read or write config.json - using defaults.");
  mBindSet = false;
  applyConfig();
  mInjector.setLog([this](const std::string& s) { log(s); });

  if (!mCallbacksRegistered) {  // input callbacks cannot be unregistered: register once
    mCallbacksRegistered = true;
    pl::input::registerKeyCallback([](const pl::input::KeyEvent& e) {
      AutoClickerMod::instance().onKeyCallback(e.keyCode, e.isKeyDown);
      return false;  // never consume
    });
  }
  installHook();
  return true;
}

bool AutoClickerMod::enable() {
  const auto& c = mCfgFile.value();
  const bool ok =
      pl::modmenu::ModuleBuilder(kModuleId, "Look At My CPS")
          .modId(getSelf().getId())
          .description("Hold the trigger key (default Left Alt) to auto click, or turn on Fast mine mode to mine blocks faster.")
          .defaultEnabled(c.enabled)
          .config("fastMine", "Fast mine mode (turns auto clicker off)", pl::modmenu::ConfigType::Toggle, c.fastMine ? "true" : "false", "", "")
          .config("fastMineHoldMs", "Fast mine: release after (ms)", pl::modmenu::ConfigType::SliderInt, std::to_string(c.fastMineHoldMs), "50", "1000")
          .config("fastMineGapMs", "Fast mine: press again after (ms)", pl::modmenu::ConfigType::SliderInt, std::to_string(c.fastMineGapMs), "10", "300")
          .config("cps", "Clicks per second", pl::modmenu::ConfigType::SliderInt, std::to_string(c.cps), "1", "100")
          .config("holdMode", "Hold click mode (off = Click mode)", pl::modmenu::ConfigType::Toggle, c.holdMode ? "true" : "false", "", "")
          .config("holdPercent", "Hold time per click (%)", pl::modmenu::ConfigType::SliderInt, std::to_string(c.holdPercent), "10", "95")
          .config("left", "Spam left click", pl::modmenu::ConfigType::Toggle, c.left ? "true" : "false", "", "")
          .config("right", "Spam right click", pl::modmenu::ConfigType::Toggle, c.right ? "true" : "false", "", "")
          .config("middle", "Spam middle click", pl::modmenu::ConfigType::Toggle, c.middle ? "true" : "false", "", "")
          .config("spamKey", "Spam keyboard key (F, SPACE, Q, F5...)", pl::modmenu::ConfigType::Text, c.spamKey, "", "")
          .config("toggleMode", "Toggle activation (off = hold trigger key)", pl::modmenu::ConfigType::Toggle, c.toggleMode ? "true" : "false", "", "")
          .config("triggerKey", "Trigger key (empty = Left Alt)", pl::modmenu::ConfigType::Keybind, "", "", "")
          .onToggle([](std::string_view, bool enabled) {
            auto& m = AutoClickerMod::instance();
            m.mSettings.enabled = enabled;
            m.mCfgFile.value().enabled = enabled;
            m.markDirty();
            m.log(std::string("module ") + (enabled ? "enabled" : "disabled"));
          })
          .onConfigChanged([](auto&&, auto&& key, auto&& value) {
            AutoClickerMod::instance().onConfigChanged(asText(key), asText(value));
          })
          .onKeybind([](auto&&... args) {
            if constexpr (sizeof...(args) == 3) {
              auto t = std::forward_as_tuple(args...);
              AutoClickerMod::instance().onKeybind(asText(std::get<1>(t)), static_cast<bool>(std::get<2>(t)));
            }
          })
          .registerModule();
  log(std::string("registerModule returned ") + (ok ? "true" : "false") + ", hooked=" + (mHooked ? "1" : "0"));
  pl::modmenu::setModuleEnabled(kModuleId, c.enabled);
  return ok;
}

bool AutoClickerMod::disable() {
  mSettings.active = false;
  mAltDown = false; mBindDown = false; mToggled = false;
  pl::modmenu::unregisterModule(kModuleId);
  mCfgFile.save();
  return true;
}

bool AutoClickerMod::unload() { return true; }

}  // namespace autoclick
