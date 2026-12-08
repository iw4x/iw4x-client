#pragma once

#include "../Types.hpp"

#include "Engine.hpp"
#include "../Context.hpp"
#include "../Aim/Curve.hpp"
#include "../Aim/Deadzone.hpp"

namespace Controller
{
  namespace engine
  {
    struct dvars
    {
      dvar_t* enabled {};
      dvar_t* present {};
      dvar_t* in_use {};
      dvar_t* rumble {};
      dvar_t* style {};
      dvar_t* type {};

      dvar_t* haptics {};
      dvar_t* haptic_intensity {};
      dvar_t* rumble_scale_low {};
      dvar_t* rumble_scale_high {};
      dvar_t* adaptive_triggers {};
      dvar_t* output_interval {};

      dvar_t* adaptive_trigger_strength {};
      dvar_t* adaptive_trigger_light {};
      dvar_t* adaptive_trigger_heavy {};
      dvar_t* adaptive_trigger_light_start {};
      dvar_t* adaptive_trigger_light_end {};
      dvar_t* adaptive_trigger_heavy_start {};
      dvar_t* adaptive_trigger_heavy_end {};
      dvar_t* adaptive_trigger_ads {};

      dvar_t* light_bar {};
      dvar_t* light_bar_brightness {};
      dvar_t* light_bar_r {};
      dvar_t* light_bar_g {};
      dvar_t* light_bar_b {};

      dvar_t* stick_deadzone_min {};
      dvar_t* stick_deadzone_max {};
      dvar_t* stick_deadzone_mode {};
      dvar_t* stick_anti_deadzone {};
      dvar_t* button_deadzone {};
      dvar_t* button_deadzone_hysteresis {};
      dvar_t* stick_pressed {};
      dvar_t* stick_pressed_hysteresis {};

      dvar_t* buttons_config {};
      dvar_t* sticks_config {};

      dvar_t* ads_sprint_lock {};

      dvar_t* menu_scroll_delay_first {};
      dvar_t* menu_scroll_delay_rest {};
      dvar_t* menu_scroll_delay_min {};
      dvar_t* menu_scroll_accel_time {};

      dvar_t* use_hold_time {};

      dvar_t* release_delay_enabled {};
      dvar_t* release_delay {};
      dvar_t* release_delay_scale {};
      dvar_t* release_delay_sprint_only {};
      dvar_t* release_grace {};

      dvar_t* invert_pitch {};
      dvar_t* view_sensitivity {};
      dvar_t* aim_assist_enabled {};
      dvar_t* turnrate_pitch {};
      dvar_t* turnrate_pitch_ads {};
      dvar_t* turnrate_yaw {};
      dvar_t* turnrate_yaw_ads {};
      dvar_t* accel_enabled {};
      dvar_t* accel_rate {};
      dvar_t* graph_enabled {};
      dvar_t* graph_index {};
      dvar_t* curve {};
      dvar_t* scale_view_axis {};

      dvar_t* slowdown_enabled {};
      dvar_t* gpad_slowdown_enabled {};
      dvar_t* slowdown_pitch_scale {};
      dvar_t* slowdown_pitch_scale_ads {};
      dvar_t* slowdown_yaw_scale {};
      dvar_t* slowdown_yaw_scale_ads {};
      dvar_t* lockon_enabled {};
      dvar_t* gpad_lockon_enabled {};
      dvar_t* lockon_deflection {};
      dvar_t* lockon_strength {};
      dvar_t* lockon_pitch_strength {};
      dvar_t* aim_assist_range_scale {};
    };

    dvars&
    registered_dvars () noexcept;

    void
    register_dvars ();

    void
    publish_present (const dvars&, bool present) noexcept;

    // Return the deadzone mode selected with gpad_stick_deadzone_mode, or
    // the default if the value is somehow out of range.
    //
    aim::deadzone_mode
    stick_deadzone_mode (const dvars&) noexcept;

    // Return the response curve selected with aim_curve, falling back to
    // the default if the value is somehow out of range.
    //
    aim::response_curve
    aim_curve (const dvars&) noexcept;

    // Publish the kind of controller in use, which menus follow for their
    // artwork when gpad_style leaves the choice to the controller.
    //
    void
    publish_type (const dvars&, bool playstation) noexcept;

    inline bool
    read (dvar_t* d, bool fallback) noexcept
    {
      return d != nullptr ? d->current.enabled : fallback;
    }

    inline float
    read (dvar_t* d, float fallback) noexcept
    {
      return d != nullptr ? d->current.value : fallback;
    }

    inline int
    read (dvar_t* d, int fallback) noexcept
    {
      return d != nullptr ? d->current.integer : fallback;
    }

    inline const char*
    read (dvar_t* d, const char* fallback) noexcept
    {
      return d != nullptr && d->current.string != nullptr
        ? d->current.string
        : fallback;
    }
  }
}
