#include "Fonts.hpp"

namespace Components
{
  namespace
  {
    struct font_name
    {
      const char* retail; // As registered by the game.
      const char* ours;
    };

    // The idea here is to load our fonts into the asset database under
    // different names and have R_RegisterFont() pick them up instead of
    // the originals. This way we still have the original fonts in the
    // database should something need them by their actual asset names.
    //
    const font_name fonts[]
    {
      {"fonts/smallFont",     "fonts/iw4x/smallFont"},
      {"fonts/normalFont",    "fonts/iw4x/normalFont"},
      {"fonts/boldFont",      "fonts/iw4x/boldFont"},
      {"fonts/objectiveFont", "fonts/iw4x/objectiveFont"},
      {"fonts/bigFont",       "fonts/iw4x/bigFont"},
      {"fonts/extraBigFont",  "fonts/iw4x/extraBigFont"},
      {"fonts/hudSmallFont",  "fonts/iw4x/hudSmallFont"},
      {"fonts/hudBigFont",    "fonts/iw4x/hudBigFont"}
    };

    // Check if we have loaded a font with this name.
    //
    bool
    loaded (const char* name)
    {
      // The obvious thing to do here would be to call DB_FindXAssetHeader()
      // and check the result. The problem with doing this is that if there
      // is no such asset in the database, DB_FindXAssetHeader() will create
      // a default asset with this name.
      //
      // For example, if we were to look up fonts/iw4x/normalFont before
      // loading the zone that contains it, we would end up with an entry
      // for fonts/iw4x/normalFont in the database all the same. And, as far
      // as the result of DB_FindXAssetHeader() is concerned, we would appear
      // to have found our font.
      //
      // So let's look up the entry ourselves. Note that we need to acquire
      // the database read lock here (normally done for us further up in
      // DB_FindXAssetHeader()).
      //
      Game::Sys_LockRead (Game::db_hashCritSect);
      const auto* entry (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_FONT, name));

      // Of course, someone could have already done the above lookup by the
      // time we get here, in which case there will be an entry with this
      // name but the font will still be the default one.
      //
      // We can distinguish the two cases based on the zone index in the
      // entry: the default asset will have a zero zone index.
      //
      // Note that all we need from the entry is this bit of information so
      // extract it here, before releasing the read lock.
      //
      const bool r (entry != nullptr && entry->zoneIndex != 0);
      Game::Sys_UnlockRead (Game::db_hashCritSect);

      return r;
    }
  }

  Game::Font_s* Fonts::
  R_RegisterFont_Hk (const char* name, int)
  {
    // It turns out that for fonts there isn't much to the R_Register*()
    // part of the asset lookup. R_RegisterFont() just calls
    // DB_FindXAssetHeader() and returns the font member of the resulting
    // header. The second argument (the image track) is unused.
    //
    // As a result, we can conveniently do the whole thing here.
    //
    if (name != nullptr)
    {
      // See if this is one of the fonts we know about. Note that we may
      // be registering a font from a mod, for example, in which case its
      // name could be something entirely different from the names above.
      //
      const auto i (std::ranges::find_if (fonts, [name] (const font_name& f)
      {
        return _stricmp (name, f.retail) == 0;
      }));

      // Now, finding a corresponding name in the above table doesn't
      // necessarily mean we have this font. Depending on where we are in
      // the game's initialization, the zone with our fonts may or may not
      // have been loaded yet.
      //
      // Say we are registering fonts/normalFont and the only font we have
      // at this point is the original one. If we change the name here to
      // fonts/iw4x/normalFont, then what we will get from the database is
      // the default font. And we had a perfectly good font to begin with.
      //
      // So check that we actually have our version of the font before
      // changing the name. If we don't, there is still a chance we will
      // pick it up the next time the game registers this font.
      //
      // @@ Presumably the zone cannot be unloaded between the two database
      //    lookups in this context?
      //
      if (i != std::ranges::end (fonts) && loaded (i->ours))
        name = i->ours;
    }

    // From this point on things work as in the original R_RegisterFont().
    // In particular, if we haven't been able to come up with a replacement
    // font and the original one is missing as well, we still get the
    // usual default asset handling.
    //
    return Game::DB_FindXAssetHeader (Game::ASSET_TYPE_FONT, name).font;
  }

  Fonts::
  Fonts ()
  {
    // Nothing to do here on a dedicated server.
    //
    if (Dedicated::IsEnabled ())
      return;

    Utils::Hook (0x14001A9D0, R_RegisterFont_Hk, HOOK_JUMP).install ()->quick ();
  }
}
