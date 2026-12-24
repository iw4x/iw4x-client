#pragma once

#include <string>
#include <string_view>

namespace Components::DestructibleService
{
  // The runtime implementation of the destructible entity behaviour
  // required by maps converted from IW3.
  //
  // In IW3 the scripts associated with a map describe the kinds of
  // destructible entities present in the level, with the implementation
  // of their actual behaviour residing in maps/mp/_destructible.gsc.
  // The converted map retains these descriptions and delegates their
  // interpretation to the corresponding service provided by IW4x.
  //
  // The arrangement we have with the converted level script is that it
  // calls init() with a function capable of constructing the description
  // of a destructible type given its name. As we encounter destructible
  // entities in the level, we can obtain the corresponding type
  // descriptions from this function and establish the initial state of
  // each entity.
  //
  // Note that the type descriptions belong to the converted map since
  // they describe the particular entities and assets it contains. The
  // mechanism by which these descriptions are interpreted belongs to
  // IW4x and can be made available to every map converted in this manner.
  //
  // There is a reason for serving the implementation of the service from
  // the executable itself. A converted map may remain in use across
  // several versions of IW4x, during which we may have fixed problems
  // in the service or changed how it interacts with the native script
  // functionality available in the game.
  //
  // By intercepting requests for the script at this path, we arrange for
  // the implementation executed by the map to always correspond to the
  // version of IW4x running it. Any copies of the service that happen to
  // be present on the file system or in a fastfile are immaterial in
  // this respect (see Source() below).
  //
  inline constexpr std::string_view path = "iw4x/compatibility/iw3/destructible.gsc";

  // We would ordinarily represent the source of the service as a single
  // raw string literal, which would allow us to keep the embedded script
  // in much the same form as an ordinary GSC source file.
  //
  // Unfortunately, MSVC imposes a limit on the length of an individual
  // string literal which the source of this script exceeds. We work
  // around this by dividing the source into several independently stored
  // literals and concatenating their contents when the source is first
  // requested.
  //
  // Note that the divisions have no significance to the script itself.
  // What we eventually supply to the script compiler is the concatenation
  // of these pieces, with no intervening characters introduced by us.
  //
  // Since the contents of the service are fixed for the lifetime of the
  // executable, there is no reason to perform this concatenation every
  // time a map requests the source. Source() constructs the resulting
  // string once and retains it for subsequent requests.
  //
  // @@ We may eventually want to maintain this script in a separate GSC
  //    source file and have the build produce the embedded representation.
  //    For now keeping it here allows us to work on the script without
  //    introducing another source generation step into the build.
  //
  inline constexpr std::string_view pieces[] =
  {
    R"gsc(#include common_scripts\utility;

init( types )
{
	if ( getdvar( "debug_destructibles" ) == "" )
		setdvar( "debug_destructibles", "0" );

	if ( getdvar( "destructibles_enable_physics" ) == "" )
		setdvar( "destructibles_enable_physics", "1" );

	level.iw3_destructible_types = types;
	level.iw3_destructible_type = [];
	level.iw3_destructible_spawned_limit = 25;
	level.iw3_destructible_spawned = [];

	array_thread( getentarray( "destructible", "targetname" ), ::setup );
	array_levelthread( getentarray( "delete_on_load", "targetname" ), ::delete_ent );
}

destructible_create( type, health, validAttackers, validDamageZone, validDamageCause )
{
	index = level.iw3_destructible_type.size;
	level.iw3_destructible_type[ index ] = spawnstruct();
	level.iw3_destructible_type[ index ].v[ "type" ] = type;
	level.iw3_destructible_type[ index ].parts = [];
	level.iw3_destructible_type[ index ].parts[ 0 ][ 0 ] = spawnstruct();
	level.iw3_destructible_type[ index ].parts[ 0 ][ 0 ].v[ "modelName" ] = self.model;
	level.iw3_destructible_type[ index ].parts[ 0 ][ 0 ].v[ "health" ] = health;
	level.iw3_destructible_type[ index ].parts[ 0 ][ 0 ].v[ "validAttackers" ] = validAttackers;
	level.iw3_destructible_type[ index ].parts[ 0 ][ 0 ].v[ "validDamageZone" ] = validDamageZone;
	level.iw3_destructible_type[ index ].parts[ 0 ][ 0 ].v[ "validDamageCause" ] = validDamageCause;
}

destructible_part( tagName, modelName, health, noDraw, validDamageZone, validDamageCause, alsoDamageParent, physicsOnExplosion )
{
	index = level.iw3_destructible_type.size - 1;
	info( level.iw3_destructible_type[ index ].parts.size, 0, tagName, modelName, health, noDraw, validDamageZone, validDamageCause, alsoDamageParent, physicsOnExplosion );
}

destructible_state( tagName, modelName, health, noDraw, validDamageZone, validDamageCause )
{
	index = level.iw3_destructible_type.size - 1;
	partIndex = level.iw3_destructible_type[ index ].parts.size - 1;
	info( partIndex, level.iw3_destructible_type[ index ].parts[ partIndex ].size, tagName, modelName, health, noDraw, validDamageZone, validDamageCause );
}

last_state()
{
	index = level.iw3_destructible_type.size - 1;
	partIndex = level.iw3_destructible_type[ index ].parts.size - 1;
	stateIndex = level.iw3_destructible_type[ index ].parts[ partIndex ].size - 1;
	return level.iw3_destructible_type[ index ].parts[ partIndex ][ stateIndex ];
}

destructible_fx( tagName, fxName, useTagAngles )
{
	if ( !isdefined( useTagAngles ) )
		useTagAngles = true;

	state = last_state();
	state.v[ "fx_filename" ] = fxName;
	state.v[ "fx_tag" ] = tagName;
	state.v[ "fx_useTagAngles" ] = useTagAngles;
}

destructible_loopfx( tagName, fxName, loopRate )
{
	state = last_state();
	state.v[ "loopfx_filename" ] = fxName;
	state.v[ "loopfx_tag" ] = tagName;
	state.v[ "loopfx_rate" ] = loopRate;
}

destructible_healthdrain( amount, interval )
{
	state = last_state();
	state.v[ "healthdrain_amount" ] = amount;
	state.v[ "healthdrain_interval" ] = interval;
}

destructible_sound( soundAlias, soundCause )
{
	state = last_state();
	if ( !isdefined( state.v[ "sound" ] ) )
	{
		state.v[ "sound" ] = [];
		state.v[ "soundCause" ] = [];
	}

	index = state.v[ "sound" ].size;
	state.v[ "sound" ][ index ] = soundAlias;
	state.v[ "soundCause" ][ index ] = soundCause;
}

destructible_loopsound( soundAlias, loopsoundCause )
{
	state = last_state();
	if ( !isdefined( state.v[ "loopsound" ] ) )
	{
		state.v[ "loopsound" ] = [];
		state.v[ "loopsoundCause" ] = [];
	}

	index = state.v[ "loopsound" ].size;
	state.v[ "loopsound" ][ index ] = soundAlias;
	state.v[ "loopsoundCause" ][ index ] = loopsoundCause;
}

destructible_anim( animName, animTree, animType )
{
	state = last_state();
	state.v[ "anim" ] = animName;
	state.v[ "animTree" ] = animTree;
	state.v[ "animType" ] = animType;
}

destructible_physics()
{
	state = last_state();
	state.v[ "physics" ] = true;
}

destructible_explode( force_min, force_max, range, mindamage, maxdamage )
{
	state = last_state();
	state.v[ "explode_force_min" ] = force_min;
	state.v[ "explode_force_max" ] = force_max;
	state.v[ "explode_range" ] = range;
	state.v[ "explode_mindamage" ] = mindamage;
	state.v[ "explode_maxdamage" ] = maxdamage;
}

info( partIndex, stateIndex, tagName, modelName, health, noDraw, validDamageZone, validDamageCause, alsoDamageParent, physicsOnExplosion )
{
	if ( isdefined( modelName ) )
		modelName = tolower( modelName );

	index = level.iw3_destructible_type.size - 1;
	state = spawnstruct();
	level.iw3_destructible_type[ index ].parts[ partIndex ][ stateIndex ] = state;
	state.v[ "modelName" ] = modelName;
	state.v[ "tagName" ] = tagName;
	state.v[ "health" ] = health;
	state.v[ "noDraw" ] = noDraw;
	state.v[ "validDamageZone" ] = validDamageZone;
	state.v[ "validDamageCause" ] = validDamageCause;
	state.v[ "alsoDamageParent" ] = alsoDamageParent;
	state.v[ "physicsOnExplosion" ] = physicsOnExplosion;
}

info_index( type )
{
	for ( i = 0; i < level.iw3_destructible_type.size; i++ )
	{
		if ( type == level.iw3_destructible_type[ i ].v[ "type" ] )
			return i;
	}

	return -1;
}

type_index( type )
{
	index = info_index( type );
	if ( index >= 0 )
		return index;

	self [[ level.iw3_destructible_types ]]( type );
	return info_index( type );
}

precache()
{
	parts = level.iw3_destructible_type[ self.destuctableInfo ].parts;
	for ( i = 0; i < parts.size; i++ )
	{
		for ( j = 0; j < parts[ i ].size; j++ )
		{
			state = parts[ i ][ j ];
			if ( isdefined( state.v[ "modelName" ] ) )
				precachemodel( state.v[ "modelName" ] );

			if ( isdefined( state.v[ "fx_filename" ] ) )
				state.v[ "fx" ] = loadfx( state.v[ "fx_filename" ] );

			if ( isdefined( state.v[ "loopfx_filename" ] ) )
				state.v[ "loopfx" ] = loadfx( state.v[ "loopfx_filename" ] );
		}
	}
}

setup()
{
	self.destuctableInfo = type_index( self.destructible_type );
	if ( self.destuctableInfo < 0 )
		return;

	precache();

	parts = level.iw3_destructible_type[ self.destuctableInfo ].parts;
	self.destructible_parts = [];
	for ( i = 0; i < parts.size; i++ )
	{
		self.destructible_parts[ i ] = spawnstruct();
		self.destructible_parts[ i ].v[ "currentState" ] = 0;

		if ( isdefined( parts[ i ][ 0 ].v[ "health" ] ) )
			self.destructible_parts[ i ].v[ "health" ] = parts[ i ][ 0 ].v[ "health" ];

		if ( i == 0 )
			continue;

		tagName = parts[ i ][ 0 ].v[ "tagName" ];
		for ( stateIndex = 1; isdefined( parts[ i ][ stateIndex ] ); stateIndex++ )
		{
			stateTagName = parts[ i ][ stateIndex ].v[ "tagName" ];
			if ( isdefined( stateTagName ) && stateTagName != tagName )
				self hidepart( stateTagName );
		}
	}

	if ( self.classname != "script_vehicle" )
		self setcandamage( true );

	self thread think();
}

think()
{
	self endon( "stop_taking_damage" );

	for ( ;; )
	{
		self waittill( "damage", damage, attacker, direction_vec, point, type, modelName, tagName, partName, dflags );

		if ( !isdefined( damage ) )
			continue;

		if ( damage <= 0 )
			continue;

		if ( isdefined( attacker ) && isplayer( attacker ) )
			self.damageOwner = attacker;

		type = damage_type( type );

		if ( getdvar( "debug_destructibles" ) == "1" )
		{
			print3d( point, ".", ( 1, 1, 1 ), 1.0, 0.5, 100 );
			iprintln( "damage amount: " + damage );
			iprintln( "hit model: " + modelName );
			if ( isdefined( tagName ) )
				iprintln( "hit model tag: " + tagName );
			else
				iprintln( "hit model tag: " );
		}

		if ( modelName == "" )
			modelName = self.model;

		if ( isdefined( tagName ) && tagName == "" )
		{
			if ( isdefined( partName ) && partName != "" && partName != "tag_body" )
				tagName = partName;
			else
				tagName = undefined;
		}

		if ( type == "splash" )
		{
			if ( getdvar( "debug_destructibles" ) == "1" )
				iprintln( "type = splash" );

			damage *= 2.75;
			self splash_damage( int( damage ), point, direction_vec, attacker, type );
			continue;
		}

		self thread update_part( int( damage ), modelName, tagName, point, direction_vec, attacker, type );
	}
}

)gsc",
    R"gsc(update_part( damage, modelName, tagName, point, direction_vec, attacker, damageType )
{
	if ( !isdefined( self.destructible_parts ) )
		return;

	if ( self.destructible_parts.size == 0 )
		return;

	parts = level.iw3_destructible_type[ self.destuctableInfo ].parts;
	partIndex = -1;
	stateIndex = -1;
	if ( tolower( modelName ) == tolower( self.model ) && !isdefined( tagName ) )
	{
		modelName = self.model;
		tagName = undefined;
		partIndex = 0;
		stateIndex = 0;
	}

	for ( i = 0; i < parts.size; i++ )
	{
		stateIndex = self.destructible_parts[ i ].v[ "currentState" ];

		if ( parts[ i ].size <= stateIndex )
			continue;

		if ( !isdefined( tagName ) )
			continue;

		if ( !isdefined( parts[ i ][ stateIndex ].v[ "modelName" ] ) )
			continue;

		if ( isdefined( parts[ i ][ stateIndex ].v[ "tagName" ] ) && parts[ i ][ stateIndex ].v[ "tagName" ] == tagName )
		{
			partIndex = i;
			break;
		}
	}

	if ( partIndex < 0 )
		return;

	updateHealthValue = false;
	for ( ;; )
	{
		stateIndex = self.destructible_parts[ partIndex ].v[ "currentState" ];

		if ( !isdefined( parts[ partIndex ][ stateIndex ] ) )
			break;

		if ( isdefined( parts[ partIndex ][ 0 ].v[ "alsoDamageParent" ] ) )
		{
			if ( damage_type( damageType ) != "splash" )
			{
				ratio = parts[ partIndex ][ 0 ].v[ "alsoDamageParent" ];
				parentDamage = int( damage * ratio );
				self thread notify_damage_after_frame( parentDamage, attacker, direction_vec, point, damageType, "", "" );
			}
		}

		if ( !isdefined( parts[ partIndex ][ stateIndex ].v[ "health" ] ) )
			break;

		if ( !isdefined( self.destructible_parts[ partIndex ].v[ "health" ] ) )
			break;

		if ( updateHealthValue )
			self.destructible_parts[ partIndex ].v[ "health" ] = parts[ partIndex ][ stateIndex ].v[ "health" ];
		updateHealthValue = false;

		if ( getdvar( "debug_destructibles" ) == "1" )
		{
			iprintln( "stateindex: " + stateIndex );
			iprintln( "damage: " + damage );
			iprintln( "health (before): " + self.destructible_parts[ partIndex ].v[ "health" ] );
		}

		if ( self attacker_valid( partIndex, stateIndex, attacker ) )
		{
			if ( self damage_cause_valid( partIndex, stateIndex, damageType ) )
			{
				if ( damageType == "melee" || damageType == "impact" )
					damage = 100000;

				self.destructible_parts[ partIndex ].v[ "health" ] -= damage;
			}
		}

		if ( getdvar( "debug_destructibles" ) == "1" )
			iprintln( "health (after): " + self.destructible_parts[ partIndex ].v[ "health" ] );

		if ( self.destructible_parts[ partIndex ].v[ "health" ] > 0 )
			return;

		damage = int( abs( self.destructible_parts[ partIndex ].v[ "health" ] ) );
		if ( damage < 0 )
			return;

		self.destructible_parts[ partIndex ].v[ "currentState" ]++;
		stateIndex = self.destructible_parts[ partIndex ].v[ "currentState" ];
		actionStateIndex = stateIndex - 1;

		if ( !isdefined( parts[ partIndex ][ actionStateIndex ] ) )
			return;

		action = parts[ partIndex ][ actionStateIndex ];

		if ( isdefined( action.v[ "explode_force_min" ] ) )
			self.exploding = true;

		if ( isdefined( self.loopingSoundStopNotifies ) && isdefined( self.loopingSoundStopNotifies[ "" + partIndex ] ) )
		{
			for ( i = 0; i < self.loopingSoundStopNotifies[ "" + partIndex ].size; i++ )
				self notify( self.loopingSoundStopNotifies[ "" + partIndex ][ i ] );

			self.loopingSoundStopNotifies[ "" + partIndex ] = undefined;
		}

		if ( isdefined( parts[ partIndex ][ stateIndex ] ) )
		{
			if ( partIndex == 0 )
			{
				self setmodel( parts[ partIndex ][ stateIndex ].v[ "modelName" ] );
			}
			else
			{
				self hidepart( tagName );
				modelName = parts[ partIndex ][ stateIndex ].v[ "modelName" ];
				tagName = parts[ partIndex ][ stateIndex ].v[ "tagName" ];

				if ( isdefined( modelName ) && isdefined( tagName ) )
					self showpart( tagName );
			}
		}

		if ( isdefined( action.v[ "fx" ] ) )
		{
			fx = action.v[ "fx" ];
			fx_tag = action.v[ "fx_tag" ];
			self notify( "FX_State_Change" + partIndex );
			if ( action.v[ "fx_useTagAngles" ] )
			{
				playfxontag( fx, self, fx_tag );
			}
			else
			{
				fxOrigin = self gettagorigin( fx_tag );
				forward = ( fxOrigin + ( 0, 0, 100 ) ) - fxOrigin;
				playfx( fx, fxOrigin, forward );
			}
		}

		if ( isdefined( action.v[ "loopfx" ] ) )
		{
			self notify( "FX_State_Change" + partIndex );
			self thread loopfx_on_tag( action.v[ "loopfx" ], action.v[ "loopfx_tag" ], action.v[ "loopfx_rate" ], partIndex );
		}

		if ( !isdefined( self.exploded ) && isdefined( action.v[ "anim" ] ) )
		{
			if ( !isdefined( self.animsApplied ) )
				self.animsApplied = [];
			self.animsApplied[ self.animsApplied.size ] = action.v[ "anim" ];

			if ( action.v[ "animType" ] != "setanim" && action.v[ "animType" ] != "setanimknob" )
				assertmsg( "Tried to play an animation on a destructible with an invalid animType: " + action.v[ "animType" ] );

			if ( partIndex == 0 )
				self thread explode_anim();
		}

		if ( !isdefined( self.exploded ) && isdefined( action.v[ "sound" ] ) )
		{
			for ( i = 0; i < action.v[ "sound" ].size; i++ )
			{
				if ( self sound_cause_valid( "soundCause", partIndex, actionStateIndex, i, damageType ) )
					self thread play_sound_on_tag( action.v[ "sound" ][ i ], action.v[ "tagName" ] );
			}
		}

		if ( isdefined( action.v[ "loopsound" ] ) )
		{
			for ( i = 0; i < action.v[ "loopsound" ].size; i++ )
			{
				if ( self sound_cause_valid( "loopsoundCause", partIndex, actionStateIndex, i, damageType ) )
				{
					loopsoundAlias = action.v[ "loopsound" ][ i ];
					self thread play_loop_sound( loopsoundAlias, action.v[ "tagName" ] );

					if ( !isdefined( self.loopingSoundStopNotifies ) )
						self.loopingSoundStopNotifies = [];
					if ( !isdefined( self.loopingSoundStopNotifies[ "" + partIndex ] ) )
						self.loopingSoundStopNotifies[ "" + partIndex ] = [];
					size = self.loopingSoundStopNotifies[ "" + partIndex ].size;
					self.loopingSoundStopNotifies[ "" + partIndex ][ size ] = "stop sound" + loopsoundAlias;
				}
			}
		}

		if ( isdefined( action.v[ "healthdrain_amount" ] ) )
		{
			self notify( "Health_Drain_State_Change" + partIndex );
			if ( action.v[ "healthdrain_amount" ] > 0 )
				self thread health_drain( action.v[ "healthdrain_amount" ], action.v[ "healthdrain_interval" ], partIndex, action.v[ "modelName" ], action.v[ "tagName" ] );
		}

		if ( isdefined( action.v[ "explode_force_min" ] ) )
			self thread explode( partIndex, action.v[ "explode_force_min" ], action.v[ "explode_force_max" ], action.v[ "explode_range" ], action.v[ "explode_mindamage" ], action.v[ "explode_maxdamage" ] );

		if ( isdefined( action.v[ "physics" ] ) )
		{
			initial_velocity = point;
			if ( isdefined( attacker ) )
			{
				initial_velocity = vectornormalize( point - attacker.origin );
				initial_velocity = ( initial_velocity[ 0 ] * 200, initial_velocity[ 1 ] * 200, initial_velocity[ 2 ] * 200 );
			}
			self thread physics_launch( partIndex, actionStateIndex, point, initial_velocity );
			return;
		}

		updateHealthValue = true;
	}
}

splash_damage( damage, point, direction_vec, attacker, damageType )
{
	if ( damage <= 0 )
		return;

	if ( isdefined( self.exploded ) )
		return;

	parts = level.iw3_destructible_type[ self.destuctableInfo ].parts;
	damagedParts = [];
	closestPartDist = undefined;
	for ( i = 0; i < parts.size; i++ )
	{
		for ( j = 0; j < parts[ i ].size; j++ )
		{
			if ( !isdefined( parts[ i ][ j ].v[ "modelName" ] ) )
				continue;

			if ( i == 0 )
			{
				d = distance( point, self.origin );
				tagName = undefined;
			}
			else
			{
				tagName = parts[ i ][ j ].v[ "tagName" ];
				d = distance( point, self gettagorigin( tagName ) );
			}

			if ( !isdefined( closestPartDist ) || d < closestPartDist )
				closestPartDist = d;

			index = damagedParts.size;
			damagedParts[ index ] = spawnstruct();
			damagedParts[ index ].v[ "modelName" ] = parts[ i ][ j ].v[ "modelName" ];
			damagedParts[ index ].v[ "tagName" ] = tagName;
			damagedParts[ index ].v[ "distance" ] = d;
		}
	}

	if ( !isdefined( closestPartDist ) )
		return;

	if ( closestPartDist < 0 )
		return;

	if ( damagedParts.size <= 0 )
		return;

	for ( i = 0; i < damagedParts.size; i++ )
	{
		distanceMod = damagedParts[ i ].v[ "distance" ] * 1.4;
		damageAmount = damage - ( distanceMod - closestPartDist );

		if ( damageAmount <= 0 )
			continue;

		if ( isdefined( self.exploded ) )
			continue;

		if ( getdvar( "debug_destructibles" ) == "1" && isdefined( damagedParts[ i ].v[ "tagName" ] ) )
			print3d( self gettagorigin( damagedParts[ i ].v[ "tagName" ] ), damageAmount, ( 1, 1, 1 ), 1.0, 0.5, 200 );

		self thread update_part( damageAmount, damagedParts[ i ].v[ "modelName" ], damagedParts[ i ].v[ "tagName" ], point, direction_vec, attacker, damageType );
	}
}

sound_cause_valid( soundCauseVar, partIndex, stateIndex, soundIndex, damageType )
{
	soundCause = level.iw3_destructible_type[ self.destuctableInfo ].parts[ partIndex ][ stateIndex ].v[ soundCauseVar ][ soundIndex ];
	if ( !isdefined( soundCause ) )
		return true;

	if ( soundCause == damageType )
		return true;

	return false;
}

attacker_valid( partIndex, stateIndex, attacker )
{
	return true;
}

damage_cause_valid( partIndex, stateIndex, damageType )
{
	if ( !isdefined( damageType ) )
		return true;

	validType = level.iw3_destructible_type[ self.destuctableInfo ].parts[ partIndex ][ stateIndex ].v[ "validDamageCause" ];
	if ( !isdefined( validType ) )
		return true;

	if ( validType == "no_melee" && damageType == "melee" || damageType == "impact" )
		return false;

	return true;
}

damage_type( type )
{
	if ( !isdefined( type ) )
		return "unknown";

	switch ( tolower( type ) )
	{
		case "mod_melee":
		case "mod_crush":
		case "melee":
			return "melee";
		case "mod_pistol_bullet":
		case "mod_rifle_bullet":
		case "bullet":
			return "bullet";
		case "mod_grenade":
		case "mod_grenade_splash":
		case "mod_projectile":
		case "mod_projectile_splash":
		case "mod_explosive":
		case "splash":
			return "splash";
		case "mod_impact":
			return "impact";
		default:
			return "unknown";
	}
}

loopfx_on_tag( loopfx, loopfx_tag, loopRate, partIndex )
{
	self endon( "FX_State_Change" + partIndex );

	for ( ;; )
	{
		playfxontag( loopfx, self, loopfx_tag );
		wait loopRate;
	}
}

health_drain( amount, interval, partIndex, modelName, tagName )
{
	self endon( "Health_Drain_State_Change" + partIndex );

	wait interval;

	while ( self.destructible_parts[ partIndex ].v[ "health" ] > 0 )
	{
		if ( getdvar( "debug_destructibles" ) == "1" )
		{
			iprintln( "health before damage: " + self.destructible_parts[ partIndex ].v[ "health" ] );
			iprintln( "doing " + amount + " damage" );
		}

		self notify( "damage", amount, self, ( 0, 0, 0 ), ( 0, 0, 0 ), "MOD_UNKNOWN", modelName, tagName );
		wait interval;
	}
}

physics_launch( partIndex, stateIndex, point, initial_velocity )
{
	state = level.iw3_destructible_type[ self.destuctableInfo ].parts[ partIndex ][ stateIndex ];
	modelName = state.v[ "modelName" ];
	tagName = state.v[ "tagName" ];

	self hidepart( tagName );

	if ( getdvar( "destructibles_enable_physics" ) == "0" )
		return;

	if ( level.iw3_destructible_spawned.size >= level.iw3_destructible_spawned_limit )
		physics_object_remove( level.iw3_destructible_spawned[ 0 ] );

	physicsObject = spawn( "script_model", self gettagorigin( tagName ) );
	physicsObject.angles = self gettagangles( tagName );
	physicsObject setmodel( modelName );

	level.iw3_destructible_spawned[ level.iw3_destructible_spawned.size ] = physicsObject;

	physicsObject physicslaunchclient( point, initial_velocity );
}

physics_object_remove( ent )
{
	newArray = [];
	for ( i = 0; i < level.iw3_destructible_spawned.size; i++ )
	{
		if ( level.iw3_destructible_spawned[ i ] == ent )
			continue;

		newArray[ newArray.size ] = level.iw3_destructible_spawned[ i ];
	}

	level.iw3_destructible_spawned = newArray;
	ent delete();
}

)gsc",
    R"gsc(explode( partIndex, force_min, force_max, range, mindamage, maxdamage )
{
	if ( isdefined( self.exploded ) )
		return;

	self.exploded = true;

	if ( self.classname == "script_vehicle" )
		self notify( "death" );

	wait 0.05;

	parts = level.iw3_destructible_type[ self.destuctableInfo ].parts;
	tagName = parts[ partIndex ][ self.destructible_parts[ partIndex ].v[ "currentState" ] ].v[ "tagName" ];
	if ( isdefined( tagName ) )
		explosionOrigin = self gettagorigin( tagName );
	else
		explosionOrigin = self.origin;

	self notify( "damage", maxdamage, self, ( 0, 0, 0 ), explosionOrigin, "MOD_EXPLOSIVE", "", "" );

	waittillframeend;

	for ( i = parts.size - 1; i >= 0; i-- )
	{
		if ( i == partIndex )
			continue;

		stateIndex = self.destructible_parts[ i ].v[ "currentState" ];
		if ( stateIndex >= parts[ i ].size )
			stateIndex = parts[ i ].size - 1;

		modelName = parts[ i ][ stateIndex ].v[ "modelName" ];
		tagName = parts[ i ][ stateIndex ].v[ "tagName" ];

		if ( !isdefined( modelName ) )
			continue;

		if ( !isdefined( tagName ) )
			continue;

		if ( self.destructible_parts[ i ] is_linked() && isdefined( parts[ i ][ 0 ].v[ "physicsOnExplosion" ] ) && parts[ i ][ 0 ].v[ "physicsOnExplosion" ] > 0 )
		{
			velocityScaler = parts[ i ][ 0 ].v[ "physicsOnExplosion" ];
			point = self gettagorigin( tagName );
			initial_velocity = vectornormalize( point - explosionOrigin );
			scale = randomfloatrange( force_min, force_max ) * velocityScaler;
			initial_velocity = ( initial_velocity[ 0 ] * scale, initial_velocity[ 1 ] * scale, initial_velocity[ 2 ] * scale );
			self thread physics_launch( i, stateIndex, point, initial_velocity );
		}
	}

	self notify( "stop_taking_damage" );

	wait 0.05;

	if ( !isdefined( self.damageOwner ) )
	{
		self radiusdamage( explosionOrigin + ( 0, 0, 80 ), range, maxdamage, mindamage );
	}
	else
	{
		self radiusdamage( explosionOrigin + ( 0, 0, 80 ), range, maxdamage, mindamage, self.damageOwner );
		self.damageOwner notify( "destroyed_car" );
	}
}

is_linked()
{
	return !isdefined( self.unlinked );
}

play_loop_sound( alias, tag )
{
	org = spawn( "script_origin", ( 0, 0, 0 ) );
	if ( isdefined( tag ) )
		org.origin = self gettagorigin( tag );
	else
		org.origin = self.origin;

	org playloopsound( alias );
	self waittill( "stop sound" + alias );
	org stoploopsound( alias );
	org delete();
}

play_sound_on_tag( alias, tag )
{
	if ( isdefined( tag ) )
	{
		org = spawn( "script_origin", self gettagorigin( tag ) );
		org linkto( self, tag, ( 0, 0, 0 ), ( 0, 0, 0 ) );
	}
	else
	{
		org = spawn( "script_origin", ( 0, 0, 0 ) );
		org.origin = self.origin;
		org.angles = self.angles;
		org linkto( self );
	}

	org playsound( alias );
	wait 5.0;
	org delete();
}

notify_damage_after_frame( damage, attacker, direction_vec, point, damageType, modelName, tagName )
{
	if ( isdefined( level.iw3_destructible_notify_after_frame ) )
		return;

	level.iw3_destructible_notify_after_frame = true;
	waittillframeend;
	if ( isdefined( self.exploded ) )
	{
		level.iw3_destructible_notify_after_frame = undefined;
		return;
	}

	self notify( "damage", damage, attacker, direction_vec, point, damageType, modelName, tagName );
	level.iw3_destructible_notify_after_frame = undefined;
}

delete_ent( ent )
{
	ent delete();
}

explode_anim()
{
	self movez( 16, 0.3, 0, 0.2 );
	self rotatepitch( 10, 0.3, 0, 0.2 );
	wait 0.3;
	self movez( -16, 0.3, 0.15, 0 );
	self rotatepitch( -10, 0.3, 0.15, 0 );
}
)gsc",
  };

  inline const std::string&
  Source ()
  {
    static const std::string s ([]
    {
      std::string r;
      for (std::string_view p: pieces)
      {
        r += p;
      }
      return r;
    } ());

    return s;
  }
}
