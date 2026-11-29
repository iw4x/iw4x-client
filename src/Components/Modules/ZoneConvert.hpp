#pragma once

namespace Components
{
  class ZoneConvert : public Component
  {
  public:
    ZoneConvert();

    static std::string
    SearchPath (std::string_view group);

    // Make sure that a mod's or user map's fastfile (mods/<name>/mod.ff, say)
    // has a current copy in the x64 layout if it needs one, converting it if
    // necessary. Return false with what went wrong in error if it couldn't be
    // converted. Note that this may take a few seconds.
    //
    static bool
    EnsureUserZone (const std::string& file, std::string& error);

    // Return the directory of the current x64 copy of a mod's or user map's
    // fastfile, the way the game puts the file name after it, or nullopt if
    // there is none. This only looks at the files, so it's cheap enough to
    // call wherever the game looks for a zone.
    //
    static std::optional<std::string>
    UserZoneSearchPath (const std::string& file);
  };
}
