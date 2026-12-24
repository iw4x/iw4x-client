#pragma once

#include "WeaponCompatRecord.hpp"

extern "C"
{
  void WeaponCompat_GrenadeFireStub();
  void WeaponCompat_RocketFireStub();
  void WeaponCompat_StickinessStub();
  void WeaponCompat_CrosshairOffsetStub();
  float WeaponCompat_CrosshairOffset(const Game::cg_s* cg, const Game::WeaponDef* def);
  bool WeaponCompat_SuppressesMissileFire(unsigned int weapon);
  bool WeaponCompat_SkipsStick(const Game::WeaponDef* def, unsigned int entity);
}

namespace Components
{
  // The premise of weapon compatibility is that there are certain aspects
  // of a weapon's behaviour in the originating game that we cannot express
  // in terms of an IW4 weapon definition. In some cases we can arrive at a
  // perfectly valid IW4 weapon definition during conversion and still end
  // up with a weapon that behaves quite differently once loaded into the
  // game.
  //
  // The arrangement we have with the converter is that, if it encounters
  // such a case, it can ask the runtime to reproduce the corresponding
  // behaviour on behalf of the converted weapon. The request takes the
  // form of a rawfile named:
  //
  //   iw4x/compatibility/iw3/weapon/<weapon name>
  //
  // We associate the rawfile with the weapon by name and expect it to be
  // carried in the fastfile containing the converted weapon. The first
  // line identifies the format of the record, including its version.
  // Each subsequent line describes some behaviour that the converter
  // expects us to provide, together with whatever information we need
  // to reproduce it. For example:
  //
  //   iw4x weapon compatibility 2
  //   gameplay iw3_dropped_clip
  //   gameplay iw3_missile_fire
  //   gameplay iw3_stickiness
  //   renderer iw3_tracer <chance> <first person chance>
  //   renderer iw3_ads_crosshair
  //   renderer iw3_hide_tags
  //
  // Note that the absence of such a record is the usual case. As far as
  // IW4x is concerned, a weapon for which we cannot find a compatibility
  // record is an ordinary IW4 weapon and should continue to behave as
  // such. In particular, neither the stock IW4 zones nor the IW4MS zones
  // have these records. The compatibility behaviour is confined to the
  // weapons for which the converter has explicitly requested it.
  //
  // The need for iw3_missile_fire comes from a difference in how the two
  // games go about notifying the game script of a projectile being fired.
  // IW4 issues a "missile_fire" notify when firing rockets and grenades
  // that arm after travelling a certain distance. There is no corresponding
  // notify in IW3. A script accompanying a weapon converted from IW3 may
  // have been written with precisely this behaviour in mind, so we arrange
  // for the server to omit the notify for such weapons. The rest of the
  // projectile firing mechanism remains the same.
  //
  // There is a somewhat less obvious difference in the handling of sticky
  // projectiles. In IW3, a sticky projectile that hits a client is left at
  // the position at which the impact took place. IW4 attaches the projectile
  // to the client in much the same way as it would attach it to any other
  // entity. This has an unfortunate implication for projectiles whose
  // stickiness permits them to stick to everything, namely that attaching
  // one to a client causes it to explode. With iw3_stickiness we reproduce
  // the IW3 treatment of clients for the weapon in question.
  //
  // The crosshair of a weapon in IW3 undergoes a vertical displacement as
  // the weapon transitions into ADS, provided we are drawing a non-dynamic
  // crosshair. The displacement is derived from the weapon's ADS aim pitch
  // and follows the progress of the crosshair's alpha fade. IW4 performs
  // the fade without the corresponding displacement. The iw3_ads_crosshair
  // capability asks us to account for this displacement in the vertical
  // offset that IW4 already uses to position the crosshair.
  //
  // The interpretation of the weapon's hide tags is different in the two
  // games. In IW3, a hide tag affects the view model bone identified by
  // that tag. In IW4, hiding the bone has the effect of hiding the part of
  // the model hierarchy rooted at that bone. For a weapon converted from
  // IW3 this may result in considerably more of the view model disappearing
  // than was intended by its author. With iw3_hide_tags we reproduce the
  // original interpretation of the weapon's hide tags.
  //
  // One aspect of the record format that warrants some explanation is
  // the distinction between gameplay and renderer capabilities. Consider
  // what happens if a map is converted using a version of the converter
  // that knows about a capability introduced in a newer version of IW4x
  // than the one running the map.
  //
  // For gameplay capabilities, the server is responsible for providing
  // the behaviour the converter has described in the record. If we cannot
  // provide some part of that behaviour, then we cannot make the same
  // guarantees about the weapon as the converter did. We treat this as
  // a failure to load the level.
  //
  // For renderer capabilities we have some latitude in this respect. A
  // client that encounters a renderer capability it doesn't know about
  // can still draw the weapon using the corresponding IW4 behaviour and
  // participate in the game. We issue a diagnostic in this case so that
  // there is at least some indication as to why the weapon may appear
  // differently on that particular client.
  //
  // A malformed record presents much the same problem except that we
  // cannot establish what the converter was asking of us in the first
  // place. The server refuses to start the level and the client proceeds
  // as if the weapon had no compatibility record.
  //
  class WeaponCompat : public Component
  {
  public:
    WeaponCompat();

    using Record = WeaponCompatRecord::Record;

    // Look up the compatibility record associated with this weapon, if
    // any, and return its parsed representation.
    //
    // Note that for the purposes of the caller there is no useful
    // distinction between a weapon without a compatibility record and
    // one whose record we have determined cannot be used. In either case
    // there is no compatibility behaviour for the caller to act upon.
    // In the latter case we take care of reporting the problem here,
    // once per weapon for the duration of the map.
    //
    static std::optional<Record>
    Find(const Game::WeaponDef* def);

    // Determine whether the "missile_fire" notify should be suppressed
    // when the server fires this weapon.
    //
    // We are only interested in weapons for which the converter has
    // requested the IW3 projectile firing behaviour. For every other
    // weapon we let the server issue the notify as it ordinarily would.
    //
    static bool
    SuppressesMissileFire(unsigned int weapon);

    // Determine whether we need to leave the projectile at the position
    // of the impact when processing a collision with this entity.
    //
    // The decision depends on whether the weapon requests the IW3
    // stickiness behaviour and, if it does, whether this particular
    // combination of stickiness and entity is one for which IW3 would
    // have skipped attaching the projectile.
    //
    static bool
    SkipsStick(const Game::WeaponDef* def, unsigned int entity);

    // Return the vertical offset to use when drawing the non-dynamic
    // crosshair of the current weapon.
    //
    // We start with the offset IW4 would ordinarily use, which comes from
    // cg_crosshairVerticalOffset. If the weapon requests the IW3 crosshair
    // behaviour, we account for the additional displacement that would
    // have taken place at the current point in the weapon's ADS transition.
    // This preserves the effect of the dvar for converted weapons, including
    // during the portion of the transition in which the crosshair is moving.
    //
    static float
    CrosshairOffset(const Game::cg_s* cg, const Game::WeaponDef* def);

  private:
    static void
    HideViewModelTags(Game::DObj* obj, unsigned int weapon);

    static int
    SelectEventTracer(int localClientNum, Game::WeaponDef* def, Game::centity_s* cent);

    static int
    SelectPredictedTracer(int localClientNum, Game::WeaponDef* def, Game::centity_s* cent);

    static int
    SelectTracer(int localClientNum, Game::WeaponDef* def, Game::centity_s* cent, bool predicted);
  };
}
