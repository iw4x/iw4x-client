#include "Curve.hpp"

#include "../Types.hpp"

#include <cassert>
#include <algorithm>

namespace Controller
{
  namespace aim
  {
    float
    evaluate (curve_shape s, float m) noexcept
    {
      assert (s != curve_shape::graph);

      switch (s)
      {
        case curve_shape::graph:
        case curve_shape::linear:
          return m;

        case curve_shape::enhanced_precision:
        {
          // Three linear segments joined at (0.4, 0.32) and (0.75, 0.67):
          // a bit slower near the center, a bit faster towards the edge.
          //
          if (m <= 0.4f)
            return 0.8f * m;

          if (m <= 0.75f)
            return m - 0.08f;

          return 1.32f * m - 0.32f;
        }

        case curve_shape::quadratic:
          return m * m;

        case curve_shape::cubic:
          return m * m * m;

        case curve_shape::ease_out_quadratic:
          return m * (2.0f - m);

        case curve_shape::ease_out_cubic:
        {
          const float i (m - 1.0f);
          return i * i * i + 1.0f;
        }
      }

      return m;
    }

    float
    gain (const response_curve& c, const aim_graph* g, float m) noexcept
    {
      if (c.shape == curve_shape::graph && g == nullptr)
        return 1.0f;

      const float d (std::clamp (m, 0.0f, 1.0f));

      const float f (c.shape == curve_shape::graph
                     ? g->evaluate (d)
                     : evaluate (c.shape, d));

      switch (c.mode)
      {
        case curve_mode::gain:
          return f;

        case curve_mode::magnitude:
        {
          // Turn the magnitude into a gain so that the caller doesn't need to
          // care which mode we are in.
          //
          // Note that we divide by the unclamped m, so anything past the edge
          // ends up saturated at f(1). Strictly speaking this shouldn't
          // happen after the deadzone, but let's not rely on that.
          //
          return m > 0.0f ? f / m : 0.0f;
        }
      }

      return f;
    }
  }
}
