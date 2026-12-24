#include "Script.hpp"

namespace Components::IW3
{
  namespace
  {
    constexpr std::uintptr_t load_level_script_call = 0x1401A6CC5;

    constexpr std::string_view level_script_prefix = "maps/mp/";

    char error[1024];

    std::optional<std::string>
    unplayable (std::string_view map)
    {
      std::string file (std::format ("{}{}", ScriptRecord::prefix, map));
      std::optional<std::string> text (FindRawFile (file));

      if (!text)
        return std::nullopt;

      ScriptRecord r;

      if (auto e = ScriptRecord::Parse (*text, r))
        return std::format ("Map {} can't be played: its compatibility record {}: {}", map, file, *e);

      for (const auto* u: {&r.unsupported_gameplay, &r.unsupported_renderer})
      {
        if (!u->empty ())
          return std::format ("Map {} can't be played: its compatibility record {} asks for \"{}\", which this version of IW4x doesn't support",
                              map, file, u->front ());
      }

      if (r.character_sets)
        Logger::Print ("Map {} dresses its teams with IW4x's IW3 character sets\n", map);

      return std::nullopt;
    }

    bool
    check (std::string_view script)
    {
      if (!script.starts_with (level_script_prefix))
        return true;

      std::optional<std::string> e (unplayable (script.substr (level_script_prefix.size ())));

      if (!e)
        return true;

      std::snprintf (error, sizeof (error), "%s", e->c_str ());
      return false;
    }
  }

  void Script::
  LoadLevelScript (const char* script)
  {
    if (!check (script))
      Game::Com_Error (Game::ERR_DROP, "%s", error);

    Game::Scr_LoadScript (script);
  }

  Script::
  Script ()
  {
    Utils::Hook (load_level_script_call, LoadLevelScript, HOOK_CALL).install ()->quick ();
  }
}
