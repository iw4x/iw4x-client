#include "Key.hpp"

#include "../Types.hpp"

#include <cstring>
#include <algorithm>

#include "../Aim/Deadzone.hpp"
#include "../Mapping/Physical.hpp"

namespace Controller
{
  namespace engine
  {
    using mapping::engine_key;

    namespace
    {
      constexpr char loc_sel_cancel_command[] {"+actionslot 4"};
      constexpr char loc_sel_confirm_command[] {"+attack"};

      constexpr char sprint_commands[][16] {"+breath_sprint", "+sprint"};

      constexpr unsigned ads_sprint_hold {600};

      constexpr char ads_command[] {"+speed_throw"};

      // How far up the sight has to be for us to consider the player aiming.
      // A held or toggled sight settles at 1 while a released one starts to
      // drop straight away, so a click right after letting go still sprints.
      //
      // @@ 0.99 is a guess. Maybe some weapon's sight never quite makes it to
      //    1, in which case the lock would quietly do nothing.
      //
      constexpr float ads_engaged {0.99f};

      struct button_key
      {
        button physical;
        engine_key key;
      };

      constexpr button_key button_keys[] {
        {button::face_west,  engine_key::button_x},
        {button::face_south, engine_key::button_a},
        {button::face_east,  engine_key::button_b},
        {button::face_north, engine_key::button_y},
        {button::l2,         engine_key::button_ltrig},
        {button::r2,         engine_key::button_rtrig},
        {button::l1,         engine_key::button_lshldr},
        {button::r1,         engine_key::button_rshldr},
        {button::start,      engine_key::button_start},
        {button::back,       engine_key::button_back},
        {button::l3,         engine_key::button_lstick},
        {button::r3,         engine_key::button_rstick},
        {button::dpad_up,    engine_key::dpad_up},
        {button::dpad_down,  engine_key::dpad_down},
        {button::dpad_left,  engine_key::dpad_left},
        {button::dpad_right, engine_key::dpad_right},
      };

      struct menu_key
      {
        engine_key controller;
        int keyboard;
      };

      constexpr menu_key menu_keys[] {
        {engine_key::button_a,     K_ENTER},
        {engine_key::button_start, K_ENTER},
        {engine_key::button_b,     K_ESCAPE},
        {engine_key::button_back,  K_ESCAPE},
        {engine_key::dpad_up,      K_UPARROW},
        {engine_key::apad_up,      K_UPARROW},
        {engine_key::rstick_up,    K_UPARROW},
        {engine_key::dpad_down,    K_DOWNARROW},
        {engine_key::apad_down,    K_DOWNARROW},
        {engine_key::rstick_down,  K_DOWNARROW},
        {engine_key::dpad_left,    K_LEFTARROW},
        {engine_key::apad_left,    K_LEFTARROW},
        {engine_key::rstick_left,  K_LEFTARROW},
        {engine_key::dpad_right,   K_RIGHTARROW},
        {engine_key::apad_right,   K_RIGHTARROW},
        {engine_key::rstick_right, K_RIGHTARROW},

        // The PC menus put on F1 and F2 what the console menus put on Y and
        // X: game summary, clearing killstreaks and viewing challenges.
        //
        {engine_key::button_y,     K_F1},
        {engine_key::button_x,     K_F2},
      };

      bool
      handles_key (const Game::ItemKeyHandler* h, int key) noexcept
      {
        for (; h != nullptr; h = h->next)
          if (h->key == key)
            return true;

        return false;
      }

      // Whether the focused menu, or its focused item, has a handler of its
      // own for this key, as the lobby has for the D-pad. Such a key is passed
      // through as it is rather than as the keyboard key it stands for.
      //
      bool
      focused_menu_handles (int key) noexcept
      {
        const Game::menuDef_t* const menu (Menu_GetFocused (uiContext));

        if (menu == nullptr)
          return false;

        if (handles_key (menu->onKey, key))
          return true;

        constexpr int visible (0x4);
        constexpr int focused (0x2);

        for (int i (0); i != menu->itemCount; ++i)
        {
          const Game::itemDef_s* const item (menu->items[i]);
          const int flags (item->window.dynamicFlags[0]);

          if ((flags & visible) != 0 && (flags & focused) != 0 &&
              handles_key (item->onKey, key))
            return true;
        }

        return false;
      }

      bool
      is_dpad (engine_key k) noexcept
      {
        return k >= engine_key::dpad_up && k <= engine_key::dpad_right;
      }

      bool
      is_stick_key (engine_key k) noexcept
      {
        return (k >= engine_key::apad_up && k <= engine_key::apad_right) ||
               (k >= engine_key::rstick_up && k <= engine_key::rstick_right);
      }

      bool
      is_scroll_key (engine_key k) noexcept
      {
        return is_dpad (k) || is_stick_key (k);
      }

      bool
      repeats_while_held (button b) noexcept
      {
        switch (b)
        {
          case button::dpad_up:
          case button::dpad_down:
          case button::dpad_left:
          case button::dpad_right:
          case button::l2:
          case button::r2:
            return true;

          default:
            return false;
        }
      }

      const char*
      command_for (engine_key k) noexcept
      {
        return key_binding (playerKeys[local_client], static_cast<int> (k));
      }

      bool
      command_is (const char* command, const char* name) noexcept
      {
        return command != nullptr && std::strcmp (command, name) == 0;
      }

      bool
      is_sprint (const char* command) noexcept
      {
        for (const char* name: sprint_commands)
        {
          if (command_is (command, name))
            return true;
        }

        return false;
      }

      engine_key
      stick_key (stick which, bool horizontal, bool positive) noexcept
      {
        const mapping::stick_direction d (
          horizontal
          ? (positive ? mapping::stick_direction::right
                      : mapping::stick_direction::left)
          : (positive ? mapping::stick_direction::up
                      : mapping::stick_direction::down));

        return mapping::to_engine_key (mapping::apad_input {which, d});
      }

      bool
      sprint_button_up_wanted () noexcept
      {
        Game::cg_s* const cg (Game::CL_GetLocalClientGlobals (local_client));

        return cg != nullptr &&
               cg->predictedPlayerState.sprintState.sprintButtonUpRequired != 0;
      }

      // Spectating, the console moves to the next player with B and the
      // previous one with A, where the PC game looks at the fire and aim
      // buttons. Give B and A those commands while the player can cycle.
      //
      bool
      spectator_can_cycle () noexcept
      {
        Game::cg_s* const cg (Game::CL_GetLocalClientGlobals (local_client));

        return cg != nullptr &&
               (cg->predictedPlayerState.otherFlags & Game::POF_SPEC_ALLOW_CYCLE) != 0;
      }

      const char*
      spectator_command (engine_key k) noexcept
      {
        if (!spectator_can_cycle ())
          return nullptr;

        switch (k)
        {
          case engine_key::button_b: return "+attack";
          case engine_key::button_a: return "+speed_throw";
          default:                   return nullptr;
        }
      }

      float
      ads_lerp () noexcept
      {
        const AimAssistGlobals& aa (aaGlobArray[local_client]);

        return aa.initialized ? aa.adsLerp : 0.0f;
      }

      // Return true if a controller key bound to ADS is held.
      //
      // Note that this is what the player is asking for, not what the weapon
      // is doing. The sight may well still be on its way up, and we want the
      // lock in place by the time it gets there.
      //
      // Note also that we only look at the controller keys. Input is either
      // the controller or the keyboard and mouse, never both at once. Some
      // players would like to mix them, but between aim assist being up for
      // grabs and the other edge cases that brings, the answer is no for now.
      // If that ever changes, then the mouse's ADS key belongs here too.
      //
      bool
      ads_key_held () noexcept
      {
        const PlayerKeyState& ks (playerKeys[local_client]);

        for (const engine_key k: mapping::keys ())
        {
          if (ks.keys[static_cast<int> (k)].down != 0 &&
              command_is (command_for (k), ads_command))
            return true;
        }

        return false;
      }

      // Return true if the player is aiming down sight. They can either hold
      // ADS or toggle it (+toggleads_throw), and the latter leaves no key down
      // for us to look at. So for that we go by how far up the sight is.
      //
      bool
      aiming () noexcept
      {
        // Nobody is getting into a gunfight in a menu, and the bind menu in
        // particular needs the very click that it is capturing. Note also that
        // adsLerp is frozen while a menu is up, so it could well be reporting
        // an aim that is long gone.
        //
        if (Key_IsCatcherActive (local_client, KEYCATCH_UI))
          return false;

        return ads_key_held () || ads_lerp () >= ads_engaged;
      }
    }

    key_dispatcher::
    key_dispatcher (const context& ctx, const dvars& d)
      : ctx_ (ctx), dvars_ (d)
    {
    }

    void
    key_dispatcher::
    set_in_use (bool v) noexcept
    {
      if (in_use_ == v)
        return;

      in_use_ = v;

      if (dvars_.in_use != nullptr)
        Dvar_SetBool (dvars_.in_use, v);

      ctx_.report (severity::info, facility::engine, errc::none,
                   v ? "input source: controller"
                     : "input source: keyboard and mouse");
    }

    unsigned
    key_dispatcher::
    release_delay () const noexcept
    {
      if (!read (dvars_.release_delay_enabled, true))
        return 0;

      const unsigned floor_ms (
        static_cast<unsigned> (std::max (0, read (dvars_.release_delay, 50))));

      const float scale (read (dvars_.release_delay_scale, 3.5f));

      if (!(scale > 0.0f))
        return floor_ms;

      const int ping (std::max (0, Game::clients[local_client].snap.ping));
      const unsigned scaled (
        static_cast<unsigned> (static_cast<float> (ping) * scale));

      return std::min (std::max (floor_ms, scaled), 2000u);
    }

    bool
    key_dispatcher::
    defers_release (engine_key k) const noexcept
    {
      if (release_delay () == 0 &&
          read (dvars_.release_grace, 75) <= 0)
        return false;

      const bool sprint (is_sprint (command_for (k)));

      if (sprint && sprint_button_up_wanted ())
        return false;

      if (!read (dvars_.release_delay_sprint_only, true))
        return true;

      return sprint;
    }

    void
    key_dispatcher::
    note_other_input () noexcept
    {
      set_in_use (false);
    }

    void
    key_dispatcher::
    dispatch (const canonical_sample& s) noexcept
    {
      const unsigned time (static_cast<unsigned> (Sys_Milliseconds ()));

      aim::deadzone_params dz {
        aim::magnitude {read (dvars_.stick_deadzone_min, 0.2f)},
        aim::magnitude {read (dvars_.stick_deadzone_max, 0.01f)},
        aim::magnitude {read (dvars_.stick_anti_deadzone, 0.0f)},
        stick_deadzone_mode (dvars_)};

      std::string why;

      if (!aim::validate (dz, why))
      {
        if (!reported_deadzone_)
        {
          reported_deadzone_ = true;
          ctx_.report (severity::warning, facility::mapping, errc::calibration_invalid,
                       "gpad_stick_deadzone_min/max rejected (" + why +
                       "); using defaults for the analog pad keys");
        }

        dz = aim::deadzone_params {aim::magnitude {0.2f},
                                   aim::magnitude {0.01f},
                                   aim::magnitude {0.0f},
                                   dz.mode};
      }

      const stick_vector left (
        aim::apply (dz, s.sticks[static_cast<size_t> (stick::left)].calibrated));
      const stick_vector right (
        aim::apply (dz, s.sticks[static_cast<size_t> (stick::right)].calibrated));

      const float trigger_deadzone (read (dvars_.button_deadzone, 0.13f));
      const float trigger_margin (
        read (dvars_.button_deadzone_hysteresis, default_trigger_release_margin));

      const float lt (s.triggers[static_cast<size_t> (trigger_side::left)].normalized);
      const float rt (s.triggers[static_cast<size_t> (trigger_side::right)].normalized);

      const auto trigger_down = [&] (trigger_side side, float v) noexcept
      {
        const size_t i (static_cast<size_t> (side));

        const float engage (std::max (trigger_deadzone, engage_[i]));
        const float release (
          std::max (trigger_deadzone, engage - trigger_margin));

        trigger_held_[i] =
          v > 0.0f && v >= (trigger_held_[i] ? release : engage);

        return trigger_held_[i];
      };

      const bool lt_down (trigger_down (trigger_side::left, lt));
      const bool rt_down (trigger_down (trigger_side::right, rt));

      button_set buttons (s.buttons);
      buttons.set (button::l2, lt_down);
      buttons.set (button::r2, rt_down);

      if (left.x != 0.0f || left.y != 0.0f ||
          right.x != 0.0f || right.y != 0.0f ||
          lt_down || rt_down)
        set_in_use (true);

      const float axis[axis_count] {right.x, right.y, left.x, left.y};

      const float pressed (read (dvars_.stick_pressed, 0.4f));
      const float hysteresis (read (dvars_.stick_pressed_hysteresis, 0.1f));

      for (size_t i (0); i != axis_count; ++i)
      {
        for (size_t end (0); end != 2; ++end)
        {
          const bool positive (end == 1);

          was_deflected_[i][end] = deflected_[i][end];
          deflected_[i][end] = mapping::axis_deflected (axis[i],
                                                        positive,
                                                        was_deflected_[i][end],
                                                        pressed,
                                                        hysteresis);
        }
      }

      dispatch_apad (time);
      dispatch_buttons (buttons, time);

      buttons_ = buttons;
    }

    void
    key_dispatcher::
    tick () noexcept
    {
      dispatch_buttons (buttons_, static_cast<unsigned> (Sys_Milliseconds ()));
    }

    void
    key_dispatcher::
    dispatch_apad (unsigned time) noexcept
    {
      for (size_t i (0); i != axis_count; ++i)
      {
        const stick which (i < 2 ? stick::right : stick::left);
        const bool horizontal ((i % 2) == 0);

        const engine_key pos (stick_key (which, horizontal, true));
        const engine_key neg (stick_key (which, horizontal, false));

        const bool pos_now (deflected_[i][1]);
        const bool neg_now (deflected_[i][0]);
        const bool pos_was (was_deflected_[i][1]);
        const bool neg_was (was_deflected_[i][0]);

        if (pos_now)
          emit (pos, pos_was ? key_event::repeated : key_event::pressed, time);
        else if (neg_now)
          emit (neg, neg_was ? key_event::repeated : key_event::pressed, time);
        else if (pos_was)
          emit (pos, key_event::released, time);
        else if (neg_was)
          emit (neg, key_event::released, time);
      }
    }

    void
    key_dispatcher::
    update_ads () noexcept
    {
      const float ads (ads_lerp ());

      ads_lowering_ = ads > 0.0f &&
                      (ads == ads_lerp_ ? ads_lowering_ : ads < ads_lerp_);

      ads_lerp_ = ads;
    }

    void
    key_dispatcher::
    dispatch_buttons (const button_set& current, unsigned time) noexcept
    {
      update_ads ();

      const unsigned delay (release_delay ());
      const unsigned grace (
        static_cast<unsigned> (std::max (0, read (dvars_.release_grace, 75))));

      for (const button_key& m: button_keys)
      {
        const size_t index (static_cast<size_t> (m.physical));

        const bool now (current.down (m.physical));
        const bool was (buttons_.down (m.physical));

        if (now && !was)
        {
          if (swallow_stick_click (m.physical, m.key))
            continue;

          deferred_.set (m.physical, false);
          pressed_at_[index] = time;

          emit_button (m.key, key_event::pressed, time);
        }
        else if (now && repeats_while_held (m.physical))
          emit_button (m.key, key_event::repeated, time);
        else if (!now && was)
        {
          if (swallowed_.down (m.physical))
          {
            swallowed_.set (m.physical, false);
            continue;
          }

          if (defers_release (m.key))
          {
            released_at_[index] = time;
            deferred_.set (m.physical, true);
            emit_button (m.key, key_event::repeated, time);
            continue;
          }

          emit_button (m.key, key_event::released, time);
        }
        else if (!now && deferred_.down (m.physical))
        {
          const bool expired (time - pressed_at_[index] >= delay &&
                              time - released_at_[index] >= grace);

          const bool lowering (is_sprint (command_for (m.key)) &&
                               ads_lowering_ &&
                               time - released_at_[index] < ads_sprint_hold);

          if (!defers_release (m.key) || (expired && !lowering))
          {
            deferred_.set (m.physical, false);
            emit_button (m.key, key_event::released, time);
          }
          else
            emit_button (m.key, key_event::repeated, time);
        }
      }
    }

    bool
    key_dispatcher::
    swallow_stick_click (button b, engine_key k) noexcept
    {
      // A thumb that is busy aiming tends to press the click under it by
      // accident, and sprint then drops the sight, which can easily cost the
      // player the fight. So, if they asked for it, we ignore a stick click
      // bound to sprint while they are aiming. Whatever else a stick click
      // may be bound to (stance, jump, etc) we leave alone.
      //
      if (b != button::l3 && b != button::r3)
        return false;

      if (!read (dvars_.ads_sprint_lock, false))
        return false;

      // If we are still holding back the release of an earlier press, then
      // as far as the game is concerned the button is down. Swallowing this
      // press would leave that release hanging, so let it through.
      //
      if (deferred_.down (b))
        return false;

      if (!is_sprint (command_for (k)) || !aiming ())
        return false;

      // Whatever became of the click, the player did touch the controller.
      // So keep the glyphs from flipping over to the keyboard.
      //
      set_in_use (true);

      swallowed_.set (b, true);
      return true;
    }

    void
    key_dispatcher::
    emit_button (engine_key k, key_event e, unsigned time) noexcept
    {
      set_in_use (true);

      if (Key_IsCatcherActive (local_client, KEYCATCH_UI))
        reset_scroll (k, e == key_event::pressed, time);

      emit (k, e, time);
    }

    void
    key_dispatcher::
    emit (engine_key k, key_event e, unsigned time) noexcept
    {
      const int key (static_cast<int> (k));
      const bool down (e != key_event::released);

      PlayerKeyState& ks (playerKeys[local_client]);
      ks.keys[key].down = down ? 1 : 0;

      if (down)
      {
        if (++ks.keys[key].repeats == 1)
          ++ks.anyKeyDown;
      }
      else if (ks.keys[key].repeats > 0)
      {
        ks.keys[key].repeats = 0;

        if (--ks.anyKeyDown < 0)
          ks.anyKeyDown = 0;
      }

      if (down && ignore_repeat (k, ks.keys[key].repeats, time))
        return;

      if (down && Key_IsCatcherActive (local_client, KEYCATCH_LOCATION_SELECTION))
      {
        const char* bound (command_for (k));

        if (k == engine_key::button_b ||
            command_is (bound, loc_sel_cancel_command))
          ks.locSelInputState = LOC_SEL_INPUT_CANCEL;
        else if (k == engine_key::button_a ||
                 command_is (bound, loc_sel_confirm_command))
          ks.locSelInputState = LOC_SEL_INPUT_CONFIRM;

        return;
      }

      if (UI_GetActiveMenu (local_client) == UIMENU_SCOREBOARD &&
          e == key_event::pressed &&
          scoreboard_key_event (k))
        return;

      ks.locSelInputState = LOC_SEL_INPUT_NONE;

      const char* binding (key_binding (ks, key));

      char cmd[1024];

      if (down)
      {
        if (Key_IsCatcherActive (local_client, KEYCATCH_UI))
        {
          menu_key_event (k, true);
          return;
        }

        // Only run the binding when the button goes down. The engine keeps
        // track of a held button itself and every command we run is also
        // sent to the server as a reliable command, so running it again on
        // each repeat quickly overflows the client's command buffer.
        //
        if (e == key_event::repeated)
          return;

        // Remember the command a spectator press ran, so that only it comes
        // back up on release. A press a menu took never gets here.
        //
        spectator_commands_[key] = spectator_command (k);

        if (spectator_commands_[key] != nullptr)
          binding = spectator_commands_[key];

        if (binding != nullptr)
        {
          if (binding[0] == '+')
          {
            sprintf_s (cmd, "%s %i %i\n", binding, key, time);
            Cbuf_AddText (local_client, cmd);
          }
          else
            Cbuf_InsertText (local_client, binding);
        }
      }
      else
      {
        if (spectator_commands_[key] != nullptr)
        {
          binding = spectator_commands_[key];
          spectator_commands_[key] = nullptr;
        }

        if (binding != nullptr && binding[0] == '+')
        {
          sprintf_s (cmd, "-%s %i %i\n", &binding[1], key, time);
          Cbuf_AddText (local_client, cmd);
        }

        if (Key_IsCatcherActive (local_client, KEYCATCH_UI))
          menu_key_event (k, false);
      }
    }

    bool
    key_dispatcher::
    ignore_repeat (engine_key k, int repeats, unsigned time) noexcept
    {
      if (Key_IsCatcherActive (local_client, KEYCATCH_UI) && is_scroll_key (k))
      {
        const int first (read (dvars_.menu_scroll_delay_first, 420));
        const int rest (read (dvars_.menu_scroll_delay_rest, 210));
        const int least (read (dvars_.menu_scroll_delay_min, 50));
        const int accel (read (dvars_.menu_scroll_accel_time, 1500));

        if (repeats == 1)
        {
          next_scroll_ = time + static_cast<unsigned> (first);
          return false;
        }

        if (time > next_scroll_)
        {
          int delay (rest);

          if (is_dpad (k) && accel > 0 && rest > least)
          {
            const int elapsed (static_cast<int> (time - scroll_hold_start_));
            const int t (std::min (elapsed, accel));

            delay = rest - (rest - least) * t / accel;
          }

          next_scroll_ = time + static_cast<unsigned> (delay);
          return false;
        }
      }

      return repeats > 1;
    }

    void
    key_dispatcher::
    reset_scroll (engine_key k, bool down, unsigned time) noexcept
    {
      if (!down)
      {
        scroll_hold_key_.reset ();
        return;
      }

      if (!is_scroll_key (k))
        return;

      if (is_dpad (k) && scroll_hold_key_ != k)
      {
        scroll_hold_start_ = time;
        scroll_hold_key_ = k;
      }

      next_scroll_ = time +
        static_cast<unsigned> (read (dvars_.menu_scroll_delay_first, 420));
    }

    void
    key_dispatcher::
    menu_key_event (engine_key k, bool down) noexcept
    {
      int key (static_cast<int> (k));

      if (*g_waitingForKey == 0 && !focused_menu_handles (key))
      {
        const auto m (std::ranges::find_if (menu_keys,
                                            [k] (const menu_key& m) { return m.controller == k; }));

        if (m == std::end (menu_keys))
          return;

        key = m->keyboard;
      }

      UI_KeyEvent (local_client, key, down ? 1 : 0);
    }

    bool
    key_dispatcher::
    scoreboard_key_event (engine_key k) noexcept
    {
      if (k == engine_key::dpad_up)
      {
        CG_ScrollScoreboardUp (local_client);
        return true;
      }

      if (k == engine_key::dpad_down)
      {
        CG_ScrollScoreboardDown (local_client);
        return true;
      }

      return false;
    }

    void
    key_dispatcher::
    set_trigger_engage (float left, float right) noexcept
    {
      engage_[static_cast<size_t> (trigger_side::left)] = left;
      engage_[static_cast<size_t> (trigger_side::right)] = right;
    }

    void
    key_dispatcher::
    release_all () noexcept
    {
      const unsigned time (static_cast<unsigned> (Sys_Milliseconds ()));
      const PlayerKeyState& ks (playerKeys[local_client]);

      for (const engine_key k: mapping::keys ())
      {
        if (ks.keys[static_cast<int> (k)].down != 0)
          emit (k, key_event::released, time);
      }

      buttons_ = button_set ();
      deferred_ = button_set ();
      swallowed_ = button_set ();
      trigger_held_ = {};
      ads_lerp_ = 0.0f;
      ads_lowering_ = false;
      pressed_at_ = {};
      released_at_ = {};
      deflected_ = {};
      was_deflected_ = {};
      scroll_hold_key_.reset ();
    }
  }
}
