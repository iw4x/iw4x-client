#include "Buttons.hpp"
#include "Bindings.hpp"

namespace Components
{
  namespace
  {
    constexpr int ACTION_SLOT_COUNT = 4;

    // cl_freelook, which -mlook checks before it centers the view.
    //
    const auto& cl_freelook = *reinterpret_cast<Game::dvar_t* const*>(0x140D02EA8);

    // Note that x64 only keeps the buttons and the stance for the first
    // local client, and the view angles likewise. IW4x has no other local
    // client anyway, so every command here uses the first one.
    //
    Game::kbutton_t* Button(const Game::buttons_t button)
    {
      return &Game::playersKb[button];
    }

    Game::clientActive_t& Client()
    {
      return Game::clients[0];
    }

    // Whether we are connected to a server, that is, cls.state is at least
    // CA_CONNECTED. Most commands that change the stance and the aim require
    // it.
    //
    bool Connected()
    {
      return Game::clientUIActives[0].connectionState >= Game::CA_CONNECTED;
    }

    // Whether prone is held down. Crouch (+movedown) counts as well. Either
    // way the stance commands leave the stance alone.
    //
    bool StanceButtonHeld()
    {
      return Button(Game::KB_PRONE)->active || Button(Game::KB_DOWN)->active;
    }

    // Tell the server that we ran the command, the way x86's
    // Cmd_ExecuteString() does. That is, by the command's name along with
    // its arguments but without the last two, which are the key and the
    // time. x64 sends the binding with that name, which we then turn back
    // into the x86 form on the way out (see Compatibility).
    //
    void Notify(const Command::Params* params)
    {
      std::string name(params->get(0));

      for (auto i = 1; i < params->size() - 2; ++i)
      {
        name += ' ';
        name += params->get(i);
      }

      if (const auto binding = Bindings::Find(name.data()))
      {
        Utils::Hook::Call<void(int, int)>(0x1400F8740)(0, binding); // CL_AddBindingNotify
      }
    }

    // Register the command unless IW4 has it already (chatmodepublic and
    // chatmodeteam, for example, which x64 kept).
    //
    void Add(const char* name, const std::function<void(const Command::Params*)>& callback)
    {
      if (Command::Find(name))
      {
        return;
      }

      Command::Add(name, [callback](const Command::Params* params)
      {
        Notify(params);
        callback(params);
      });
    }

    void Add(const char* name, void(*callback)())
    {
      Add(name, [callback](const Command::Params*)
      {
        callback();
      });
    }

    // Return the zero-based slot of +actionslot and -actionslot. If there
    // isn't a valid one, then say why and return nothing.
    //
    std::optional<int> ActionSlot(const Command::Params* params)
    {
      if (params->size() < 2)
      {
        Game::Com_Printf(Game::CON_CHANNEL_DONT_FILTER, "USAGE: +/-actionslot <number>\n");
        return {};
      }

      const auto slot = std::atoi(params->get(1));

      if (slot < 1 || slot > ACTION_SLOT_COUNT)
      {
        Game::Com_Printf(Game::CON_CHANNEL_DONT_FILTER, "+/-actionslot; number given is out of range.  Was %i, expected 1 thru %i.\n", slot, ACTION_SLOT_COUNT);
        return {};
      }

      return slot - 1;
    }

    void SpeedThrowDown()
    {
      if (Connected())
      {
        Client().usingAds = false;
        Game::IN_KeyDown(Button(Game::KB_SPEED));
      }

      Game::IN_KeyDown(Button(Game::KB_THROW));
    }

    void SpeedThrowUp()
    {
      if (Connected())
      {
        Client().usingAds = false;
        Game::IN_KeyUp(Button(Game::KB_SPEED));
      }

      Game::IN_KeyUp(Button(Game::KB_THROW));
    }

    void ToggleAdsThrowDown()
    {
      if (Connected())
      {
        Client().usingAds = !Client().usingAds;
      }

      Game::IN_KeyDown(Button(Game::KB_THROW));
    }

    // Holding +stance crouches, and letting go of it returns to standing if
    // that's where we were when it went down.
    //
    void StanceDown()
    {
      if (StanceButtonHeld() || !Connected())
      {
        return;
      }

      auto& client = Client();

      client.stanceHeld = true;
      client.stancePosition = client.stance;
      client.stanceTime = *Game::com_frameTime;
      client.stance = Game::CL_STANCE_CROUCH;
    }

    void StanceUp()
    {
      if (StanceButtonHeld() || !Connected())
      {
        return;
      }

      auto& client = Client();

      if (client.stanceHeld && client.stancePosition == Game::CL_STANCE_CROUCH)
      {
        client.stance = Game::CL_STANCE_STAND;
      }

      client.stanceHeld = false;
    }

    // Stand up. If we are standing already, then jump.
    //
    void GoStandDown()
    {
      if (!Connected())
      {
        return;
      }

      Game::IN_KeyDown(Button(Game::KB_ANYUP));

      auto& client = Client();

      if (client.stance == Game::CL_STANCE_STAND)
      {
        Game::IN_KeyDown(Button(Game::KB_UP));
      }
      else if (!StanceButtonHeld())
      {
        client.stance = Game::CL_STANCE_STAND;
      }
    }

    void GoStandUp()
    {
      if (!Connected())
      {
        return;
      }

      Game::IN_KeyUp(Button(Game::KB_ANYUP));
      Game::IN_KeyUp(Button(Game::KB_UP));
    }

    void CenterView()
    {
      if (!Connected())
      {
        return;
      }

      auto& client = Client();
      client.clViewangles[0] = -client.snap.ps.delta_angles[0];
    }

    void MLookUp()
    {
      if (!Connected())
      {
        return;
      }

      Button(Game::KB_MLOOK)->active = false;

      if (!cl_freelook->current.enabled)
      {
        CenterView();
      }
    }

    // Note that x86 presses +talk even when voice chat isn't allowed. x64
    // says so instead (see above for why we go by x64).
    //
    void TalkDown()
    {
      if (!Utils::Hook::Call<bool()>(0x140267EC0)()) // Live_IsVoiceChatAllowed
      {
        Utils::Hook::Call<void(int, const char*)>(0x1400D6290)(0, Game::UI_SafeTranslateString("XBOXLIVE_VOICECHATDISABLED")); // CG_GameMessage
        return;
      }

      Game::IN_KeyDown(Button(Game::KB_TALK));
    }

    // The stance toggles do nothing while prone is held down, and likewise
    // crouch.
    //
    void SetStance(const Game::StanceState stance)
    {
      if (!StanceButtonHeld())
      {
        Client().stance = stance;
      }
    }

    void ToggleStance(const Game::StanceState stance)
    {
      SetStance(Client().stance != stance ? stance : Game::CL_STANCE_STAND);
    }
  }

  Buttons::Buttons()
  {
    if (Dedicated::IsEnabled()) return;

    // The commands that only press and release their button.
    //
    struct Pair
    {
      const char* down;
      const char* up;
      Game::buttons_t button;
    };

    constexpr Pair pairs[] =
    {
      {"+attack", "-attack", Game::KB_ATTACK},
      {"+melee", "-melee", Game::KB_MELEE},
      {"+frag", "-frag", Game::KB_FRAG},
      {"+smoke", "-smoke", Game::KB_OFFHANDSECONDARY},
      {"+usereload", "-usereload", Game::KB_USE_RELOAD},
      {"+forward", "-forward", Game::KB_FORWARD},
      {"+back", "-back", Game::KB_BACK},
      {"+moveleft", "-moveleft", Game::KB_MOVELEFT},
      {"+moveright", "-moveright", Game::KB_MOVERIGHT},
      {"+movedown", "-movedown", Game::KB_DOWN},
      {"+left", "-left", Game::KB_LEFT},
      {"+right", "-right", Game::KB_RIGHT},
      {"+lookup", "-lookup", Game::KB_LOOKUP},
      {"+lookdown", "-lookdown", Game::KB_LOOKDOWN},
      {"+strafe", "-strafe", Game::KB_STRAFE},
      {"+holdbreath", "-holdbreath", Game::KB_BREATH},
      {"+activate", "-activate", Game::KB_ACTIVATE},
      {"+reload", "-reload", Game::KB_RELOAD},
      {"+prone", "-prone", Game::KB_PRONE},
      {"+sprint", "-sprint", Game::KB_SPRINT},
    };

    for (const auto& pair : pairs)
    {
      const auto button = pair.button;

      Add(pair.down, [button](const Command::Params*)
      {
        Game::IN_KeyDown(Button(button));
      });

      Add(pair.up, [button](const Command::Params*)
      {
        Game::IN_KeyUp(Button(button));
      });
    }

    // Hold breath and sprint share a button on the controller.
    //
    Add("+breath_sprint", []
    {
      Game::IN_KeyDown(Button(Game::KB_BREATH));
      Game::IN_KeyDown(Button(Game::KB_SPRINT));
    });

    Add("-breath_sprint", []
    {
      Game::IN_KeyUp(Button(Game::KB_BREATH));
      Game::IN_KeyUp(Button(Game::KB_SPRINT));
    });

    Add("+speed_throw", SpeedThrowDown);
    Add("-speed_throw", SpeedThrowUp);

    Add("+toggleads_throw", ToggleAdsThrowDown);
    Add("-toggleads_throw", []
    {
      Game::IN_KeyUp(Button(Game::KB_THROW));
    });

    Add("+stance", StanceDown);
    Add("-stance", StanceUp);

    Add("+gostand", GoStandDown);
    Add("-gostand", GoStandUp);

    Add("+mlook", []
    {
      Button(Game::KB_MLOOK)->active = true;
    });

    Add("-mlook", MLookUp);

    Add("+talk", TalkDown);
    Add("-talk", []
    {
      Game::IN_KeyUp(Button(Game::KB_TALK));
    });

    Add("+actionslot", [](const Command::Params* params)
    {
      if (const auto slot = ActionSlot(params))
      {
        Utils::Hook::Call<void(int, int)>(0x1400C0060)(0, *slot); // CG_ActionSlotDown
      }
    });

    Add("-actionslot", [](const Command::Params* params)
    {
      if (const auto slot = ActionSlot(params))
      {
        Utils::Hook::Call<void(int, int)>(0x1400C0200)(0, *slot); // CG_ActionSlotUp
      }
    });

    Add("weapnext", []
    {
      Utils::Hook::Call<void(int, bool)>(0x1400C2830)(0, true); // CG_CycleWeapon
    });

    Add("weapprev", []
    {
      Utils::Hook::Call<void(int, bool)>(0x1400C2830)(0, false); // CG_CycleWeapon
    });

    Add("+scores", []
    {
      Utils::Hook::Call<void(int)>(0x1400D0660)(0); // CG_ScoresDown
    });

    Add("-scores", []
    {
      Utils::Hook::Call<void(int)>(0x1400D06F0)(0); // CG_ScoresUp
    });

    Add("centerview", CenterView);

    Add("togglecrouch", []
    {
      ToggleStance(Game::CL_STANCE_CROUCH);
    });

    Add("toggleprone", []
    {
      ToggleStance(Game::CL_STANCE_PRONE);
    });

    Add("gocrouch", []
    {
      SetStance(Game::CL_STANCE_CROUCH);
    });

    Add("goprone", []
    {
      SetStance(Game::CL_STANCE_PRONE);
    });

    Add("toggleads", []
    {
      if (Connected())
      {
        Client().usingAds = !Client().usingAds;
      }
    });

    Add("leaveads", []
    {
      if (Connected())
      {
        Client().usingAds = false;
      }
    });

    // x86 has no togglemenu, which is only a binding on x64. But our
    // controller binds start to it, and there is no harm in typing it into
    // the console as well. Note that we leave out pause, whose binding does
    // nothing on x64.
    //
    Add("togglemenu", []
    {
      Utils::Hook::Call<void(int)>(0x1400FDA80)(0); // UI_ToggleMenu
    });
  }
}
