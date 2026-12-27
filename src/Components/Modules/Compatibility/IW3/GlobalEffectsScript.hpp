#pragma once

#include <string_view>

namespace Components::IW3
{
  inline constexpr std::string_view global_effects_script_path = "iw4x/compatibility/iw3/global_fx.gsc";

  inline constexpr std::string_view global_effects_script[] =
  {
    R"gsc(init( effects )
{
	level.iw3_global_fx_range = undefined;
	level.iw3_global_fx_placements = [];
	level.iw3_global_fx_claims = [];

	[[ effects ]]();

	startDelay = undefined;
	if ( isdefined( level.iw3_global_fx_range ) )
		startDelay = randomFloatRange( level.iw3_global_fx_range[ 0 ], level.iw3_global_fx_range[ 1 ] );

	if ( isdefined( level.struct ) )
	{
		for ( p = 0; p < level.iw3_global_fx_placements.size; p++ )
			iw3gfx_place( level.iw3_global_fx_placements[ p ], startDelay );

		iw3gfx_release();
	}

	level.iw3_global_fx_range = undefined;
	level.iw3_global_fx_placements = undefined;
	level.iw3_global_fx_claims = undefined;
}

start_delay( low, high )
{
	level.iw3_global_fx_range = [];
	level.iw3_global_fx_range[ 0 ] = low;
	level.iw3_global_fx_range[ 1 ] = high;
}

effect( targetname, id, file, delay, sound )
{
	placement = spawnStruct();
	placement.targetname = targetname;
	placement.id = id;
	placement.file = file;
	placement.delay = delay;
	placement.sound = sound;
	level.iw3_global_fx_placements[ level.iw3_global_fx_placements.size ] = placement;
}

claim( targetname )
{
	level.iw3_global_fx_claims[ level.iw3_global_fx_claims.size ] = targetname;
}

iw3gfx_place( placement, startDelay )
{
	delay = placement.delay;
	if ( !isdefined( delay ) )
		delay = startDelay;

	for ( s = 0; s < level.struct.size; s++ )
	{
		spot = level.struct[ s ];
		if ( !isdefined( spot.targetname ) || spot.targetname != placement.targetname )
			continue;

		if ( !isdefined( level._effect ) )
			level._effect = [];
		if ( !isdefined( level._effect[ placement.id ] ) )
			level._effect[ placement.id ] = loadFx( placement.file );

		if ( !isdefined( spot.angles ) )
			spot.angles = ( 0, 0, 0 );

		oneshot = common_scripts\utility::createOneshotEffect( placement.id );
		oneshot.v[ "origin" ] = spot.origin;
		oneshot.v[ "angles" ] = spot.angles;
		oneshot.v[ "fxid" ] = placement.id;
		oneshot.v[ "delay" ] = delay;
		if ( isdefined( placement.sound ) )
			oneshot.v[ "soundalias" ] = placement.sound;
	}
}

iw3gfx_release()
{
	for ( s = 0; s < level.struct.size; s++ )
	{
		spot = level.struct[ s ];
		if ( !isdefined( spot.targetname ) )
			continue;

		for ( c = 0; c < level.iw3_global_fx_claims.size; c++ )
		{
			if ( spot.targetname == level.iw3_global_fx_claims[ c ] )
			{
				spot.targetname = undefined;
				break;
			}
		}
	}
}
)gsc",
  };
}
