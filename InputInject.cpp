#include "InputInject.h"
#include <pthread.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace autoclick {
namespace {

// ---- android_app / input buffer layout (verified on build-id e96ddd68...) ----
constexpr std::size_t kAppCurBuf = 0xC0, kAppMutex = 0xC8, kAppBuffers = 0x60, kBufStride = 0x30;
constexpr std::size_t kBufMotion = 0x00, kBufMotionCount = 0x08, kBufMotionCap = 0x10;
constexpr std::size_t kBufKey = 0x18, kBufKeyCount = 0x20, kBufKeyCap = 0x28;
constexpr std::size_t kMotionSize = 0x6E0, kKeySize = 0x40;
// motion event fields
constexpr std::size_t mDev = 0x00, mSrc = 0x04, mAct = 0x08, mTime = 0x10, mDown = 0x18, mActBtn = 0x28,
                      mBtnState = 0x2C, mPtrCount = 0x38, mPtr0 = 0x3C;
constexpr std::size_t pId = 0, pTool = 4, pAxis = 8, pRawX = 0xC8, pRawY = 0xCC;
// key event fields
constexpr std::size_t kDev = 0x00, kSrc = 0x04, kAct = 0x08, kTime = 0x10, kDownT = 0x18, kCode = 0x30, kUni = 0x38;

constexpr int kActBtnPress = 11, kActBtnRelease = 12;
constexpr int kBtnPrimary = 1, kBtnSecondary = 2, kBtnTertiary = 4;
constexpr int kMaxPairsPerTick = 8;

template <class T> T rd(const void* base, std::size_t off) {
  T v; std::memcpy(&v, static_cast<const unsigned char*>(base) + off, sizeof(T)); return v;
}
template <class T> void wr(void* base, std::size_t off, T v) {
  std::memcpy(static_cast<unsigned char*>(base) + off, &v, sizeof(T));
}
bool plausible(const void* p) {
  auto v = reinterpret_cast<std::uintptr_t>(p);
  return v > 0x10000 && (v & 7) == 0;
}
bool isMouseSrc(int s) { return (s & 0x2002) == 0x2002 || (s & 0x20004) == 0x20004; }
bool isKeySrc(int s) { return (s & 0x101) == 0x101; }
std::int64_t toNs(double ms) { return static_cast<std::int64_t>(ms * 1e6); }

int unicodeFor(int keyCode) {
  if (keyCode >= 29 && keyCode <= 54) return 'a' + (keyCode - 29);  // AKEYCODE_A..Z
  if (keyCode >= 7 && keyCode <= 16) return '0' + (keyCode - 7);  // AKEYCODE_0..9
  if (keyCode == 62) return ' ';
  return 0;
}

}  // namespace

// ------------------------------------------------------------------------------------
// Scheduling: decides which press/release ops are due this tick. Slots: 0 L, 1 R, 2 M, 3 key.
// ops encoding: (slot<<1)|press
void Injector::plan(double now, bool active, bool want[4], std::uint8_t* ops, int& n) {
  const int cps = std::clamp(mS.cps.load(), 1, 100);
  const double period = 1000.0 / cps;
  const bool hold = mS.hold.load();
  const double holdMs = period * std::clamp(mS.holdPercent.load(), 5, 98) / 100.0;
  const bool fast = mS.fastMine.load();
  const double fmHold = std::clamp(mS.fmHoldMs.load(), 20, 2000);
  const double fmGap = std::clamp(mS.fmGapMs.load(), 5, 1000);
  n = 0;
  auto emit = [&](int slot, bool press) { if (n < 60) ops[n++] = static_cast<std::uint8_t>((slot << 1) | (press ? 1 : 0)); };

  for (int i = 0; i < 4; ++i) {
    Slot& s = mSlot[i];
    const bool wanted = active && want[i];
    if (!wanted) {
      if (s.down) { emit(i, false); s.down = false; }
      s.started = false;
      continue;
    }
    if (!s.started) { s.started = true; s.nextMs = now; }
    if (fast) {
      if (s.down) {
        if (now >= s.releaseMs) { emit(i, false); s.down = false; s.nextMs = now + fmGap; }
      } else if (now >= s.nextMs) {
        emit(i, true); s.down = true; s.releaseMs = now + fmHold;
      }
      continue;
    }
    if (hold) {
      if (s.down && now >= s.releaseMs) { emit(i, false); s.down = false; }
      if (!s.down && now >= s.nextMs) {
        emit(i, true); s.down = true; s.releaseMs = now + holdMs;
        s.nextMs += period;
        if (s.nextMs < now - 3 * period) s.nextMs = now + period;
      }
    } else {
      if (s.down) { emit(i, false); s.down = false; }  // release last tick's press
      if (now >= s.nextMs) {
        int due = static_cast<int>((now - s.nextMs) / period) + 1;
        due = std::min(due, kMaxPairsPerTick);
        for (int k = 0; k < due - 1; ++k) { emit(i, true); emit(i, false); }
        emit(i, true); s.down = true;  // final press stays down until next tick
        s.nextMs += due * period;
        if (s.nextMs < now - 3 * period) s.nextMs = now + period;
      }
    }
  }
}

bool Injector::appendMotion(void* buf, int action, int actionButton, int buttonState, bool pressed, double nowMs) {
  auto* arr = reinterpret_cast<unsigned char*>(rd<std::uintptr_t>(buf, kBufMotion));
  auto cnt = rd<std::uint64_t>(buf, kBufMotionCount);
  auto cap = rd<std::uint64_t>(buf, kBufMotionCap);
  if (!plausible(arr) || cap == 0 || cap > (1u << 20) || cnt >= cap) {
    if (!mWarnedCap) { say("motion buffer full or not allocated yet (cap=" + std::to_string(cap) + ", cnt=" + std::to_string(cnt) + ")"); mWarnedCap = true; }
    return false;
  }
  unsigned char* ev = arr + cnt * kMotionSize;
  std::memset(ev, 0, kMotionSize);
  wr<std::int32_t>(ev, mDev, mMouseDev);
  wr<std::int32_t>(ev, mSrc, mMouseSrc);
  wr<std::int32_t>(ev, mAct, action);
  wr<std::int64_t>(ev, mTime, toNs(nowMs));
  wr<std::int64_t>(ev, mDown, toNs(nowMs));
  wr<std::int32_t>(ev, mActBtn, actionButton);
  wr<std::int32_t>(ev, mBtnState, buttonState);
  wr<std::uint32_t>(ev, mPtrCount, 1);
  unsigned char* p = ev + mPtr0;
  wr<std::int32_t>(p, pId, 0);
  wr<std::int32_t>(p, pTool, 3);  // TOOL_TYPE_MOUSE
  const bool absolute = (mMouseSrc & 0x2002) == 0x2002;
  const float x = absolute ? mX : 0.f, y = absolute ? mY : 0.f;
  wr<float>(p, pAxis + 0, x);
  wr<float>(p, pAxis + 4, y);
  wr<float>(p, pAxis + 8, pressed ? 1.f : 0.f);  // AXIS_PRESSURE
  wr<float>(p, pRawX, x);
  wr<float>(p, pRawY, y);
  wr<std::uint64_t>(buf, kBufMotionCount, cnt + 1);
  ++mNMouse;
  return true;
}

bool Injector::appendKey(void* buf, int action, int keyCode, double nowMs) {
  auto* arr = reinterpret_cast<unsigned char*>(rd<std::uintptr_t>(buf, kBufKey));
  auto cnt = rd<std::uint64_t>(buf, kBufKeyCount);
  auto cap = rd<std::uint64_t>(buf, kBufKeyCap);
  if (!plausible(arr) || cap == 0 || cap > (1u << 20) || cnt >= cap) {
    if (!mWarnedCap) { say("key buffer full or not allocated yet (cap=" + std::to_string(cap) + ")"); mWarnedCap = true; }
    return false;
  }
  unsigned char* ev = arr + cnt * kKeySize;
  std::memset(ev, 0, kKeySize);
  wr<std::int32_t>(ev, kDev, mKeyDev);
  wr<std::int32_t>(ev, kSrc, 0x101);  // AINPUT_SOURCE_KEYBOARD
  wr<std::int32_t>(ev, kAct, action);
  wr<std::int64_t>(ev, kTime, toNs(nowMs));
  wr<std::int64_t>(ev, kDownT, toNs(nowMs));
  wr<std::int32_t>(ev, kCode, keyCode);
  wr<std::uint32_t>(ev, kUni, action == 0 ? static_cast<std::uint32_t>(unicodeFor(keyCode)) : 0u);
  wr<std::uint64_t>(buf, kBufKeyCount, cnt + 1);
  ++mNKeys;
  return true;
}

void Injector::onSwap(void* app, double nowMs) {
  if (!plausible(app)) return;
  if (!mInit) {
    mSlot[0].bit = kBtnPrimary; mSlot[1].bit = kBtnSecondary; mSlot[2].bit = kBtnTertiary;
    mSlot[3].isKey = true;
    mInit = true;
  }
  const int cur = rd<std::int32_t>(app, kAppCurBuf);
  if (cur != 0 && cur != 1) {
    if (!mWarnedLayout) { say("android_app layout check failed (currentInputBuffer=" + std::to_string(cur) + ") - injection disabled"); mWarnedLayout = true; }
    return;
  }
  auto* mtx = reinterpret_cast<pthread_mutex_t*>(static_cast<unsigned char*>(app) + kAppMutex);
  void* buf = static_cast<unsigned char*>(app) + kAppBuffers + static_cast<std::size_t>(cur) * kBufStride;

  const bool anyDown = mSlot[0].down || mSlot[1].down || mSlot[2].down || mSlot[3].down;
  const bool active = mS.enabled.load() && mS.active.load();

  pthread_mutex_lock(mtx);
  try {
    // 1) learn the mouse/keyboard template from real events waiting in this buffer.
    auto* marr = reinterpret_cast<unsigned char*>(rd<std::uintptr_t>(buf, kBufMotion));
    const auto mcnt = rd<std::uint64_t>(buf, kBufMotionCount);
    if (plausible(marr) && mcnt > 0 && mcnt < (1u << 20)) {
      for (std::uint64_t i = 0; i < mcnt; ++i) {
        const unsigned char* ev = marr + i * kMotionSize;
        const int src = rd<std::int32_t>(ev, mSrc);
        if (!isMouseSrc(src)) continue;
        if (!mHaveMouse) say("first real mouse event: source=0x" + std::to_string(src) + " (dec) device=" + std::to_string(rd<std::int32_t>(ev, mDev)));
        mHaveMouse = true;
        mMouseDev = rd<std::int32_t>(ev, mDev);
        mMouseSrc = src;
        mRealButtons = rd<std::int32_t>(ev, mBtnState);
        if ((src & 0x2002) == 0x2002 && rd<std::uint32_t>(ev, mPtrCount) > 0) {
          mX = rd<float>(ev + mPtr0, pAxis + 0);
          mY = rd<float>(ev + mPtr0, pAxis + 4);
        }
      }
    }
    auto* karr = reinterpret_cast<unsigned char*>(rd<std::uintptr_t>(buf, kBufKey));
    const auto kcnt = rd<std::uint64_t>(buf, kBufKeyCount);
    if (plausible(karr) && kcnt > 0 && kcnt < (1u << 20)) {
      for (std::uint64_t i = 0; i < kcnt; ++i) {
        const unsigned char* ev = karr + i * kKeySize;
        if (isKeySrc(rd<std::int32_t>(ev, kSrc))) { mKeyDev = rd<std::int32_t>(ev, kDev); mHaveKey = true; }
      }
    }

    // 2) schedule + inject
    if (active || anyDown) {
      const bool fast = mS.fastMine.load();
      bool want[4] = {fast || mS.left.load(), !fast && mS.right.load(), !fast && mS.middle.load(), !fast && mS.keyCode.load() > 0};
      std::uint8_t ops[64]; int nops = 0;
      plan(nowMs, active, want, ops, nops);
      for (int i = 0; i < nops; ++i) {
        const int slot = ops[i] >> 1;
        const bool press = (ops[i] & 1) != 0;
        if (slot < 3) {
          const int bit = mSlot[slot].bit;
          if (press) mOurButtons |= bit; else mOurButtons &= ~bit;
          appendMotion(buf, press ? kActBtnPress : kActBtnRelease, bit, mRealButtons | mOurButtons, press, nowMs);
        } else {
          const int kc = mS.keyCode.load();
          if (kc > 0) appendKey(buf, press ? 0 : 1, kc, nowMs);
        }
      }
      if (nops > 0 && !mLoggedFirst) {
        mLoggedFirst = true;
        say("first injection: ops=" + std::to_string(nops) + " mouseSrc=" + std::to_string(mMouseSrc) +
            " haveRealMouse=" + (mHaveMouse ? "1" : "0") + " fastMine=" + (fast ? "1" : "0"));
      }
    }
  } catch (...) {
  }
  pthread_mutex_unlock(mtx);
}

}  // namespace autoclick
