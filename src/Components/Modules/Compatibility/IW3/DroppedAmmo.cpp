#include "DroppedAmmo.hpp"
#include "WeaponCompat.hpp"

namespace Components
{
  namespace
  {
    // The function responsible for establishing the amount of ammunition
    // carried by a dropped weapon is at 0x14016E2B0. We intercept its
    // three callers so that we can decide whether the weapon being
    // dropped requires the corresponding IW3 behaviour.
    //
    // Note that for the overwhelming majority of weapons there is nothing
    // for us to do here. By replacing the calls to the function we retain
    // the original implementation, which we can invoke directly in these
    // cases.
    //
    // For weapons requiring the IW3 clip selection rule, we need to
    // reproduce enough of the original function to incorporate the
    // different calculation. We retain its use of the game's random
    // number generator and the functions it consults to establish the
    // effective clip size and the availability of a left-handed weapon.
    // This keeps these aspects of the calculation subject to the same
    // rules as they would be in the original implementation.
    //
    constexpr std::uintptr_t drop_ammo = 0x14016E2B0;
    constexpr std::uintptr_t drop_ammo_calls[] = {0x14016C696, 0x14016D62B, 0x14016E95D};

    using drop_ammo_t = int (*) (char* item, int weapon);
    using random_t = int (*) ();
    using clip_size_t = int (*) (void* ps, int weapon);
    using left_handed_t = int (*) (const Game::WeaponDef* def);

    const auto game_random = reinterpret_cast<random_t> (0x1401ACAA0);
    const auto clip_size = reinterpret_cast<clip_size_t> (0x14009D240);
    const auto left_handed = reinterpret_cast<left_handed_t> (0x14009D8D0);

    // The ammunition carried by a dropped weapon is described by a small
    // array of records embedded in the item entity. The first record
    // describes the weapon being dropped and the second describes its
    // alternate weapon, if any.
    //
    // Each record has room for the remaining stock ammunition and the
    // contents of two clips. The second clip is only of interest in the
    // dual-wield case. The weapon index identifies the weapon to which
    // these amounts belong and the dual flag indicates whether the
    // record describes a pair of weapons.
    //
    // In the executable the array begins at offset 0x1BC into the item
    // entity, with successive records being 0x14 bytes apart. We describe
    // the relevant portion of the entity here since there is little
    // reason for the ammunition calculation to concern itself with the
    // remainder of its representation.
    //
    // Note that the weapon definition fields used below correspond to
    // the ones accessed by the original implementation. We check their
    // offsets against those observed in the executable since any
    // discrepancy would call into question whether we are reproducing
    // the same calculation in the first place.
    //
    struct slot
    {
      int stock;
      int clip[2];
      int weapon;
      bool dual;
    };

    static_assert (offsetof (slot, weapon) == 0x0C && offsetof (slot, dual) == 0x10);
    static_assert (offsetof (Game::WeaponDef, iSharedAmmoCapIndex) == 0x370);
    static_assert (offsetof (Game::WeaponDef, ammoDropStockMin) == 0x538);
    static_assert (offsetof (Game::WeaponDef, ammoDropClipPercentMin) == 0x53C);
    static_assert (offsetof (Game::WeaponDef, ammoDropClipPercentMax) == 0x540);
    static_assert (offsetof (Game::WeaponDef, noDualWield) == 0x873);
    static_assert (offsetof (Game::WeaponCompleteDef, altWeaponIndex) == 0x58);
    static_assert (offsetof (Game::WeaponCompleteDef, ammoDropStockMax) == 0x78);

    constexpr std::size_t slot_offset = 0x1BC;
    constexpr std::size_t slot_size = 0x14;
    constexpr std::size_t item_flags = 0x190;
  }

  bool DroppedAmmo::IW3Clip(const Game::WeaponDef& def)
  {
    auto r (WeaponCompat::Find (&def));
    return r && r->iw3_dropped_clip;
  }

  int DroppedAmmo::IW3ClipAmount(int clipSize, const std::function<int()>& next)
  {
    if (clipSize == 1)
      return 1;

    return next () % (clipSize + 1);
  }

  int DroppedAmmo::Drop(char* item, int weapon)
  {
    // The decision to use our implementation needs to account for both
    // weapons that may be processed by the original function. In
    // particular, a converted weapon may have an alternate weapon whose
    // compatibility requirements differ from those of the weapon itself.
    //
    // Checking only the weapon supplied by the caller would leave us
    // using the IW4 calculation for an alternate weapon requesting the
    // IW3 rule if the primary weapon happened to have no such requirement.
    //
    // Note that the scope of the check follows that of the ammunition
    // calculation itself. The dropped item has room for two weapon
    // records and the original function deals with the supplied weapon
    // and its immediate alternate. There is no reason for us to follow
    // the alternate weapon references beyond that.
    //
    // If neither of the two weapons requires our intervention, we can
    // leave the entire operation to the original implementation.
    //
    bool iw3 (false);

    if (weapon > 0)
    {
      iw3 = IW3Clip (*Game::BG_GetWeaponDef (weapon));

      int alt (static_cast<int> (Game::BG_GetWeaponCompleteDef (weapon)->altWeaponIndex));

      if (alt > 0)
        iw3 = iw3 || IW3Clip (*Game::BG_GetWeaponDef (alt));
    }

    if (!iw3)
      return reinterpret_cast<drop_ammo_t> (drop_ammo) (item, weapon);

    return DropIW3 (item, weapon);
  }

  // The implementation of the stock ammunition drop function
  // (iw4x.exe 0x14016E2B0), with the calculation of the clip amount
  // adjusted for weapons requesting the IW3 behaviour.
  //
  // One difficulty with introducing this seemingly small change is that
  // the selection of the clip amount is intertwined with the rest of
  // the ammunition calculation. The function first establishes the
  // amount of ammunition available to the dropped weapon and then
  // distributes some of it to the clips, leaving the remainder in
  // the weapon's stock ammunition.
  //
  // In particular, the clip amount cannot be adjusted independently
  // after the original function has finished. By then the corresponding
  // amount has already been deducted from the stock, and in the
  // dual-wield case the calculation for the second clip has been made
  // using the ammunition left after filling the first. Changing the
  // result afterwards would require accounting for these interactions
  // and potentially obtaining further random values.
  //
  // So we reproduce the original function here, making the substitution
  // at the point where it determines how much ammunition it would like
  // to put in the clip. The selected amount is subsequently constrained
  // by the available stock in exactly the same way as in IW4.
  //
  // Note that entering this function doesn't imply that both weapons
  // associated with the item require the IW3 behaviour. Nor can we make
  // that assumption about the alternate weapon simply from what we know
  // of the primary one. We establish the compatibility requirements of
  // the weapon being processed at the point of the clip calculation
  // and use the corresponding rule for that weapon.
  //
  // Some care is necessary to retain the original treatment of shared
  // ammunition pools, dual-wielded weapons and weapons for which the
  // ammunition drop is disabled. In particular, we preserve the conditions
  // under which the original function obtains a random value and the
  // order in which it obtains them, except where a different draw is
  // explicitly required by the IW3 clip selection rule.
  //
  // The latter is significant since the generator belongs to the game
  // and presumably supplies random values to other parts of the server.
  // An unnecessary random draw here would affect operations subsequent
  // to the ammunition drop.
  //
  // @@ If we discover a discrepancy between the stock behaviour of this
  //    function and that of the executable, we should fix it here
  //    independently of whether it has any bearing on the ammunition
  //    amounts produced by the IW3 clip rule.
  //
  int DroppedAmmo::DropIW3(char* item, int weapon)
  {
    int total_dropped (0);

    for (std::size_t s (0); s != 2; ++s)
    {
      auto& r (*reinterpret_cast<slot*> (item + slot_offset + s * slot_size));

      if (weapon <= 0)
        continue;

      const Game::WeaponDef* def (Game::BG_GetWeaponDef (weapon));

      if (!def->noDualWield && left_handed (def) && (item[item_flags] & 4) != 0)
        r.dual = true;

      if (def->iSharedAmmoCapIndex >= 0 && s != 0)
        break;

      const Game::WeaponCompleteDef* complete (Game::BG_GetWeaponCompleteDef (weapon));

      int lo (std::min (def->ammoDropStockMin, complete->ammoDropStockMax));
      int hi (std::max (def->ammoDropStockMin, complete->ammoDropStockMax));

      int stock (0);
      int clip[2] = {0, 0};

      if (hi >= 0)
      {
        stock = lo + game_random () % (hi - lo + 1);

        if (stock > 0)
        {
          for (int h (0); h <= (r.dual ? 1 : 0); ++h)
          {
            int size (clip_size (nullptr, weapon));
            const Game::WeaponDef* d (Game::BG_GetWeaponDef (weapon));

            int c;

            if (IW3Clip (*d))
            {
              c = IW3ClipAmount (size, game_random);

              if (*Game::com_developer && (*Game::com_developer)->current.integer)
                Logger::Print ("Dropped {}: IW3 clip {} of {}\n",
                               complete->szInternalName, c, size);
            }
            else if (size == 1)
              c = 1;
            else
            {
              int p (d->ammoDropClipPercentMax);

              if (d->ammoDropClipPercentMax > d->ammoDropClipPercentMin)
              {
                int n (d->ammoDropClipPercentMax - d->ammoDropClipPercentMin + 1);
                int v (game_random () % n);

                p = d->ammoDropClipPercentMin + v;
              }

              c = static_cast<int> (static_cast<float> (size) * (static_cast<float> (p) / 100.0f) + 0.5f);
            }

            if (c >= stock)
            {
              clip[h] = stock;
              stock = 0;
            }
            else
            {
              clip[h] = c;
              stock -= c;
            }
          }
        }
        else
          stock = 0;
      }

      r.weapon = weapon;
      r.stock = stock;
      r.clip[0] = clip[0];
      r.clip[1] = clip[1];

      weapon = static_cast<int> (complete->altWeaponIndex);

      total_dropped += r.stock + r.clip[0] + r.clip[1];
    }

    return total_dropped;
  }

  DroppedAmmo::DroppedAmmo()
  {
    for (auto call : drop_ammo_calls)
    {
      Utils::Hook (call, Drop, HOOK_CALL).install ()->quick ();
    }
  }
}
