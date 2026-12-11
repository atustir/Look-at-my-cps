#pragma once
// Game-thread auto-clicker core. No SDK/Android dependency (host-testable).
// Layouts: libminecraftpe 1.26.66.1, see Information Dump note "Injecting mouse and key input".
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace autoclick {

struct Settings {
  std::atomic<bool> enabled{true};
  std::atomic<int> cps{10};  // 1..100
  std::atomic<bool> hold{false};  // false = click mode, true = hold mode
  std::atomic<int> holdPercent{80};  // hold mode: % of the click period the button stays down
  std::atomic<bool> left{false};
  std::atomic<bool> right{true};
  std::atomic<bool> middle{false};
  std::atomic<int> keyCode{0};  // Android AKEYCODE to spam, 0 = none
  std::atomic<bool> fastMine{false};  // fast mine mode: left button pulses, all auto-click slots off
  std::atomic<int> fmHoldMs{200};  // fast mine: ms the left button stays down per pulse
  std::atomic<int> fmGapMs{30};  // fast mine: ms released between pulses
  std::atomic<bool> active{false};  // computed by the mod: trigger key state (+toggle)
};

class Injector {
public:
  using LogFn = std::function<void(const std::string&)>;
  explicit Injector(Settings& s) : mS(s) {}
  void setLog(LogFn f) { mLog = std::move(f); }

  // Call on the game thread right BEFORE the original android_app_swap_input_buffers(app).
  void onSwap(void* app, double nowMs);

  // Stats for diagnostics.
  std::uint64_t injectedMouse() const { return mNMouse; }
  std::uint64_t injectedKeys() const { return mNKeys; }
  bool sawRealMouse() const { return mHaveMouse; }

private:
  struct Slot {
    bool isKey = false;
    int bit = 0;  // mouse: AMOTION_EVENT_BUTTON_* bit
    bool started = false, down = false;
    double nextMs = 0, releaseMs = 0;
  };
  struct Op { int slot; bool press; };

  void say(const std::string& s) { if (mLog) mLog(s); }
  void plan(double now, bool active, bool wantSlot[4], std::uint8_t* ops, int& nops);
  bool appendMotion(void* buf, int action, int actionButton, int buttonState, bool pressed, double nowMs);
  bool appendKey(void* buf, int action, int keyCode, double nowMs);

  Settings& mS;
  LogFn mLog;
  Slot mSlot[4];
  bool mInit = false;
  // template learned from real events
  bool mHaveMouse = false, mHaveKey = false;
  std::int32_t mMouseDev = 0, mMouseSrc = 0x2002, mKeyDev = 0;
  float mX = 0, mY = 0;
  std::int32_t mRealButtons = 0, mOurButtons = 0;
  bool mWarnedCap = false, mWarnedLayout = false, mLoggedFirst = false;
  std::uint64_t mNMouse = 0, mNKeys = 0;
};

}  // namespace autoclick
