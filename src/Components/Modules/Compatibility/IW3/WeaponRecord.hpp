#pragma once

#include "Components/Modules/Compatibility/Common/Record.hpp"

namespace Components::IW3
{
  struct WeaponRecord
  {
    static constexpr std::string_view prefix = "iw4x/compatibility/iw3/weapon/";
    static constexpr std::string_view header = "iw4x weapon compatibility 2";

    struct Tracer
    {
      float chance;
      float first_person_chance;
    };

    bool dropped_clip = false;
    bool missile_fire = false;
    bool stickiness = false;
    bool turret_use = false;
    bool ads_crosshair = false;
    bool hide_tags = false;
    std::optional<Tracer> tracer;

    std::vector<std::string> unsupported_gameplay;
    std::vector<std::string> unsupported_renderer;

    static std::optional<std::string>
    Parse (std::string_view text, WeaponRecord& record);
  };
}
