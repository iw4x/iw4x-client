#pragma once

#include "ScriptCompatRecord.hpp"

namespace Components
{
  // There are certain aspects of a level's scripts that we cannot account
  // for entirely during the conversion of a map from another game. The
  // converted scripts may depend on some functionality being provided by
  // the game at runtime for which there is no direct equivalent in IW4.
  // In such cases we have an arrangement with the converter whereby it
  // describes the functionality it expects IW4x to provide.
  //
  // The description takes the form of a rawfile accompanying the converted
  // level scripts, named:
  //
  //   iw4x/compatibility/iw3/script/<map name>
  //
  // The first line identifies the format of the record, including its
  // version. Each subsequent line identifies a capability on which the
  // converted scripts depend. For example:
  //
  //   iw4x script compatibility 1
  //   gameplay iw3_character_sets
  //
  // The iw3_character_sets capability is a somewhat illustrative example
  // of why we need such an arrangement. When converting a level script
  // from IW3, the converter can preserve the choice of characters with
  // which the level dresses its teams by substituting the corresponding
  // IW3 character set names. This is only sufficient if the implementation
  // of the game type scripts in the game knows what those names refer to.
  //
  // We provide the corresponding iw3_* character sets in IW4x's
  // maps/mp/gametypes/_teams.gsc. By including iw3_character_sets in the
  // record, the converter establishes that the converted level scripts
  // depend on this functionality being available in the version of IW4x
  // running the map.
  //
  // We examine the compatibility record just before loading the level
  // script on the server. The reason for doing this at this particular
  // point is that by the time we start executing the map's scripts, we
  // ought to have established that the assumptions made about the runtime
  // during conversion still hold.
  //
  // Consider what would happen if we allowed a map converted using a
  // newer version of the converter to run on a version of IW4x that didn't
  // yet provide some of the functionality requested in its record. We
  // might get quite far into the initialization of the level before
  // encountering the part of the script that depends on the missing
  // functionality. And depending on what that functionality is, the
  // resulting problem may be considerably less obvious than a script
  // error.
  //
  // So we treat a valid and satisfiable compatibility record as a
  // prerequisite for running the converted level. If the record is
  // malformed or describes gameplay functionality that we cannot provide,
  // we leave the level before handing control over to its scripts and
  // report the reason for doing so.
  //
  // Note that the absence of a record is the usual case, including for
  // every stock IW4 map. There is nothing for us to establish in this case
  // and we proceed with loading the level script as IW4 normally would.
  //
  class ScriptCompat : public Component
  {
  public:
    ScriptCompat ();

  private:
    static void
    LoadLevelScript (const char* script);
  };
}
