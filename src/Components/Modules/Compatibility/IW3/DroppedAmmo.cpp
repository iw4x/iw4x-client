#include "DroppedAmmo.hpp"
#include "Weapon.hpp"

namespace Components::IW3
{
  namespace
  {
    constexpr std::uintptr_t drop_ammo = 0x14016E2B0;
    constexpr std::uintptr_t drop_ammo_calls[] = {0x14016C696, 0x14016D62B, 0x14016E95D};

    using drop_ammo_t = int (*) (char* item, int weapon);
    using random_t = int (*) ();
    using clip_size_t = int (*) (void* ps, int weapon);
    using left_handed_t = int (*) (const Game::WeaponDef* def);

    const auto game_random (reinterpret_cast<random_t> (0x1401ACAA0));
    const auto clip_size (reinterpret_cast<clip_size_t> (0x14009D240));
    const auto left_handed (reinterpret_cast<left_handed_t> (0x14009D8D0));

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
    constexpr std::size_t slot_count = 2;
    constexpr std::size_t item_flags = 0x190;
    constexpr char item_flag_dual = 4;

    bool
    iw3_clip (int weapon)
    {
      std::optional<WeaponRecord> r (Weapon::Find (Game::BG_GetWeaponDef (weapon)));
      return r && r->dropped_clip;
    }

    int
    iw3_clip_amount (int size)
    {
      return size == 1 ? 1 : game_random () % (size + 1);
    }

    int
    iw4_clip_amount (const Game::WeaponDef& def, int size)
    {
      if (size == 1)
        return 1;

      int p (def.ammoDropClipPercentMax);

      if (def.ammoDropClipPercentMax > def.ammoDropClipPercentMin)
        p = def.ammoDropClipPercentMin + game_random () % (def.ammoDropClipPercentMax - def.ammoDropClipPercentMin + 1);

      return static_cast<int> (static_cast<float> (size) * (static_cast<float> (p) / 100.0f) + 0.5f);
    }

    int
    clip_amount (int weapon, const Game::WeaponCompleteDef& complete)
    {
      int size (clip_size (nullptr, weapon));

      if (!iw3_clip (weapon))
        return iw4_clip_amount (*Game::BG_GetWeaponDef (weapon), size);

      int c (iw3_clip_amount (size));

      if (*Game::com_developer != nullptr && (*Game::com_developer)->current.integer != 0)
        Logger::Print ("Dropped {}: IW3 clip {} of {}\n", complete.szInternalName, c, size);

      return c;
    }

    int
    drop_iw3 (char* item, int weapon)
    {
      int total (0);

      for (std::size_t s (0); s != slot_count && weapon > 0; ++s)
      {
        slot& r (*reinterpret_cast<slot*> (item + slot_offset + s * slot_size));

        const Game::WeaponDef* def (Game::BG_GetWeaponDef (weapon));

        if (!def->noDualWield && left_handed (def) && (item[item_flags] & item_flag_dual) != 0)
          r.dual = true;

        if (def->iSharedAmmoCapIndex >= 0 && s != 0)
          break;

        const Game::WeaponCompleteDef* complete (Game::BG_GetWeaponCompleteDef (weapon));

        int lo (std::min (def->ammoDropStockMin, complete->ammoDropStockMax));
        int hi (std::max (def->ammoDropStockMin, complete->ammoDropStockMax));

        int stock (0);
        int clip[2] {0, 0};

        if (hi >= 0)
        {
          stock = std::max (0, lo + game_random () % (hi - lo + 1));

          if (stock > 0)
          {
            for (int h (0); h <= (r.dual ? 1 : 0); ++h)
            {
              clip[h] = std::min (clip_amount (weapon, *complete), stock);
              stock -= clip[h];
            }
          }
        }

        r.weapon = weapon;
        r.stock = stock;
        r.clip[0] = clip[0];
        r.clip[1] = clip[1];

        total += r.stock + r.clip[0] + r.clip[1];

        weapon = static_cast<int> (complete->altWeaponIndex);
      }

      return total;
    }
  }

  int DroppedAmmo::
  Drop (char* item, int weapon)
  {
    if (weapon > 0)
    {
      int alt (static_cast<int> (Game::BG_GetWeaponCompleteDef (weapon)->altWeaponIndex));

      if (iw3_clip (weapon) || (alt > 0 && iw3_clip (alt)))
        return drop_iw3 (item, weapon);
    }

    return reinterpret_cast<drop_ammo_t> (drop_ammo) (item, weapon);
  }

  DroppedAmmo::
  DroppedAmmo ()
  {
    for (std::uintptr_t c: drop_ammo_calls)
    {
      Utils::Hook (c, Drop, HOOK_CALL).install ()->quick ();
    }
  }
}
