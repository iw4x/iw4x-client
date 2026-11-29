#pragma once

namespace Components
{
  class ZoneConvert : public Component
  {
  public:
    ZoneConvert();

    static std::string
    SearchPath (std::string_view group);

    // Bring the user fastfile's x64 copy up to date, converting the fastfile
    // if it is in the x86 layout. A user fastfile is one that a mod brings
    // (mods/<name>/mod.ff), and so are a user map's two. Return nullopt if
    // IW4 can then read the fastfile, be it from the copy, be it as it is.
    // Otherwise, return what went wrong.
    //
    // Note that a conversion takes a few seconds, and the caller waits for
    // it.
    //
    static std::optional<std::string>
    UpdateUserZone (const std::filesystem::path& file);

    // Return the directory that holds the fastfile's current x64 copy, with
    // the trailing backslash that IW4 puts the file name after. Return nullopt
    // if there is no current copy. Note that this only looks at the file
    // times, so it's cheap enough to call wherever IW4 looks for a zone.
    //
    static std::optional<std::string>
    UserZoneSearchPath (const std::filesystem::path& file);
  };
}
