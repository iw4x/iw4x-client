#pragma once

#include <string_view>

namespace Components::IW3
{
  inline constexpr std::string_view oldschool_script_path = "iw4x/compatibility/iw3/oldschool.gsc";

  inline constexpr std::string_view oldschool_script[] =
  {
    R"gsc(deletePickups()
{
	pickups = getentarray( "oldschool_pickup", "targetname" );

	for ( i = 0; i < pickups.size; i++ )
	{
		if ( isdefined( pickups[i].target ) )
			getent( pickups[i].target, "targetname" ) delete();
		pickups[i] delete();
	}
}
)gsc",
  };
}
