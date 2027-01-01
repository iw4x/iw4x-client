#pragma once

#include "Components/Modules/Compatibility/Common/Record.hpp"

namespace Components::IW3
{
  struct WorldRecord
  {
    static constexpr std::string_view prefix = "iw4x/compatibility/iw3/world/";
    static constexpr std::string_view header = "iw4x world compatibility 1";

    bool reflection_probes = false;
    bool fog_blend = false;
    bool glow = false;
    std::vector<std::string> gamma_blend;

    std::vector<std::string> unsupported_gameplay;
    std::vector<std::string> unsupported_renderer;

    static std::optional<std::string>
    Parse (std::string_view text, WorldRecord& record);
  };
}
