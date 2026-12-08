#include "View.hpp"

#include "../Types.hpp"

#include <cmath>
#include <cstring>
#include <algorithm>
#include <functional>

#include "Key.hpp"

namespace Controller
{
  namespace engine
  {
    using namespace Controller::aim;

    namespace
    {
      constexpr float move_scale {127.0f};

      signed char
      clamp_move (int v) noexcept
      {
        return static_cast<signed char> (std::clamp (v, -128, 127));
      }

      float
      diagonal_move_scale (float forward, float side) noexcept
      {
        if (forward == 0.0f && side == 0.0f)
          return move_scale;

        const float ratio (std::fabs (side) <= std::fabs (forward)
                           ? side / forward
                           : forward / side);

        return std::sqrt (ratio * ratio + 1.0f) * move_scale;
      }

      std::optional<std::vector<knot>>
      read_engine_graph (int index)
      {
        if (index < 0 ||
            static_cast<unsigned> (index) >= AIM_ASSIST_GRAPH_COUNT)
          return std::nullopt;

        const GraphFloat& g (aaInputGraph[index]);
        const size_t n (static_cast<size_t> (g.knotCount));

        if (n < 2 || n > max_graph_knots)
          return std::nullopt;

        std::vector<knot> knots;
        knots.reserve (n);

        for (size_t i (0); i != n; ++i)
          knots.push_back (knot {g.knots[i][0], g.knots[i][1] * g.scale});

        return knots;
      }

      size_t
      engine_graph_signature (int index)
      {
        if (index < 0 ||
            static_cast<unsigned> (index) >= AIM_ASSIST_GRAPH_COUNT)
          return 0;

        const GraphFloat& g (aaInputGraph[index]);
        const size_t n (static_cast<size_t> (g.knotCount));

        size_t h (std::hash<float> {} (g.scale) * 31u + n);

        for (size_t i (0); i != n && i != max_graph_knots; ++i)
        {
          h = h * 31u + std::hash<float> {} (g.knots[i][0]);
          h = h * 31u + std::hash<float> {} (g.knots[i][1]);
        }

        return h;
      }

      aim_profile
      make_profile (const dvars& d, float yaw, float pitch)
      {
        aim_profile p;
        p.yaw_rate = deg_per_s {yaw};
        p.pitch_rate = deg_per_s {pitch};
        p.deadzone = deadzone_params {
          magnitude {read (d.stick_deadzone_min, 0.2f)},
          magnitude {read (d.stick_deadzone_max, 0.01f)},
          magnitude {read (d.stick_anti_deadzone, 0.0f)}};
        return p;
      }

      size_t
      tuning_signature (const dvars& d)
      {
        const float values[] {
          read (d.turnrate_yaw, 260.0f),
          read (d.turnrate_yaw_ads, 90.0f),
          read (d.turnrate_pitch, 90.0f),
          read (d.turnrate_pitch_ads, 55.0f),
          read (d.stick_deadzone_min, 0.2f),
          read (d.stick_deadzone_max, 0.01f),
          read (d.stick_anti_deadzone, 0.0f),
          read (d.accel_rate, 1200.0f),
          read (d.view_sensitivity, 1.0f),
          static_cast<float> (read (d.accel_enabled, true)),
          static_cast<float> (read (d.graph_enabled, true)),
          static_cast<float> (read (d.graph_index, 3)),
          static_cast<float> (read (d.curve, 0)),
        };

        size_t h (0);
        for (float v: values)
          h = h * 31u + std::hash<float> {} (v);

        if (read (d.graph_enabled, true))
          h = h * 31u + engine_graph_signature (read (d.graph_index, 3));

        return h;
      }

      bool
      in_region (const AimScreenTarget& t, float half_w, float half_h) noexcept
      {
        return half_w >= t.clipMins[0] && t.clipMaxs[0] >= -half_w &&
               half_h >= t.clipMins[1] && t.clipMaxs[1] >= -half_h;
      }

      const AimScreenTarget*
      best_target (const AimAssistGlobals& aa,
                   float range,
                   float half_w,
                   float half_h) noexcept
      {
        const float range_sqr (range * range);

        for (int i (0); i != aa.screenTargetCount; ++i)
        {
          const AimScreenTarget& t (aa.screenTargets[i]);

          if (t.distSqr <= range_sqr && in_region (t, half_w, half_h))
            return &t;
        }

        return nullptr;
      }

      const AimScreenTarget*
      prev_or_best_target (const AimAssistGlobals& aa,
                           float range,
                           float half_w,
                           float half_h,
                           int previous) noexcept
      {
        if (previous != Game::AIM_TARGET_INVALID)
        {
          for (int i (0); i != aa.screenTargetCount; ++i)
          {
            const AimScreenTarget& t (aa.screenTargets[i]);

            if (t.entIndex == previous &&
                range * range > t.distSqr &&
                in_region (t, half_w, half_h))
              return &t;
          }
        }

        return best_target (aa, range, half_w, half_h);
      }

      float
      assist_range (const AimAssistGlobals& aa, float scale) noexcept
      {
        const WeaponDef* wd (aa.ps.weapIndex != 0
                             ? BG_GetWeaponDef (static_cast<unsigned> (aa.ps.weapIndex))
                             : nullptr);

        if (wd == nullptr)
          return 0.0f;

        return std::lerp (wd->aimAssistRange,
                          wd->aimAssistRangeAds,
                          std::clamp (aa.adsLerp, 0.0f, 1.0f)) * scale;
      }

      bool
      slowdown_active (const AimAssistPlayerState& ps) noexcept
      {
        if (ps.weapIndex == 0)
          return false;

        const WeaponDef* const wd (
          BG_GetWeaponDef (static_cast<unsigned> (ps.weapIndex)));

        if (wd == nullptr || wd->requireLockonToFire)
          return false;

        if ((ps.linkFlags & Game::PLF_WEAPONVIEW_ONLY) != 0)
          return false;

        if (ps.weaponState >= Game::WEAPON_STUNNED_START &&
            ps.weaponState <= Game::WEAPON_STUNNED_END)
          return false;

        if ((ps.eFlags & (Game::EF_VEHICLE_ACTIVE |
                          Game::EF_TURRET_ACTIVE_DUCK |
                          Game::EF_TURRET_ACTIVE_PRONE)) != 0)
          return false;

        return ps.hasAmmo;
      }

      bool
      using_offhand (const AimAssistPlayerState& ps) noexcept
      {
        if ((ps.weapFlags & PWF_USING_OFFHAND) == 0 || ps.weapIndex == 0)
          return false;

        const WeaponDef* wd (BG_GetWeaponDef (static_cast<unsigned> (ps.weapIndex)));
        return wd != nullptr && wd->offhandClass != OFFHAND_CLASS_NONE;
      }

      deadzone_params
      stick_deadzone (const dvars& d) noexcept
      {
        const deadzone_params p {
          magnitude {read (d.stick_deadzone_min, 0.2f)},
          magnitude {read (d.stick_deadzone_max, 0.01f)},
          magnitude {read (d.stick_anti_deadzone, 0.0f)},
          stick_deadzone_mode (d)};

        std::string why;

        if (validate (p, why))
          return p;

        return deadzone_params {magnitude {0.2f},
                                magnitude {0.01f},
                                magnitude {0.0f},
                                p.mode};
      }
    }

    view_driver::
    view_driver (const context& ctx, const dvars& d)
      : ctx_ (ctx), dvars_ (d)
    {
    }

    bool
    view_driver::
    ensure_processor ()
    {
      const size_t sig (tuning_signature (dvars_));

      if (have_signature_ && sig == tuning_signature_ && processor_)
        return true;

      tuning_signature_ = sig;
      have_signature_ = true;

      aim_settings s;
      s.hip = make_profile (dvars_,
                            read (dvars_.turnrate_yaw, 260.0f),
                            read (dvars_.turnrate_pitch, 90.0f));
      s.ads = make_profile (dvars_,
                            read (dvars_.turnrate_yaw_ads, 90.0f),
                            read (dvars_.turnrate_pitch_ads, 55.0f));

      const float accel (read (dvars_.accel_enabled, true)
                         ? read (dvars_.accel_rate, 1200.0f) *
                           read (dvars_.view_sensitivity, 1.0f)
                         : 0.0f);

      s.accel = turn_integrator::limits {deg_per_s2 {accel}, deg_per_s2 {0.0f}};

      if (read (dvars_.graph_enabled, true))
        s.graph_knots = read_engine_graph (read (dvars_.graph_index, 3));

      s.graph_monotonic = false;
      s.curve = aim_curve (dvars_);

      std::string why;
      std::optional<aim_calibration> cal (aim_calibration::make (s, why));

      if (!cal)
      {
        if (!reported_invalid_)
        {
          reported_invalid_ = true;
          ctx_.report (severity::warning, facility::aim, errc::graph_invalid,
                       "aim configuration rejected (" + why +
                       "); controller view runs unshaped until it is corrected");
        }

        calibration_.reset ();
        processor_.reset ();
        return false;
      }

      reported_invalid_ = false;
      calibration_.emplace (std::move (*cal));
      processor_.emplace (calibration_->processor_config ());
      return true;
    }

    void
    view_driver::
    observe (const canonical_sample& s) noexcept
    {
      const deadzone_params dz (stick_deadzone (dvars_));

      const stick_vector left (
        apply (dz, s.sticks[static_cast<size_t> (stick::left)].calibrated));
      const stick_vector right (
        apply (dz, s.sticks[static_cast<size_t> (stick::right)].calibrated));

      const mapping::stick_layout layout (
        mapping::stick_layout_from_name (read (dvars_.sticks_config,
                                               "thumbstick_default")));

      axes_ = mapping::resolve (layout, left, right);
    }

    void
    view_driver::
    idle () noexcept
    {
      axes_ = mapping::resolved_axes {};

      if (processor_)
        processor_->reset ();
    }

    bool
    view_driver::
    view_active (int client) const noexcept
    {
      if (Key_IsCatcherActive (client, KEYCATCH_MASK_ANY) &&
          UI_GetActiveMenu (client) != UIMENU_SCOREBOARD)
        return false;

      return (pm_flags (client) & PMF_FROZEN) == 0;
    }

    void
    view_driver::
    apply_move (int client, usercmd_s& cmd, float frame_time) noexcept
    {
      const float scale (diagonal_move_scale (axes_.forward, axes_.side));

      cmd.forwardmove = clamp_move (cmd.forwardmove +
        static_cast<int> (std::floor (axes_.forward * scale)));
      cmd.rightmove = clamp_move (cmd.rightmove +
        static_cast<int> (std::floor (axes_.side * scale)));

      if (last_weapon_hand (client) == WEAPON_HAND_LEFT)
      {
        const int b (cmd.buttons);
        cmd.buttons &= ~(CMD_BUTTON_ATTACK | CMD_BUTTON_THROW);

        if (b & CMD_BUTTON_ATTACK)
          cmd.buttons |= CMD_BUTTON_THROW;
        if (b & CMD_BUTTON_THROW)
          cmd.buttons |= CMD_BUTTON_ATTACK;
      }

      if (!view_active (client) || !ensure_processor ())
        return;

      const float engine_pitch_axis (read (dvars_.invert_pitch, false)
                                     ? axes_.pitch
                                     : -axes_.pitch);

      AimInput in {};
      AimOutput out {};
      in.deltaTime = frame_time;
      in.deltaTimeScaled = client_frame_time ();
      in.pitch = view_pitch (client);
      in.pitchAxis = engine_pitch_axis;
      in.pitchMax = max_pitch_speed (client);
      in.yaw = view_yaw (client);
      in.yawAxis = -axes_.yaw;
      in.yawMax = max_yaw_speed (client);
      in.forwardAxis = axes_.forward;
      in.rightAxis = axes_.side;
      in.buttons = cmd.buttons;
      in.localClientNum = client;

      aim_assist_begin (in, out);

      const AimAssistGlobals& aa (aaGlobArray[client]);

      const bool melee_steering (
        aa.initialized && aa.autoMeleeState == Game::AIM_MELEE_STATE_UPDATING);

      aim_frame_input fi;
      fi.look = melee_steering ? stick_vector {}
                               : stick_vector {axes_.yaw, axes_.pitch};
      fi.ads_lerp = aa.initialized ? aa.adsLerp : 0.0f;
      fi.fov_scale = aa.initialized ? aa.fovTurnRateScale : 1.0f;
      fi.sensitivity = read (dvars_.view_sensitivity, 1.0f);
      fi.scale_view_axis = read (dvars_.scale_view_axis, true);
      fi.invert_pitch = read (dvars_.invert_pitch, false);
      fi.dt = seconds {frame_time};

      const bool assist_allowed (read (dvars_.aim_assist_enabled, true));

      if (aa.initialized && assist_allowed &&
          read (dvars_.slowdown_enabled, true) &&
          read (dvars_.gpad_slowdown_enabled, true) &&
          slowdown_active (aa.ps))
      {
        const float range (
          assist_range (aa, read (dvars_.aim_assist_range_scale, 1.0f)));

        const bool present (
          best_target (aa, range,
                       aa.tweakables.slowdownRegionWidth,
                       aa.tweakables.slowdownRegionHeight) != nullptr);

        fi.slowdown_yaw = slowdown_scale (
          present,
          read (dvars_.slowdown_yaw_scale, 0.4f),
          read (dvars_.slowdown_yaw_scale_ads, 0.5f),
          aa.adsLerp);

        fi.slowdown_pitch = using_offhand (aa.ps)
          ? 1.0f
          : slowdown_scale (present,
                            read (dvars_.slowdown_pitch_scale, 0.4f),
                            read (dvars_.slowdown_pitch_scale_ads, 0.5f),
                            aa.adsLerp);
      }

      if (max_yaw_speed (client) > 0.0f)
        fi.yaw_max = deg_per_s {max_yaw_speed (client)};
      if (max_pitch_speed (client) > 0.0f)
        fi.pitch_max = deg_per_s {max_pitch_speed (client)};

      const aim_frame_output o (processor_->process (fi));

      out.pitch -= o.pitch_delta.value;
      out.yaw -= o.yaw_delta.value;

      aim_assist_end (in, out);

      if (aa.initialized)
      {
        aim_frame_output l;
        apply_lock_on (client, in, l);

        out.pitch -= l.pitch_delta.value;
        out.yaw -= l.yaw_delta.value;
      }

      view_pitch (client) = out.pitch;
      view_yaw (client) = out.yaw;
      cmd.meleeChargeYaw = out.meleeChargeYaw;
      cmd.meleeChargeDist = out.meleeChargeDist;
    }

    void
    view_driver::
    apply_lock_on (int client,
                   const AimInput& in,
                   aim_frame_output& o) noexcept
    {
      AimAssistGlobals& aa (aaGlobArray[client]);

      const int previous (aa.lockOnTargetEnt);
      aa.lockOnTargetEnt = Game::AIM_TARGET_INVALID;

      if (!read (dvars_.aim_assist_enabled, true) ||
          !read (dvars_.lockon_enabled, true) ||
          !read (dvars_.gpad_lockon_enabled, true))
        return;

      // Note that on x86 we also leave the target alone while auto aim is
      // active. x64 compiles auto aim out, so there is nothing to wait for
      // here.
      //
      if (using_offhand (aa.ps) ||
          aa.autoMeleeState == Game::AIM_MELEE_STATE_UPDATING)
        return;

      if (aa.ps.weapIndex == 0)
        return;

      const WeaponDef* const wd (
        BG_GetWeaponDef (static_cast<unsigned> (aa.ps.weapIndex)));

      if (wd == nullptr || wd->requireLockonToFire)
        return;

      const float threshold (read (dvars_.lockon_deflection, 0.05f));

      if (threshold > std::fabs (in.pitchAxis) &&
          threshold > std::fabs (in.yawAxis) &&
          threshold > std::fabs (in.rightAxis))
        return;

      const float range (
        assist_range (aa, read (dvars_.aim_assist_range_scale, 1.0f)));

      const AimScreenTarget* t (
        prev_or_best_target (aa, range,
                             aa.tweakables.lockOnRegionWidth,
                             aa.tweakables.lockOnRegionHeight,
                             previous));

      if (t == nullptr || !(t->distSqr > 0.0f))
        return;

      aa.lockOnTargetEnt = t->entIndex;

      lock_on_target lt;
      lt.target_velocity = {t->velocity[0], t->velocity[1], t->velocity[2]};
      lt.player_velocity = {aa.ps.velocity[0], aa.ps.velocity[1],
                            aa.ps.velocity[2]};
      lt.view_yaw_axis = {-aa.viewAxis[1][0], -aa.viewAxis[1][1],
                          -aa.viewAxis[1][2]};
      lt.view_pitch_axis = {aa.viewAxis[2][0], aa.viewAxis[2][1],
                            aa.viewAxis[2][2]};
      lt.distance = std::sqrt (t->distSqr);

      lock_on_params lp;
      lp.yaw_strength = read (dvars_.lockon_strength, 0.6f);
      lp.pitch_strength = read (dvars_.lockon_pitch_strength, 0.6f);

      const aim_frame_output l (lock_on (lt, lp, seconds {in.deltaTime}));

      o.yaw_delta = o.yaw_delta + l.yaw_delta;
      o.pitch_delta = o.pitch_delta + l.pitch_delta;
    }

    void
    view_driver::
    apply_remote_move (int, usercmd_s& cmd) noexcept
    {
      const float sensitivity (read (dvars_.view_sensitivity, 1.0f));

      cmd.remoteControlAngles[0] = clamp_move (
        cmd.remoteControlAngles[0] +
        static_cast<int> (std::lround (-(axes_.forward + axes_.pitch) *
                                       move_scale * sensitivity)));

      cmd.remoteControlAngles[1] = clamp_move (
        cmd.remoteControlAngles[1] +
        static_cast<int> (std::lround (-(axes_.side + axes_.yaw) *
                                       move_scale * sensitivity)));
    }

    void
    view_driver::
    apply_location_selection (int client) noexcept
    {
      Game::cg_s* const cg (Game::CL_GetLocalClientGlobals (client));

      if (cg == nullptr)
        return;

      const float frame_time (static_cast<float> (cg->frametime) * 0.001f);

      const float aspect (cg->compassMapWorldSize[1] != 0.0f
                          ? cg->compassMapWorldSize[0] / cg->compassMapWorldSize[1]
                          : 1.0f);

      float up (axes_.forward);
      float right (axes_.side);

      const float magnitude (up * up + right * right);

      if (magnitude > 1.0f)
      {
        const float m (std::sqrt (magnitude));
        up /= m;
        right /= m;
      }

      if (cursor_speed_ == nullptr)
        cursor_speed_ = Dvar_FindVar ("cg_mapLocationSelectionCursorSpeed");

      const float speed (read (cursor_speed_, 100.0f));

      cg->selectedLocation[0] += right * speed * frame_time;
      cg->selectedLocation[1] -= up * aspect * speed * frame_time;

      if ((cg->predictedPlayerState.locationSelectionInfo & 0x80) != 0 &&
          (axes_.pitch != 0.0f || axes_.yaw != 0.0f))
      {
        Game::vec2_t v {axes_.pitch, -axes_.yaw};

        cg->selectedLocationAngle =
          Game::AngleNormalize360 (Game::vectoryaw (&v));
        cg->selectedAngleLocation[0] = cg->selectedLocation[0];
        cg->selectedAngleLocation[1] = cg->selectedLocation[1];
      }
      else
      {
        cg->selectedAngleLocation[0] = cg->selectedLocation[0];
        cg->selectedAngleLocation[1] = cg->selectedLocation[1];
      }
    }
  }
}
