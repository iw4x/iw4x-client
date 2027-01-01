#pragma once

#include "Components/Modules/Compatibility/Common/Record.hpp"

namespace Components::IW3
{
  struct SoundRecord
  {
    static constexpr std::string_view prefix = "iw4x/compatibility/iw3/sound/";
    static constexpr std::string_view header = "iw4x sound compatibility 1";

    bool pitch = false;

    std::vector<std::string> unsupported_playback;

    static std::optional<std::string>
    Parse (std::string_view text, SoundRecord& record);
  };
}
