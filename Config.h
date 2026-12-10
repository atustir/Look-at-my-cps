#pragma once
// Keep free of Android headers: Config.cpp is also compiled on the build machine (config_generator.cpp).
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
};

nlohmann::json makeDefaultConfigJson();
nlohmann::json makeConfigSchemaJson();

}  // namespace autoclick

template <> struct pl::config::Schema<autoclick::ModConfig> {
  static constexpr std::string_view title = "Auto Clicker Config";
  static constexpr std::string_view description = {};
  static constexpr FieldSchema field(std::string_view name) {
    if (name == "version") return {.title = "Version", .readOnly = true};
    if (name == "enabled") return {.title = "Enabled"};
    if (name == "cps") return {.title = "Clicks per second", .description = "1-100."};
    if (name == "holdMode") return {.title = "Hold click mode", .description = "Off = Click mode (quick press+release). On = press, hold, release, press again."};
    if (name == "holdPercent") return {.title = "Hold time (%)", .description = "Hold mode: how long the button stays down inside one click period."};
    if (name == "left") return {.title = "Spam left click"};
    if (name == "right") return {.title = "Spam right click"};
    if (name == "middle") return {.title = "Spam middle click"};
    if (name == "spamKey") return {.title = "Spam keyboard key", .description = "Letter, digit, SPACE, ENTER, TAB, ESC, SHIFT, CTRL, F1-F12 or an Android key code. Empty = off."};
    if (name == "toggleMode") return {.title = "Toggle activation", .description = "Off = spam while the trigger key is held. On = press once to start, again to stop."};
    return {};
  }
};
