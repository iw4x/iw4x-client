#pragma once

#include "WeaponRecord.hpp"

extern "C"
{
  void IW3_Weapon_GrenadeFireStub ();
  void IW3_Weapon_RocketFireStub ();
  void IW3_Weapon_StickinessStub ();
  void IW3_Weapon_CrosshairOffsetStub ();
  void IW3_Weapon_TurretUseHeightStub ();

  bool IW3_Weapon_SuppressesMissileFire (unsigned int weapon);
  bool IW3_Weapon_SkipsStick (const Game::WeaponDef* def, unsigned int entity);
  float IW3_Weapon_CrosshairOffset (const Game::cg_s* cg, const Game::WeaponDef* def);
  bool IW3_Weapon_IgnoresTurretUseHeight (const Game::gentity_s* turret);
}

namespace Components::IW3
{
  class Weapon : public Component
  {
  public:
    Weapon ();

    static std::optional<WeaponRecord>
    Find (const Game::WeaponDef* def);

    static bool
    SuppressesMissileFire (unsigned int weapon);

    static bool
    SkipsStick (const Game::WeaponDef* def, unsigned int entity);

    static float
    CrosshairOffset (const Game::cg_s* cg, const Game::WeaponDef* def);

    static bool
    IgnoresTurretUseHeight (const Game::gentity_s* turret);

  private:
    static int
    SelectEventTracer (int local_client, Game::WeaponDef* def, Game::centity_s* cent);

    static int
    SelectPredictedTracer (int local_client, Game::WeaponDef* def, Game::centity_s* cent);

    static void
    HideViewModelTags (Game::DObj* obj, unsigned int weapon);
  };
}
