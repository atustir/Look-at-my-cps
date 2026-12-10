#pragma once
#include <atomic>
#include <chrono>
#include <string>
#include <pl/Mod.hpp>
#include <pl/Config.hpp>
#include "Config.h"
#include "InputInject.h"

namespace autoclick {

class AutoClickerMod {
public:
  static AutoClickerMod& instance();
  AutoClickerMod();

  [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }
  bool load();
  bool enable();
  bool disable();
  bool unload();

  // called from hook / callbacks
  Injector& injector() { return mInjector; }
  void log(const std::string& line);
  void onConfigChanged(const std::string& key, const std::string& value);
  void onKeybind(const std::string& key, bool down);
  void onKeyCallback(int keyCode, bool down);

private:
  void applyConfig();
  void setSource(int which, bool down);
  void recomputeActive();
  void markDirty();
  bool installHook();

  ll::mod::NativeMod& mSelf;
  pl::config::ConfigFile<ModConfig> mCfgFile{ModConfig{}, {}, {}};
  Settings mSettings;
  Injector mInjector{mSettings};

  std::atomic<bool> mAltDown{false}, mBindDown{false}, mToggled{false}, mToggleMode{false};
  std::atomic<bool> mBindSet{false};
  bool mHooked = false, mHookTried = false, mCallbacksRegistered = false, mDirty = false;
  std::chrono::steady_clock::time_point mLastSave{};
};

}  // namespace autoclick
