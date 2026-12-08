#include "Deadzone.hpp"

#include "../Types.hpp"

#include <cmath>
#include <cassert>
#include <algorithm>

namespace Controller
{
  namespace aim
  {
    bool
    validate (const deadzone_params& p, std::string& why) noexcept
    {
      auto in01 = [] (float f) noexcept {return f >= 0.0f && f < 1.0f;};

      if (!in01 (p.inner.value))
      {
        why = "inner deadzone must be in [0, 1)";
        return false;
      }

      if (!in01 (p.outer.value))
      {
        why = "outer deadzone must be in [0, 1)";
        return false;
      }

      if (!in01 (p.anti.value))
      {
        why = "anti-deadzone must be in [0, 1)";
        return false;
      }

      if (p.inner.value >= 1.0f - p.outer.value)
      {
        why = "inner deadzone must be below (1 - outer deadzone)";
        return false;
      }

      return true;
    }

    stick_vector
    apply (const deadzone_params& p, stick_vector v) noexcept
    {
      const float inner (p.inner.value);
      const float outer (p.outer.value);
      const float anti (p.anti.value);

      assert (inner >= 0.0f && outer >= 0.0f && anti >= 0.0f &&
              inner < 1.0f - outer);

      const float m (std::sqrt (v.x * v.x + v.y * v.y));

      if (m <= inner)
        return {0.0f, 0.0f};

      if (p.mode == deadzone_mode::per_axis)
      {
        // Each axis gets its share of the deadzone (and of the anti-deadzone),
        // that is, scaled by the cosine or sine of the stick's angle. The far
        // end, however, stays at the full (1 - outer) and that's exactly where
        // the diagonals lose out.
        //
        // Note that DS4Windows does all of this in bytes. We don't bother with
        // the quantization since it's the shape that players feel, not the
        // steps.
        //
        const float end (1.0f - outer);

        auto axis ([inner, anti, end] (float a, float share) noexcept
        {
          const float d (inner * share);

          // Inner is below end and share is at most 1, so the denominator
          // can't get to zero.
          //
          float t ((std::min (std::fabs (a), end) - d) / (end - d));
          t = std::clamp (t, 0.0f, 1.0f);

          if (t > 0.0f && anti > 0.0f)
          {
            const float s (anti * share);
            t = s + t * (1.0f - s);
          }

          return std::copysign (t, a);
        });

        return {axis (v.x, std::fabs (v.x) / m),
                axis (v.y, std::fabs (v.y) / m)};
      }

      const float denom ((1.0f - outer) - inner);
      float t ((m - inner) / denom);
      t = std::clamp (t, 0.0f, 1.0f);

      if (anti > 0.0f)
        t = anti + t * (1.0f - anti);

      const float scale (t / m);
      return {v.x * scale, v.y * scale};
    }
  }
}
