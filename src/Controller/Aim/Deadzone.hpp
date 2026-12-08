#pragma once

#include "../Types.hpp"

#include "Types.hpp"
#include "../Sample/Axis.hpp"

namespace Controller
{
  namespace aim
  {
    // How we take the deadzone out of the stick.
    //
    // The radial mode goes by the stick's distance from the center and leaves
    // its direction alone, so every direction gets to full output. This is
    // the one you want, normally.
    //
    // The per-axis mode is what DS4Windows calls its radial deadzone, though
    // strictly speaking it isn't: it projects the deadzone onto each axis and
    // takes it out of x and y separately. Which means the diagonals fall
    // short (by about 7% at 45 degrees with a 20% deadzone) and everything in
    // between gets pulled a little towards the nearest axis. Wrong as it is,
    // plenty of players have years of muscle memory built on it, so we offer
    // it as an option.
    //
    // @@ DS4Windows also has a proper axial mode, and things like max output
    //    and vertical scale on top. Perhaps worth adding if someone asks.
    //
    enum class deadzone_mode : uint8_t
    {
      radial,
      per_axis,
    };

    struct deadzone_params
    {
      magnitude inner {0.0f};
      magnitude outer {0.0f};
      magnitude anti {0.0f};
      deadzone_mode mode {deadzone_mode::radial};
    };

    bool
    validate (const deadzone_params&, std::string& why) noexcept;

    stick_vector
    apply (const deadzone_params&, stick_vector) noexcept;
  }
}
