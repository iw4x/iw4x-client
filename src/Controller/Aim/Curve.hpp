#pragma once

#include "../Types.hpp"

#include "Graph.hpp"

namespace Controller
{
  namespace aim
  {
    // Response curve shape, that is, f(m) for the stick deflection m in
    // [0, 1].
    //
    // The graph shape is whatever engine input graph is currently selected.
    // The rest are fixed and lifted from the DS4Windows output curves, mostly
    // because that's what a lot of players are already used to.
    //
    // @@ DS4Windows also has a custom Bezier curve. Maybe add it if someone
    //    asks for it, though the graph more or less covers the same ground.
    //
    enum class curve_shape : uint8_t
    {
      graph,
      linear,
      enhanced_precision,
      quadratic,
      cubic,
      ease_out_quadratic,
      ease_out_cubic,
    };

    // How the curve value is applied to the stick vector v.
    //
    // In the gain mode we scale v by f(m) so the resulting magnitude ends up
    // being m * f(m). This is what the engine does with its input graphs. In
    // the magnitude mode f(m) is the resulting magnitude itself and only the
    // direction of v is kept. This is what DS4Windows does.
    //
    // Note that this means the same shape feels different depending on the
    // mode. For example, linear is really m * m in the gain mode but plain m
    // in the magnitude mode. Which is a trap if you write a graph with one in
    // mind and run it with the other.
    //
    enum class curve_mode : uint8_t
    {
      gain,
      magnitude,
    };

    struct response_curve
    {
      curve_shape shape {curve_shape::graph};
      curve_mode mode {curve_mode::gain};
    };

    // Evaluate a fixed shape at deflection m in [0, 1].
    //
    // There is no fixed form for the graph shape so it should go through its
    // aim_graph instead.
    //
    float
    evaluate (curve_shape, float m) noexcept;

    // Return the factor by which to scale a stick vector of magnitude m.
    //
    // The curve is evaluated at m clamped to [0, 1]. If the shape is graph
    // but there is no graph (disabled or failed to load), then we leave the
    // stick unshaped regardless of the mode.
    //
    float
    gain (const response_curve&, const aim_graph*, float m) noexcept;
  }
}
