#include "HudElemStrings.hpp"

#include <algorithm> // ranges::find(), ranges::find_if()

#include "GSC/Script.hpp"

using namespace std;

namespace Components
{
  namespace
  {
    // One of our two kinds of elements (see the header).
    //
    // On the wire it has x86's type (HE_TYPE_MAPNAME and HE_TYPE_GAMETYPE)
    // and the value that x86's method gives it. Nothing reads the value, and
    // why x86 sets the gametype's to 22 we don't know (that it is also the
    // gametype's configstring might be a coincidence). But the
    // value goes over the wire, and the deltas are against the elements as
    // they went out. So we have to put back exactly what x86 sends.
    //
    struct kind
    {
      int   wire_type;
      float wire_value;
      float value;        // Our value for the player name element.
      int   configstring; // The string that the element shows.
    };

    const kind kinds[] =
    {
      {4, 0.0f,  -1.0f, Game::CS_VOTE_MAPNAME},
      {5, 22.0f, -2.0f, Game::CS_VOTE_GAMETYPE}
    };

    const kind& map_name (kinds[0]);
    const kind& gametype (kinds[1]);

    // Return the element's kind, given its x64 form. Return NULL if it isn't
    // one of ours.
    //
    const kind*
    find_kind (const Game::hudelem_s& e)
    {
      if (e.type != Game::HE_TYPE_PLAYERNAME)
        return nullptr;

      const auto i (ranges::find (kinds, e.value, &kind::value));
      return i != ranges::end (kinds) ? &*i : nullptr;
    }

    // As above but for the element in its x86 form.
    //
    // Note that we only take the element for one of ours if it also has the
    // value that x86 gives it. An x86 server never sends anything else, but
    // if one did, we wouldn't be able to put that value back. Such an element
    // is left to Compatibility, which turns it into plain text.
    //
    const kind*
    find_wire_kind (const Game::hudelem_s& e)
    {
      const auto i (ranges::find_if (kinds, [&e] (const kind& k)
      {
        return e.type == k.wire_type && e.value == k.wire_value;
      }));

      return i != ranges::end (kinds) ? &*i : nullptr;
    }

    // Return the hud element that the method is called on. Return NULL if
    // the script called it on something else.
    //
    // Note that Scr_ObjectError() can return (it does with developer off,
    // for one), and x86 then carries on with NULL. We would rather not crash
    // there.
    //
    Game::game_hudelem_s*
    hud_elem (Game::scr_entref_t r)
    {
      if (r.classnum != Game::CLASS_NUM_HUDELEM)
      {
        Game::Scr_ObjectError ("not a hud element");
        return nullptr;
      }

      return &Game::g_hudelems[r.entnum];
    }

    // Make the element one of ours, clearing whatever its previous type may
    // have left behind, the same as x86 does. Note that the label stays,
    // which a script puts before the string.
    //
    void
    make (Game::hudelem_s& e, const kind& k)
    {
      e.width = 0;
      e.height = 0;
      e.materialIndex = 0;
      e.fromWidth = 0;
      e.fromHeight = 0;
      e.scaleStartTime = 0;
      e.scaleTime = 0;
      e.fromX = 0.0f;
      e.fromY = 0.0f;
      e.fromAlignOrg = 0;
      e.fromAlignScreen = 0;
      e.time = 0;
      e.duration = 0;
      e.text = 0;

      e.type = Game::HE_TYPE_PLAYERNAME;
      e.value = k.value;
    }

    // gsc: <hudelem> setmapnamestring (<map>)
    //
    // Note that x86 doesn't fail the script here. It only prints why it
    // ignores the call, the same as for its other hud element strings.
    //
    void
    HECmd_SetMapNameString (Game::scr_entref_t r)
    {
      Game::game_hudelem_s* h (hud_elem (r));

      if (h == nullptr)
        return;

      const char* map (Game::Scr_GetString (0));

      if (map == nullptr)
      {
        Game::Com_Printf (Game::CON_CHANNEL_PARSERSCRIPT,
                          "Invalid mapname passed to hudelem setmapnamestring()\n");
        return;
      }

      if (!Game::SV_MapExists (map))
      {
        Game::Com_Printf (Game::CON_CHANNEL_PARSERSCRIPT,
                          "Invalid map name passed to hudelem setmapnamestring(), map not found\n");
        return;
      }

      Game::SV_SetConfigstring (map_name.configstring, map);
      make (h->elem, map_name);
    }

    // gsc: <hudelem> setgametypestring (<gametype>)
    //
    // Note that x86's message for a missing gametype talks about an entity,
    // which looks like a copy of setplayernamestring()'s. We keep it as is.
    //
    void
    HECmd_SetGameTypeString (Game::scr_entref_t r)
    {
      Game::game_hudelem_s* h (hud_elem (r));

      if (h == nullptr)
        return;

      const char* type (Game::Scr_GetString (0));

      if (type == nullptr)
      {
        Game::Com_Printf (Game::CON_CHANNEL_PARSERSCRIPT,
                          "Invalid entity passed to hudelem setgametypestring()\n");
        return;
      }

      if (!Game::Scr_IsValidGameType (type))
      {
        Game::Com_Printf (Game::CON_CHANNEL_PARSERSCRIPT,
                          "Invalid gametype '%s'\n",
                          type);
        return;
      }

      Game::SV_SetConfigstring (gametype.configstring, type);
      make (h->elem, gametype);
    }

    // Copy the string that the element shows into text, which has room for
    // 256 characters, and return true. Return false if the element isn't one
    // of ours.
    //
    // Note that x86 shows the configstring as is, without localizing it, so
    // the map name is the one the map is loaded by (mp_rust, say).
    //
    bool
    text (const Game::hudelem_s& e, char* text)
    {
      const kind* k (find_kind (e));

      if (k == nullptr)
        return false;

      Game::I_strncpyz (text, Game::CL_GetConfigString (k->configstring), 256);
      return true;
    }
  }

  bool hud_elem_strings::
  to_wire (Game::hudelem_s& e)
  {
    const kind* k (find_kind (e));

    if (k == nullptr)
      return false;

    e.type = static_cast<Game::he_type_t> (k->wire_type);
    e.value = k->wire_value;
    return true;
  }

  bool hud_elem_strings::
  from_wire (Game::hudelem_s& e)
  {
    const kind* k (find_wire_kind (e));

    if (k == nullptr)
      return false;

    e.type = Game::HE_TYPE_PLAYERNAME;
    e.value = k->value;
    return true;
  }

  hud_elem_strings::
  hud_elem_strings ()
  {
    GSC::Script::AddMethod ("setmapnamestring",  HECmd_SetMapNameString);
    GSC::Script::AddMethod ("setgametypestring", HECmd_SetGameTypeString);

    // Give our elements their string where the cgame builds a hud element's
    // text, just before it switches on the element's type, whose player name
    // case would otherwise leave the string empty (see the header). The stub
    // then carries on with the text as if the switch had filled it in.
    //
    // Note that the stub is free to call us, since the cgame keeps nothing in
    // a volatile register here: one of the two ways here comes straight from
    // a call, so the code that follows can't count on any.
    //
    Utils::Hook (0x1400B1B3E, HudElemStrings_Text_Stub, HOOK_JUMP).install ()->quick ();
  }
}

bool
HudElemStrings_Text (const Game::hudelem_s* elem, char* text)
{
  return Components::text (*elem, text);
}
