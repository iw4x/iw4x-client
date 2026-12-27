#pragma once

#include <string_view>

namespace Components::IW3
{
  inline constexpr std::string_view destructible_script_path = "iw4x/compatibility/iw3/destructible.gsc";

  inline constexpr std::string_view destructible_script[] =
  {
    R"gsc(init( types )
{
	if ( getDvar( "debug_destructibles" ) == "" )
		setDvar( "debug_destructibles", "0" );

	if ( getDvar( "destructibles_enable_physics" ) == "" )
		setDvar( "destructibles_enable_physics", "1" );

	level.iw3_destructible_types = types;
	level.iw3_destructible_catalog = [];
	level.iw3_destructible_lookup = [];
	level.iw3_destructible_debris = [];
	level.iw3_destructible_debris_limit = 25;

	entities = getEntArray( "destructible", "targetname" );
	for ( i = 0; i < entities.size; i++ )
		entities[ i ] thread iw3d_prepare();

	doomed = getEntArray( "delete_on_load", "targetname" );
	for ( i = 0; i < doomed.size; i++ )
		doomed[ i ] delete();
}

destructible_create( type, health, validAttackers, validDamageZone, validDamageCause )
{
	kind = spawnStruct();
	kind.parts = [];
	level.iw3_destructible_current = kind;

	stage = iw3d_stage( self.model, undefined, health, undefined, validDamageZone, validDamageCause );
	stage.attackers = validAttackers;
	iw3d_add_part( stage, undefined, undefined );
}

destructible_part( tagName, modelName, health, noDraw, validDamageZone, validDamageCause, alsoDamageParent, physicsOnExplosion )
{
	stage = iw3d_stage( iw3d_lower( modelName ), tagName, health, noDraw, validDamageZone, validDamageCause );
	iw3d_add_part( stage, alsoDamageParent, physicsOnExplosion );
}

destructible_state( tagName, modelName, health, noDraw, validDamageZone, validDamageCause )
{
	part = iw3d_last_part();
	part.stages[ part.stages.size ] = iw3d_stage( iw3d_lower( modelName ), tagName, health, noDraw, validDamageZone, validDamageCause );
}

destructible_fx( tagName, fxName, useTagAngles )
{
	stage = iw3d_last_stage();
	stage.fx_name = fxName;
	stage.fx_tag = tagName;
	stage.fx_oriented = !isDefined( useTagAngles ) || useTagAngles;
}

destructible_loopfx( tagName, fxName, loopRate )
{
	stage = iw3d_last_stage();
	stage.loop_name = fxName;
	stage.loop_tag = tagName;
	stage.loop_rate = loopRate;
}

destructible_healthdrain( amount, interval )
{
	stage = iw3d_last_stage();
	stage.drain_amount = amount;
	stage.drain_interval = interval;
}

destructible_sound( soundAlias, soundCause )
{
	stage = iw3d_last_stage();
	if ( !isDefined( stage.sounds ) )
	{
		stage.sounds = [];
		stage.sound_causes = [];
	}

	n = stage.sounds.size;
	stage.sounds[ n ] = soundAlias;
	stage.sound_causes[ n ] = soundCause;
}

destructible_loopsound( soundAlias, loopsoundCause )
{
	stage = iw3d_last_stage();
	if ( !isDefined( stage.loop_sounds ) )
	{
		stage.loop_sounds = [];
		stage.loop_sound_causes = [];
	}

	n = stage.loop_sounds.size;
	stage.loop_sounds[ n ] = soundAlias;
	stage.loop_sound_causes[ n ] = loopsoundCause;
}

destructible_anim( animName, animTree, animType )
{
	stage = iw3d_last_stage();
	stage.hop = true;
}

destructible_physics()
{
	stage = iw3d_last_stage();
	stage.physics = true;
}

destructible_explode( force_min, force_max, range, mindamage, maxdamage )
{
	if ( !isDefined( force_min ) )
		return;

	blast = spawnStruct();
	blast.force_min = force_min;
	blast.force_max = force_max;
	blast.range = range;
	blast.min = mindamage;
	blast.max = maxdamage;

	stage = iw3d_last_stage();
	stage.blast = blast;
}

iw3d_lower( text )
{
	if ( !isDefined( text ) )
		return undefined;

	return toLower( text );
}

iw3d_stage( model, tag, health, hidden, zone, cause )
{
	stage = spawnStruct();
	stage.model = model;
	stage.tag = tag;
	stage.health = health;
	stage.hidden = hidden;
	stage.zone = zone;
	stage.cause = cause;
	return stage;
}

iw3d_add_part( first, parentRatio, debrisScale )
{
	part = spawnStruct();
	part.stages = [];
	part.stages[ 0 ] = first;
	part.parent_ratio = parentRatio;
	part.debris_scale = debrisScale;

	kind = level.iw3_destructible_current;
	kind.parts[ kind.parts.size ] = part;
}

iw3d_last_part()
{
	kind = level.iw3_destructible_current;
	return kind.parts[ kind.parts.size - 1 ];
}

iw3d_last_stage()
{
	part = iw3d_last_part();
	return part.stages[ part.stages.size - 1 ];
}

iw3d_kind_of( name )
{
	if ( isDefined( level.iw3_destructible_lookup[ name ] ) )
		return level.iw3_destructible_catalog[ level.iw3_destructible_lookup[ name ] ];

	level.iw3_destructible_current = undefined;
	self [[ level.iw3_destructible_types ]]( name );
	kind = level.iw3_destructible_current;
	level.iw3_destructible_current = undefined;

	if ( !isDefined( kind ) )
		return undefined;

	level.iw3_destructible_lookup[ name ] = level.iw3_destructible_catalog.size;
	level.iw3_destructible_catalog[ level.iw3_destructible_catalog.size ] = kind;

	for ( p = 0; p < kind.parts.size; p++ )
	{
		stages = kind.parts[ p ].stages;
		for ( s = 0; s < stages.size; s++ )
		{
			if ( isDefined( stages[ s ].model ) )
				precacheModel( stages[ s ].model );

			if ( isDefined( stages[ s ].fx_name ) )
				stages[ s ].fx = loadFx( stages[ s ].fx_name );

			if ( isDefined( stages[ s ].loop_name ) )
				stages[ s ].loop = loadFx( stages[ s ].loop_name );
		}
	}

	return kind;
}

iw3d_prepare()
{
	if ( !isDefined( self.destructible_type ) )
		return;

	kind = iw3d_kind_of( self.destructible_type );
	if ( !isDefined( kind ) )
		return;

	self.iw3d_kind = kind;
	self.iw3d_health = [];
	self.iw3d_stage = [];
	self.iw3d_loops = [];

	for ( p = 0; p < kind.parts.size; p++ )
	{
		stages = kind.parts[ p ].stages;
		self.iw3d_stage[ p ] = 0;
		self.iw3d_health[ p ] = stages[ 0 ].health;

		if ( p == 0 )
			continue;

		first = stages[ 0 ].tag;
		for ( s = 1; s < stages.size; s++ )
		{
			tag = stages[ s ].tag;
			if ( isDefined( tag ) && ( !isDefined( first ) || tag != first ) )
				self hidePart( tag );
		}
	}

	if ( self.classname != "script_vehicle" )
		self setCanDamage( true );

	self thread iw3d_listen();
}

iw3d_listen()
{
	self endon( "stop_taking_damage" );

	for ( ;; )
	{
		self waittill( "damage", amount, attacker, direction, point, mod, modelName, tagName, partName );

		if ( !isDefined( amount ) || amount <= 0 )
			continue;

		if ( isDefined( attacker ) && isPlayer( attacker ) )
			self.iw3d_owner = attacker;

		cause = iw3d_cause( mod );

		if ( getDvar( "debug_destructibles" ) == "1" )
			iw3d_trace( amount, point, modelName, tagName );

		if ( !isDefined( modelName ) || modelName == "" )
			modelName = self.model;

		if ( isDefined( tagName ) && tagName == "" )
		{
			if ( isDefined( partName ) && partName != "" && partName != "tag_body" )
				tagName = partName;
			else
				tagName = undefined;
		}

		if ( cause == "splash" )
		{
			self iw3d_spread( int( amount * 2.75 ), point, direction, attacker, cause );
			continue;
		}

		self thread iw3d_hurt( int( amount ), modelName, tagName, point, direction, attacker, cause );
	}
}

iw3d_cause( mod )
{
	if ( !isDefined( mod ) )
		return "unknown";

	switch ( toLower( mod ) )
	{
		case "melee":
		case "mod_melee":
		case "mod_crush":
			return "melee";

		case "bullet":
		case "mod_pistol_bullet":
		case "mod_rifle_bullet":
			return "bullet";

		case "splash":
		case "mod_grenade":
		case "mod_grenade_splash":
		case "mod_projectile":
		case "mod_projectile_splash":
		case "mod_explosive":
			return "splash";

		case "mod_impact":
			return "impact";
	}

	return "unknown";
}

iw3d_trace( amount, point, modelName, tagName )
{
	if ( isDefined( point ) )
		print3d( point, ".", ( 1, 1, 1 ), 1.0, 0.5, 100 );

	iPrintLn( "destructible damage " + amount );

	if ( isDefined( modelName ) )
		iPrintLn( "destructible model " + modelName );

	if ( isDefined( tagName ) )
		iPrintLn( "destructible tag " + tagName );
}

iw3d_accepts( stage, cause )
{
	if ( !isDefined( stage.cause ) )
		return true;

	if ( cause == "impact" )
		return false;

	return !( stage.cause == "no_melee" && cause == "melee" );
}

iw3d_find_part( kind, modelName, tagName )
{
	if ( !isDefined( tagName ) )
	{
		if ( toLower( modelName ) == toLower( self.model ) )
			return 0;

		return -1;
	}

	for ( p = 0; p < kind.parts.size; p++ )
	{
		stage = kind.parts[ p ].stages[ self.iw3d_stage[ p ] ];
		if ( !isDefined( stage ) || !isDefined( stage.model ) || !isDefined( stage.tag ) )
			continue;

		if ( stage.tag == tagName )
			return p;
	}

	return -1;
}

iw3d_hurt( amount, modelName, tagName, point, direction, attacker, cause )
{
	kind = self.iw3d_kind;
	if ( !isDefined( kind ) || kind.parts.size == 0 )
		return;

	part = self iw3d_find_part( kind, modelName, tagName );
	if ( part < 0 )
		return;

	stages = kind.parts[ part ].stages;
	refill = false;

	for ( ;; )
	{
		index = self.iw3d_stage[ part ];
		if ( index >= stages.size )
			return;

		ratio = kind.parts[ part ].parent_ratio;
		if ( isDefined( ratio ) && cause != "splash" )
			self thread iw3d_relay( int( amount * ratio ), attacker, direction, point, cause );

		if ( !isDefined( stages[ index ].health ) || !isDefined( self.iw3d_health[ part ] ) )
			return;

		if ( refill )
			self.iw3d_health[ part ] = stages[ index ].health;

		if ( iw3d_accepts( stages[ index ], cause ) )
		{
			if ( cause == "melee" || cause == "impact" )
				amount = 100000;

			self.iw3d_health[ part ] -= amount;
		}

		remaining = self.iw3d_health[ part ];
		if ( remaining > 0 )
			return;

		amount = int( 0 - remaining );
		self.iw3d_stage[ part ] = index + 1;
		left = stages[ index ];
		next = stages[ index + 1 ];

		self iw3d_silence( part );

		if ( isDefined( next ) )
		{
			if ( part == 0 )
			{
				if ( isDefined( next.model ) )
				{
					self setModel( next.model );

					if ( !isDefined( left.blast ) )
						self iw3d_restore();
				}
			}
			else
			{
				if ( isDefined( tagName ) )
					self hidePart( tagName );

				tagName = next.tag;
				if ( isDefined( next.model ) && isDefined( next.tag ) )
					self showPart( next.tag );
			}
		}

		if ( isDefined( left.fx ) )
		{
			self notify( "iw3d_fx" + part );
			if ( left.fx_oriented )
				playFxOnTag( left.fx, self, left.fx_tag );
			else
				playFx( left.fx, self getTagOrigin( left.fx_tag ), ( 0, 0, 100 ) );
		}

		if ( isDefined( left.loop ) )
		{
			self notify( "iw3d_fx" + part );
			self thread iw3d_repeat( left.loop, left.loop_tag, left.loop_rate, part );
		}

		if ( !isDefined( self.iw3d_exploded ) && isDefined( left.hop ) && part == 0 )
			self thread iw3d_hop();

		if ( !isDefined( self.iw3d_exploded ) && isDefined( left.sounds ) )
		{
			for ( i = 0; i < left.sounds.size; i++ )
			{
				if ( !isDefined( left.sound_causes[ i ] ) || left.sound_causes[ i ] == cause )
					self thread iw3d_sound( left.sounds[ i ], left.tag );
			}
		}

		if ( isDefined( left.loop_sounds ) )
		{
			for ( i = 0; i < left.loop_sounds.size; i++ )
			{
				if ( isDefined( left.loop_sound_causes[ i ] ) && left.loop_sound_causes[ i ] != cause )
					continue;

				alias = left.loop_sounds[ i ];
				self thread iw3d_loop_sound( alias, left.tag );

				key = "" + part;
				if ( !isDefined( self.iw3d_loops[ key ] ) )
					self.iw3d_loops[ key ] = [];

				self.iw3d_loops[ key ][ self.iw3d_loops[ key ].size ] = "iw3d_stop" + alias;
			}
		}

		if ( isDefined( left.drain_amount ) )
		{
			self notify( "iw3d_drain" + part );
			if ( left.drain_amount > 0 )
				self thread iw3d_drain( left.drain_amount, left.drain_interval, part, left.model, left.tag );
		}

		if ( isDefined( left.blast ) )
			self thread iw3d_blast( part, left.blast );

		if ( isDefined( left.physics ) )
		{
			velocity = point;
			if ( isDefined( attacker ) )
				velocity = vectorNormalize( point - attacker.origin ) * 200;

			self thread iw3d_launch( left, point, velocity );
			return;
		}

		refill = true;
	}
}

iw3d_restore()
{
	kind = self.iw3d_kind;
	for ( p = 1; p < kind.parts.size; p++ )
	{
		stages = kind.parts[ p ].stages;
		index = self.iw3d_stage[ p ];

		shown = undefined;
		if ( index < stages.size && isDefined( stages[ index ].model ) )
			shown = stages[ index ].tag;

		for ( s = 0; s < stages.size; s++ )
		{
			tag = stages[ s ].tag;
			if ( isDefined( tag ) && ( !isDefined( shown ) || tag != shown ) )
				self hidePart( tag );
		}
	}
}

iw3d_silence( part )
{
	key = "" + part;
	if ( !isDefined( self.iw3d_loops[ key ] ) )
		return;

	for ( i = 0; i < self.iw3d_loops[ key ].size; i++ )
		self notify( self.iw3d_loops[ key ][ i ] );

	self.iw3d_loops[ key ] = undefined;
}

)gsc",
    R"gsc(iw3d_spread( amount, point, direction, attacker, cause )
{
	if ( amount <= 0 || isDefined( self.iw3d_exploded ) )
		return;

	kind = self.iw3d_kind;
	if ( !isDefined( kind ) )
		return;

	targets = [];
	nearest = undefined;

	for ( p = 0; p < kind.parts.size; p++ )
	{
		stages = kind.parts[ p ].stages;
		for ( s = 0; s < stages.size; s++ )
		{
			if ( !isDefined( stages[ s ].model ) )
				continue;

			target = spawnStruct();
			target.model = stages[ s ].model;

			if ( p == 0 )
			{
				target.distance = distance( point, self.origin );
			}
			else
			{
				target.tag = stages[ s ].tag;
				target.distance = distance( point, self getTagOrigin( target.tag ) );
			}

			if ( !isDefined( nearest ) || target.distance < nearest )
				nearest = target.distance;

			targets[ targets.size ] = target;
		}
	}

	for ( i = 0; i < targets.size; i++ )
	{
		share = amount - ( targets[ i ].distance * 1.4 - nearest );
		if ( share <= 0 || isDefined( self.iw3d_exploded ) )
			continue;

		self thread iw3d_hurt( share, targets[ i ].model, targets[ i ].tag, point, direction, attacker, cause );
	}
}

iw3d_relay( amount, attacker, direction, point, cause )
{
	if ( isDefined( level.iw3_destructible_relay ) )
		return;

	level.iw3_destructible_relay = true;
	waittillframeend;

	if ( !isDefined( self.iw3d_exploded ) )
		self notify( "damage", amount, attacker, direction, point, cause, "", "" );

	level.iw3_destructible_relay = undefined;
}

iw3d_repeat( fx, tag, rate, part )
{
	self endon( "iw3d_fx" + part );

	for ( ;; )
	{
		playFxOnTag( fx, self, tag );
		wait rate;
	}
}

iw3d_drain( amount, interval, part, modelName, tagName )
{
	self endon( "iw3d_drain" + part );

	wait interval;
	while ( isDefined( self.iw3d_health[ part ] ) && self.iw3d_health[ part ] > 0 )
	{
		self notify( "damage", amount, self, ( 0, 0, 0 ), ( 0, 0, 0 ), "MOD_UNKNOWN", modelName, tagName );
		wait interval;
	}
}

iw3d_launch( stage, point, velocity )
{
	self hidePart( stage.tag );

	if ( getDvar( "destructibles_enable_physics" ) == "0" )
		return;

	if ( level.iw3_destructible_debris.size >= level.iw3_destructible_debris_limit )
		iw3d_discard( level.iw3_destructible_debris[ 0 ] );

	piece = spawn( "script_model", self getTagOrigin( stage.tag ) );
	piece.angles = self getTagAngles( stage.tag );
	piece setModel( stage.model );
	level.iw3_destructible_debris[ level.iw3_destructible_debris.size ] = piece;

	piece physicsLaunchClient( point, velocity );
}

iw3d_discard( piece )
{
	kept = [];
	for ( i = 0; i < level.iw3_destructible_debris.size; i++ )
	{
		if ( level.iw3_destructible_debris[ i ] != piece )
			kept[ kept.size ] = level.iw3_destructible_debris[ i ];
	}

	level.iw3_destructible_debris = kept;
	piece delete();
}

iw3d_blast( part, blast )
{
	if ( isDefined( self.iw3d_exploded ) )
		return;

	self.iw3d_exploded = true;

	if ( self.classname == "script_vehicle" )
		self notify( "death" );

	wait 0.05;

	kind = self.iw3d_kind;
	stage = kind.parts[ part ].stages[ self.iw3d_stage[ part ] ];
	origin = self.origin;
	if ( isDefined( stage ) && isDefined( stage.tag ) )
		origin = self getTagOrigin( stage.tag );

	self notify( "damage", blast.max, self, ( 0, 0, 0 ), origin, "MOD_EXPLOSIVE", "", "" );
	waittillframeend;

	for ( p = kind.parts.size - 1; p >= 0; p-- )
	{
		if ( p == part )
			continue;

		scale = kind.parts[ p ].debris_scale;
		if ( !isDefined( scale ) || scale <= 0 )
			continue;

		stages = kind.parts[ p ].stages;
		index = self.iw3d_stage[ p ];
		if ( index >= stages.size )
			index = stages.size - 1;

		debris = stages[ index ];
		if ( !isDefined( debris.model ) || !isDefined( debris.tag ) )
			continue;

		at = self getTagOrigin( debris.tag );
		velocity = vectorNormalize( at - origin ) * ( randomFloatRange( blast.force_min, blast.force_max ) * scale );
		self thread iw3d_launch( debris, at, velocity );
	}

	self notify( "stop_taking_damage" );
	wait 0.05;

	if ( isDefined( self.iw3d_owner ) )
	{
		self radiusDamage( origin + ( 0, 0, 80 ), blast.range, blast.max, blast.min, self.iw3d_owner );
		self.iw3d_owner notify( "destroyed_car" );
	}
	else
	{
		self radiusDamage( origin + ( 0, 0, 80 ), blast.range, blast.max, blast.min );
	}
}

iw3d_hop()
{
	self moveZ( 16, 0.3, 0, 0.2 );
	self rotatePitch( 10, 0.3, 0, 0.2 );
	wait 0.3;
	self moveZ( -16, 0.3, 0.15, 0 );
	self rotatePitch( -10, 0.3, 0.15, 0 );
}

iw3d_sound( alias, tag )
{
	if ( isDefined( tag ) )
	{
		emitter = spawn( "script_origin", self getTagOrigin( tag ) );
		emitter linkTo( self, tag, ( 0, 0, 0 ), ( 0, 0, 0 ) );
	}
	else
	{
		emitter = spawn( "script_origin", self.origin );
		emitter.angles = self.angles;
		emitter linkTo( self );
	}

	emitter playSound( alias );
	wait 5;
	emitter delete();
}

iw3d_loop_sound( alias, tag )
{
	if ( isDefined( tag ) )
		emitter = spawn( "script_origin", self getTagOrigin( tag ) );
	else
		emitter = spawn( "script_origin", self.origin );

	emitter playLoopSound( alias );
	self waittill( "iw3d_stop" + alias );
	emitter stopLoopSound( alias );
	emitter delete();
}
)gsc",
  };
}
