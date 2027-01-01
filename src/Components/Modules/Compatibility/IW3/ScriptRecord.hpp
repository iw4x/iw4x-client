#pragma once

#include "Components/Modules/Compatibility/Common/Record.hpp"

namespace Components::IW3
{
  struct ScriptRecord
  {
    static constexpr std::string_view prefix = "iw4x/compatibility/iw3/script/";
    static constexpr std::string_view header = "iw4x script compatibility 1";

    bool character_sets = false;
    bool destructibles = false;
    bool oldschool_pickups = false;
    bool global_effects = false;

    std::vector<std::string> unsupported_gameplay;
    std::vector<std::string> unsupported_renderer;

    static std::optional<std::string>
    Parse (std::string_view text, ScriptRecord& record);
  };
}
