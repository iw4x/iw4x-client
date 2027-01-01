#include "Script.hpp"
#include "DestructibleScript.hpp"
#include "GlobalEffectsScript.hpp"
#include "OldSchoolScript.hpp"

#include <span>

namespace Components::IW3
{
  namespace
  {
    constexpr std::uintptr_t load_level_script_call = 0x1401A6CC5;

    constexpr std::string_view level_script_prefix = "maps/mp/";

    char error[1024];

    std::string
    join (std::span<const std::string_view> pieces)
    {
      std::string r;

      for (std::string_view p: pieces)
      {
        r += p;
      }

      return r;
    }

    struct script_source
    {
      std::string_view path;
      std::string source;
    };

    const std::vector<script_source>&
    script_sources ()
    {
      static const std::vector<script_source> r
      {
        {destructible_script_path,   join (destructible_script)},
        {global_effects_script_path, join (global_effects_script)},
        {oldschool_script_path,      join (oldschool_script)}
      };

      return r;
    }

    std::optional<std::string>
    unplayable (std::string_view map)
    {
      std::string file (std::format ("{}{}", ScriptRecord::prefix, map));
      std::optional<std::string> text (Common::FindRawFile (file));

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

      if (r.destructibles)
        Logger::Print ("Map {} runs its destructibles with IW4x's IW3 destructibles service\n", map);

      if (r.oldschool_pickups)
        Logger::Print ("Map {} deletes its IW3 old-school pickups with IW4x's service\n", map);

      if (r.global_effects)
        Logger::Print ("Map {} places its global effects with IW4x's IW3 global effects service\n", map);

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

  std::optional<std::string_view> Script::
  Source (std::string_view path)
  {
    for (const script_source& s: script_sources ())
    {
      if (s.path == path)
        return s.source;
    }

    return std::nullopt;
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
