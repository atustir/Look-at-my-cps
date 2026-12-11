#pragma once

// Keep this header free of Android headers: Config.cpp is compiled a second time on the
// build machine (config_generator.cpp) to generate config.json and config.schema.json.

#include <string>
#include <string_view>

#include <pl/Config.hpp>

namespace autoclick {

struct ModConfig {
  int version = 1;
  bool enabled = true;
  int cps = 10;
  bool holdMode = false;
  int holdPercent = 80;
  bool left = false;
  bool right = true;
  bool middle = false;
  std::string spamKey;
  bool toggleMode = false;
  bool fastMine = false;
  int fastMineHoldMs = 200;
  int fastMineGapMs = 30;
};

nlohmann::json makeDefaultConfigJson();
nlohmann::json makeConfigSchemaJson();

}  // namespace autoclick

template <> struct pl::config::Schema<autoclick::ModConfig> {
  static constexpr std::string_view title = "Look At My CPS Config";
  static constexpr std::string_view description = {};

  static constexpr FieldSchema field(std::string_view name) {
    if (name == "version")
      return {.readOnly = true};
    if (name == "enabled")
      return {.title = "Enabled"};
    if (name == "cps")
      return {.title = "Clicks per second", .description = "Auto clicker speed (1-100)."};
    if (name == "holdMode")
      return {.title = "Hold click mode", .description = "Off = Click mode, on = press, hold, release, press again."};
    if (name == "holdPercent")
      return {.title = "Hold time per click (%)", .description = "Hold click mode: share of each click period the button stays down."};
    if (name == "left")
      return {.title = "Spam left click"};
    if (name == "right")
      return {.title = "Spam right click"};
    if (name == "middle")
      return {.title = "Spam middle click"};
    if (name == "spamKey")
      return {.title = "Spam keyboard key", .description = "Key name such as F, SPACE, Q or F5. Empty = none."};
    if (name == "toggleMode")
      return {.title = "Toggle activation", .description = "Off = hold the trigger key, on = press once to start and again to stop."};
    if (name == "fastMine")
      return {.title = "Fast mine mode", .description = "Pulses the left button (hold, release, press again) to mine faster. Turns the auto clicker off while on."};
    if (name == "fastMineHoldMs")
      return {.title = "Fast mine: release after (ms)", .description = "How long the left button stays down before each release (50-1000)."};
    if (name == "fastMineGapMs")
      return {.title = "Fast mine: press again after (ms)", .description = "How long the button stays released before pressing again (10-300)."};
    return {};
  }
};
