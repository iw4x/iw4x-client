#include "Weapon.hpp"

#include "Components/Modules/Events.hpp"

#include <cmath>
#include <random>
#include <unordered_set>

namespace Components::IW3
{
  namespace
  {
    constexpr std::uintptr_t select_tracer = 0x14024E280;
    constexpr std::uintptr_t select_event_tracer_call = 0x1400C1EC6;
    constexpr std::uintptr_t select_predicted_tracer_call = 0x1400C6810;

    constexpr std::uintptr_t load_penetration_table = 0x14009CA30;
    constexpr std::uintptr_t load_penetration_table_call = 0x14019D4FA;

    constexpr std::uintptr_t grenade_fire_notify = 0x140170F78;
    constexpr std::uintptr_t rocket_fire_notify = 0x140171646;
    constexpr std::uintptr_t missile_stick = 0x14016F7C6;
    constexpr std::uintptr_t turret_use_height = 0x14018ECDD;

    constexpr std::uintptr_t crosshair_offset = 0x1400B9150;
    constexpr std::uintptr_t crosshair_offset_call = 0x1400A98F4;
    constexpr std::size_t cg_weapon_pos_frac = 0x2C0;
    constexpr std::size_t cg_position_to_ads = 0x3340;
    constexpr std::size_t cg_tan_half_fov_y = 0x6A7B4;

    constexpr std::uintptr_t hide_tags = 0x14009DE80;
    constexpr std::uintptr_t hide_view_model_tags_call = 0x1400C75ED;
    constexpr std::uintptr_t dobj_set_hide_part_bits = 0x1402AB1E0;

    constexpr std::size_t hide_tag_count = 32;
    constexpr int tracer_random_range = 32768;
    constexpr float degrees_to_radians = 0.0174532925f;

    static_assert (offsetof (Game::gentity_s, s.weapon) == 0xCC);

    Common::RecordCache<const Game::WeaponDef*, std::optional<WeaponRecord>> records;

    std::mutex reported_mutex;
    std::unordered_set<const Game::WeaponDef*> reported_missile_fire;

    std::mutex tracer_mutex;
    std::minstd_rand tracer_random (std::random_device {} ());

    bool
    developer ()
    {
      return *Game::com_developer != nullptr && (*Game::com_developer)->current.integer != 0;
    }

    const char*
    weapon_name (const Game::WeaponDef* def)
    {
      for (unsigned int i (1), n (Game::BG_GetNumWeapons ()); i < n; ++i)
      {
        const Game::WeaponCompleteDef* c (Game::BG_GetWeaponCompleteDef (i));

        if (c != nullptr && c->weapDef == def)
          return c->szInternalName;
      }

      return nullptr;
    }

    const char*
    printable_name (const Game::WeaponDef* def)
    {
      const char* n (weapon_name (def));
      return n != nullptr ? n : "?";
    }

    std::optional<WeaponRecord>
    load_record (const Game::WeaponDef* def)
    {
      const char* name (weapon_name (def));

      if (name == nullptr)
        return std::nullopt;

      std::string file (std::format ("{}{}", WeaponRecord::prefix, name));
      std::optional<std::string> text (Common::FindRawFile (file));

      if (!text)
        return std::nullopt;

      WeaponRecord r;

      if (auto e = WeaponRecord::Parse (*text, r))
      {
        Logger::Print (Game::CON_CHANNEL_ERROR,
                       "Weapon {} keeps the stock behaviour: its compatibility record {}: {}\n",
                       name, file, *e);
        return std::nullopt;
      }

      for (const std::string& c: r.unsupported_renderer)
      {
        Logger::Print (Game::CON_CHANNEL_ERROR,
                       "Weapon {} draws the stock way where its compatibility record {} asks for \"{}\", which this version of IW4x doesn't support\n",
                       name, file, c);
      }

      return r;
    }

    std::optional<std::string>
    validate_record (const Game::RawFile& rawfile)
    {
      std::string_view name (rawfile.name);

      if (!name.starts_with (WeaponRecord::prefix))
        return std::nullopt;

      std::string_view weapon (name.substr (WeaponRecord::prefix.size ()));
      WeaponRecord r;

      if (auto e = WeaponRecord::Parse (Common::ReadRawFile (rawfile), r))
        return std::format ("weapon {} has an invalid compatibility record {}: {}", weapon, name, *e);

      if (!r.unsupported_gameplay.empty ())
        return std::format ("weapon {} needs gameplay that this version of IW4x doesn't support (\"{}\" in {})",
                            weapon, r.unsupported_gameplay.front (), name);

      return std::nullopt;
    }

    void
    validate_records ()
    {
      std::optional<std::string> error;

      Game::DB_EnumXAssets (Game::ASSET_TYPE_RAWFILE, [] (Game::XAssetHeader h, void* data)
      {
        auto& e (*static_cast<std::optional<std::string>*> (data));

        if (!e && h.rawfile != nullptr && h.rawfile->name != nullptr)
          e = validate_record (*h.rawfile);
      }, &error, false);

      if (error)
        Logger::Error (Game::ERR_DROP, "Could not start the level: {}", *error);
    }

    void
    load_penetration_table_hook ()
    {
      Utils::Hook::Call<void ()> (load_penetration_table) ();
      validate_records ();
    }

    float
    ads_crosshair_fraction (float ads, bool in, float in_fraction, float out_fraction)
    {
      float x (in ? in_fraction : out_fraction);
      float d (ads - (1.0f - x));
      return d > 0.0f ? d / x : 0.0f;
    }

    float
    ads_crosshair_offset (float offset, float pitch, float fraction, float tan_half_fov_y)
    {
      if (fraction <= 0.0f)
        return offset;

      return offset - std::tan (pitch * degrees_to_radians) * fraction / tan_half_fov_y;
    }

    bool
    tracer_drawn (float chance, int random)
    {
      return chance > 0.0f && static_cast<float> (random) < chance * static_cast<float> (tracer_random_range);
    }

    int
    select_tracer_for (int local_client, Game::WeaponDef* def, Game::centity_s* cent, bool predicted)
    {
      std::optional<WeaponRecord> r (Weapon::Find (def));
      const char* kind (predicted ? "predicted" : "event");

      if (!r || !r->tracer)
      {
        using select_tracer_t = int (*) (int, Game::WeaponDef*, Game::centity_s*);
        int t (reinterpret_cast<select_tracer_t> (select_tracer) (local_client, def, cent));

        if (developer ())
          Logger::Print ("Tracer {}: stock {} {}\n", printable_name (def), kind, t);

        return t;
      }

      int v;
      {
        std::lock_guard l (tracer_mutex);
        v = std::uniform_int_distribution<int> (0, tracer_random_range - 1) (tracer_random);
      }

      float chance (predicted ? r->tracer->first_person_chance : r->tracer->chance);
      bool t (tracer_drawn (chance, v));

      if (developer ())
        Logger::Print ("Tracer {}: IW3 {} {} of {} {}\n", printable_name (def), kind, v, chance, t ? 1 : 0);

      return t ? 1 : 0;
    }

    template <typename T>
      requires std::is_trivially_copyable_v<T>
    T
    cg_field (const Game::cg_s* cg, std::size_t offset)
    {
      T r;
      std::memcpy (&r, reinterpret_cast<const char*> (cg) + offset, sizeof (T));
      return r;
    }
  }

  std::optional<WeaponRecord> Weapon::
  Find (const Game::WeaponDef* def)
  {
    if (def == nullptr)
      return std::nullopt;

    return records.Find (def, [def] () {return load_record (def);});
  }

  bool Weapon::
  SuppressesMissileFire (unsigned int weapon)
  {
    const Game::WeaponDef* def (Game::BG_GetWeaponDef (weapon));
    std::optional<WeaponRecord> r (Find (def));

    if (!r || !r->missile_fire)
      return false;

    if (developer ())
    {
      std::lock_guard l (reported_mutex);

      if (reported_missile_fire.insert (def).second)
        Logger::Print ("Missile fire {}: IW3\n", printable_name (def));
    }

    return true;
  }

  bool Weapon::
  SkipsStick (const Game::WeaponDef* def, unsigned int entity)
  {
    if (entity >= static_cast<unsigned int> (Game::MAX_CLIENTS))
      return false;

    std::optional<WeaponRecord> r (Find (def));
    return r && r->stickiness && def->stickiness != 0;
  }

  float Weapon::
  CrosshairOffset (const Game::cg_s* cg, const Game::WeaponDef* def)
  {
    float o (Utils::Hook::Call<float (const Game::cg_s*)> (crosshair_offset) (cg));
    std::optional<WeaponRecord> r (Find (def));

    if (!r || !r->ads_crosshair)
      return o;

    float f (ads_crosshair_fraction (cg_field<float> (cg, cg_weapon_pos_frac),
                                     cg_field<int> (cg, cg_position_to_ads) != 0,
                                     def->fAdsCrosshairInFrac,
                                     def->fAdsCrosshairOutFrac));

    return ads_crosshair_offset (o, def->fAdsAimPitch, f, cg_field<float> (cg, cg_tan_half_fov_y));
  }

  bool Weapon::
  IgnoresTurretUseHeight (const Game::gentity_s* turret)
  {
    std::optional<WeaponRecord> r (Find (Game::BG_GetWeaponDef (turret->s.weapon)));
    return r && r->turret_use;
  }

  int Weapon::
  SelectEventTracer (int local_client, Game::WeaponDef* def, Game::centity_s* cent)
  {
    return select_tracer_for (local_client, def, cent, false);
  }

  int Weapon::
  SelectPredictedTracer (int local_client, Game::WeaponDef* def, Game::centity_s* cent)
  {
    return select_tracer_for (local_client, def, cent, true);
  }

  void Weapon::
  HideViewModelTags (Game::DObj* obj, unsigned int weapon)
  {
    std::optional<WeaponRecord> r (Find (Game::BG_GetWeaponDef (weapon)));

    if (!r || !r->hide_tags)
    {
      Utils::Hook::Call<void (Game::DObj*, unsigned int)> (hide_tags) (obj, weapon);
      return;
    }

    std::uint32_t bits[6] {};
    const Game::WeaponCompleteDef* c (Game::BG_GetWeaponCompleteDef (weapon));

    for (std::size_t i (0); i != hide_tag_count && c->hideTags[i] != 0; ++i)
    {
      unsigned char b (254);

      if (Game::DObjGetBoneIndex (obj, c->hideTags[i], &b))
        bits[b >> 5] |= 0x80000000u >> (b & 31);
    }

    Utils::Hook::Call<void (Game::DObj*, const std::uint32_t*)> (dobj_set_hide_part_bits) (obj, bits);
  }

  Weapon::
  Weapon ()
  {
    Events::AfterDatabaseLoaded ([] ()
    {
      records.Clear ();

      std::lock_guard l (reported_mutex);
      reported_missile_fire.clear ();
    });

    Utils::Hook (select_event_tracer_call, SelectEventTracer, HOOK_CALL).install ()->quick ();
    Utils::Hook (select_predicted_tracer_call, SelectPredictedTracer, HOOK_CALL).install ()->quick ();
    Utils::Hook (load_penetration_table_call, load_penetration_table_hook, HOOK_CALL).install ()->quick ();
    Utils::Hook (grenade_fire_notify, IW3_Weapon_GrenadeFireStub, HOOK_JUMP).install ()->quick ();
    Utils::Hook (rocket_fire_notify, IW3_Weapon_RocketFireStub, HOOK_JUMP).install ()->quick ();
    Utils::Hook (missile_stick, IW3_Weapon_StickinessStub, HOOK_JUMP).install ()->quick ();
    Utils::Hook (crosshair_offset_call, IW3_Weapon_CrosshairOffsetStub, HOOK_CALL).install ()->quick ();
    Utils::Hook (hide_view_model_tags_call, HideViewModelTags, HOOK_CALL).install ()->quick ();
    Utils::Hook (turret_use_height, IW3_Weapon_TurretUseHeightStub, HOOK_JUMP).install ()->quick ();
  }
}

bool
IW3_Weapon_SuppressesMissileFire (unsigned int weapon)
{
  return Components::IW3::Weapon::SuppressesMissileFire (weapon);
}

bool
IW3_Weapon_SkipsStick (const Game::WeaponDef* def, unsigned int entity)
{
  return Components::IW3::Weapon::SkipsStick (def, entity);
}

float
IW3_Weapon_CrosshairOffset (const Game::cg_s* cg, const Game::WeaponDef* def)
{
  return Components::IW3::Weapon::CrosshairOffset (cg, def);
}

bool
IW3_Weapon_IgnoresTurretUseHeight (const Game::gentity_s* turret)
{
  return Components::IW3::Weapon::IgnoresTurretUseHeight (turret);
}
