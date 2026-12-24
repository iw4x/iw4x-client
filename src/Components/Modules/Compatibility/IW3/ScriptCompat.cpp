#include "ScriptCompat.hpp"

namespace Components
{
  namespace
  {
    // GScr_LoadScripts() loads the scripts that make up the server side of
    // the game, including the script accompanying the level itself. Of
    // interest to us here is the call to Scr_LoadScript() that deals with
    // the latter, at which point the script name takes the form
    // maps/mp/<mapname>.
    //
    // This gives us a convenient place to establish whether we can provide
    // the script compatibility requirements of the map we are about to
    // run. We have the name of the map from the argument to the call and
    // its assets are already available in the database.
    //
    // In particular, we can refuse to load the level script before the
    // server gets a chance to execute it and potentially encounter some
    // assumption about the runtime that we cannot satisfy. The remaining
    // script loading mechanism can stay as it is.
    //
    constexpr auto load_level_script_call = 0x1401A6CC5;

    constexpr std::string_view level_script_prefix = "maps/mp/";

    // There is a slight complication in how we go about reporting a
    // failure to satisfy the compatibility record. Com_Error() implements
    // the unwinding of the game state by performing a longjmp to the
    // corresponding error recovery point.
    //
    // This means that we cannot rely on the usual C++ scope exit semantics
    // for any objects that are still alive in the frames being unwound.
    // In particular, calling Com_Error() from the function that reads and
    // interprets the record would bypass the destruction of the objects
    // we have constructed in the course of doing so.
    //
    // We arrange for the check to take place in a separate function that
    // returns normally in both the success and failure cases. If it
    // encounters a problem, it copies the resulting diagnostic into this
    // buffer before returning. By the time the caller gets around to
    // invoking Com_Error(), the frame in which we performed the check
    // has been unwound normally and its objects have been destroyed.
    //
    // The error message itself needs to remain available across this
    // boundary, hence the static storage here.
    //
    char error[1024];

    std::string
    record_text (Game::RawFile* rawfile)
    {
      int n (Game::DB_GetRawFileLen (rawfile));
      if (n <= 0)
        return {};

      std::string r (static_cast<std::size_t> (n), '\0');
      Game::DB_GetRawBuffer (rawfile, r.data (), n);
      r.resize (std::strlen (r.c_str ()));
      return r;
    }

    // Establish whether we can proceed with loading the level script,
    // returning true if we can and leaving an explanation in error
    // otherwise.
    //
    // The expectation is that the script name supplied by GScr_LoadScripts()
    // identifies the map according to the usual maps/mp/<mapname> naming
    // convention. From this we can derive the name of the corresponding
    // compatibility record and establish whether it is present in the
    // asset database.
    //
    // Note that the absence of the record is an entirely ordinary
    // occurrence. A level whose scripts have no particular requirements
    // of IW4x has no reason to carry one. There is nothing further for
    // us to establish in this case and we can let the script load as usual.
    //
    // If the record is present, then we expect to be able to account for
    // every capability described therein. The reason we are somewhat
    // conservative in this respect is that we have no way of establishing
    // what assumptions the converted scripts make about a capability
    // that we don't recognize.
    //
    // This applies to renderer capabilities as well. In the case of
    // scripts there may be some interaction between what takes place on
    // the server and the corresponding behaviour on the client. For now
    // we require all the capabilities in the record to be recognized
    // before allowing the level to start.
    //
    // Note that there is no particular initialization of the supported
    // capabilities taking place here. The corresponding functionality
    // is already provided elsewhere in IW4x and the purpose of the check
    // is to establish that this version knows about the functionality
    // requested by the converter. We issue a diagnostic for each such
    // capability so that we can tell which compatibility behaviour the
    // map expects to make use of.
    //
    // On failure we prepare the diagnostic and leave it to the caller to
    // dispose of the level, after we have returned and the objects used
    // in interpreting the record have been destroyed (see error above).
    //
    bool
    Check (const char* script)
    {
      std::string_view s (script);
      if (!s.starts_with (level_script_prefix))
        return true;

      std::string map (s.substr (level_script_prefix.size ()));
      std::string file (ScriptCompatRecord::Name (map));
      auto* asset (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_RAWFILE, file.c_str ()));
      if (asset == nullptr || asset->asset.header.rawfile == nullptr)
        return true;

      std::string m;
      ScriptCompatRecord::Record record;
      if (auto e = ScriptCompatRecord::Parse (record_text (asset->asset.header.rawfile), record))
        m = std::format ("Map {} can't be played: its compatibility record {}: {}", map, file, *e);
      else if (!record.unsupported_gameplay.empty ())
        m = std::format ("Map {} can't be played: its compatibility record {} asks for \"{}\", which this version of IW4x doesn't support",
                         map, file, record.unsupported_gameplay.front ());
      else if (!record.unsupported_renderer.empty ())
        m = std::format ("Map {} can't be played: its compatibility record {} asks for \"{}\", which this version of IW4x doesn't support",
                         map, file, record.unsupported_renderer.front ());
      else
      {
        if (record.iw3_character_sets)
          Logger::Print ("Map {} dresses its teams with IW4x's IW3 character sets\n", map);

        if (record.iw3_destructibles)
          Logger::Print ("Map {} runs its destructibles with IW4x's IW3 destructibles service\n", map);

        return true;
      }

      std::snprintf (error, sizeof (error), "%s", m.c_str ());
      return false;
    }
  }

  void ScriptCompat::
  LoadLevelScript (const char* script)
  {
    if (!Check (script))
      Game::Com_Error (Game::ERR_DROP, "%s", error);

    Game::Scr_LoadScript (script);
  }

  ScriptCompat::
  ScriptCompat ()
  {
    Utils::Hook (load_level_script_call, LoadLevelScript, HOOK_CALL).install ()->quick ();
  }
}
