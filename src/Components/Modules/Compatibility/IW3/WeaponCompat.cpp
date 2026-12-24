#include "WeaponCompat.hpp"

#include "Components/Modules/Events.hpp"

namespace Components
{
  namespace
  {
    // There are two places in the client where we end up making a decision
    // as to whether a tracer should be drawn for a particular shot. For a
    // shot fired by another entity we make this decision as part of handling
    // the corresponding bullet event. For a shot fired by the local player
    // we do it as part of predicting the weapon fire.
    //
    // Both eventually end up calling the same tracer selection function
    // (iw4x.exe 0x14024E280). In IW3 these two cases are governed by separate
    // probabilities, so by the time we get to this function we have lost
    // some information that we need to reproduce the IW3 behaviour.
    //
    // This is why we intercept the two calls to the selection function,
    // at which point we still know which of the two cases we are dealing
    // with. We retain the address of the original function so that we can
    // continue to use it for weapons that don't require IW3 tracer
    // selection.
    //
    constexpr std::uintptr_t select_tracer = 0x14024E280;
    constexpr std::uintptr_t select_event_tracer_call = 0x1400C1EC6;
    constexpr std::uintptr_t select_predicted_tracer_call = 0x1400C6810;

    // We need a point during the initialization of the game at which the
    // contents of the level's fastfiles are available to us but we haven't
    // yet started executing any of the game script that may make use of
    // the weapons therein.
    //
    // As it happens, G_InitGame() loads the bullet penetration table
    // (iw4x.exe 0x14009CA30) at a reasonably convenient point in this
    // process. By the time we get here the database has the level's
    // assets, and we haven't yet handed control over to the level and
    // game type scripts.
    //
    // Note that we only get here when initializing the server side of the
    // game, which is exactly where we want to do the validation of the
    // gameplay compatibility records. For a listen server this happens
    // as part of starting the local game, with much the same implications
    // as on a dedicated server if we find a record we cannot satisfy.
    //
    // @@ If we ever change the order in which G_InitGame() initializes
    //    the game script, we will need to revisit the assumption that
    //    this call precedes any use of the weapons by the script.
    //
    constexpr std::uintptr_t load_penetration_table = 0x14009CA30;
    constexpr std::uintptr_t load_penetration_table_call = 0x14019D4FA;

    // The two projectile firing functions issue the "missile_fire" notify
    // as part of firing the corresponding projectile. There is no such
    // notify in IW3, so for a weapon that requires this aspect of the IW3
    // behaviour we need to skip over the part of the function responsible
    // for issuing it.
    //
    // We deliberately leave the rest of the firing code to IW4. There is
    // nothing about the absence of the notify in IW3 that requires us to
    // reproduce the actual firing of the projectile ourselves. See the
    // corresponding stubs in WeaponCompat.asm for the point at which we
    // resume execution in each of these functions.
    //
    constexpr std::uintptr_t grenade_fire_notify = 0x140170F78;
    constexpr std::uintptr_t rocket_fire_notify = 0x140171646;

    // This is where the missile impact code examines the stickiness of
    // the weapon in preparation for attaching the projectile to the entity
    // it has hit.
    //
    // The IW3 exception for clients fits reasonably well into this part
    // of the existing code. At this point we have the information necessary
    // to establish whether we are dealing with a sticky projectile hitting
    // a client, and can direct execution past the attachment code if that
    // is what IW3 would have done.
    //
    // See WeaponCompat.asm for both paths through this part of the function.
    //
    constexpr std::uintptr_t missile_stick = 0x14016F7C6;

    // For a non-dynamic crosshair, CG_DrawCrosshair() obtains the vertical
    // offset from a function that accounts for cg_crosshairVerticalOffset
    // (iw4x.exe 0x1400B9150). This gives us a convenient place to account
    // for the additional displacement that would have taken place in IW3
    // over the course of the weapon's ADS transition.
    //
    // The displacement in question follows the progress of the crosshair's
    // alpha fade. We can derive that progress from the information IW4
    // already uses to calculate the fade, namely the weapon position
    // fraction and the direction in which the weapon is going through the
    // transition.
    //
    // We need the vertical field of view to express the resulting
    // displacement in the same units as cg_crosshairVerticalOffset. The
    // client maintains the tangent of half this angle, so there is no
    // reason to calculate it again from the field of view ourselves.
    //
    // For now we access these values at their respective offsets into cg.
    // Note that these are the values used by the crosshair drawing code
    // itself, which is significant in the case of the weapon position
    // fraction since there may be other representations of the weapon's
    // ADS state in the client.
    //
    constexpr std::uintptr_t crosshair_offset = 0x1400B9150;
    constexpr std::uintptr_t crosshair_offset_call = 0x1400A98F4;
    constexpr std::size_t cg_weapon_pos_frac = 0x2C0;
    constexpr std::size_t cg_position_to_ads = 0x3340;
    constexpr std::size_t cg_tan_half_fov_y = 0x6A7B4;

    // The function at 0x14009DE80 implements IW4's interpretation of the
    // hide tags in a weapon definition. For every tag that can be resolved
    // to a bone on the model, it arranges for the bone and its descendants
    // to be hidden.
    //
    // IW3 interprets these tags as identifying individual bones. We can
    // reproduce this behaviour by constructing the set of hidden bones
    // ourselves and passing it to the same DObj function that IW4 uses.
    // There is no need for us to concern ourselves with how the hidden
    // bones subsequently affect the drawing of the model.
    //
    // Note that we replace the call that deals with the view model. This
    // keeps the scope of the compatibility behaviour confined to the
    // corresponding use of the weapon's hide tags in IW3.
    //
    constexpr std::uintptr_t hide_tags = 0x14009DE80;
    constexpr std::uintptr_t hide_view_model_tags_call = 0x1400C75ED;
    constexpr std::uintptr_t dobj_set_hide_part_bits = 0x1402AB1E0;

    // When investigating whether a converted weapon is behaving as expected,
    // it is useful to have some indication that we have actually suppressed
    // its "missile_fire" notify. Printing something every time the weapon
    // is fired would get rather tedious, particularly for a weapon used
    // frequently over the course of a game.
    //
    // For now we keep a count by weapon definition and issue the diagnostic
    // on the transition from zero to one, provided developer mode is enabled.
    // The lifetime of the counts follows that of the compatibility record
    // cache below, since the same considerations concerning the identity of
    // a weapon definition apply here.
    //
    std::mutex suppressed_mutex;
    std::unordered_map<const Game::WeaponDef*, unsigned int> suppressed;

    using select_tracer_t = int (*) (int localClientNum, Game::WeaponDef* def, Game::centity_s* cent);

    struct entry
    {
      bool found;
      WeaponCompatRecord::Record record;
    };

    // The expectation is that the vast majority of lookups will be for
    // weapons that don't have a compatibility record. And since some of
    // the places from which we do these lookups are exercised quite
    // frequently, it would be rather unfortunate if establishing that a
    // weapon has no record involved looking up a rawfile in the asset
    // database every time.
    //
    // We cache the result of establishing whether a weapon has a usable
    // compatibility record, using the address of its definition as the key.
    // An entry with found set to false is a perfectly valid cached result.
    // It means that we have already investigated this weapon and found
    // nothing for the caller to act upon.
    //
    // There is a limit to the extent to which we can identify a weapon by
    // the address of its definition. The storage occupied by the definition
    // may be reused as a result of loading another set of zones, at which
    // point the same address could refer to an entirely different weapon.
    // We discard the cache following the loading of zones to account for
    // this possibility. This has the added benefit of making us look for
    // the rawfile again if the contents of the database have changed.
    //
    // Note that we can end up accessing the cache from either side of a
    // listen server. We can have a lookup in progress at the same time as
    // the render thread reaches the point in zone loading at which we
    // invalidate the cached entries. Access to the cache itself needs to
    // be serialized in both cases.
    //
    std::mutex records_mutex;
    std::unordered_map<const Game::WeaponDef*, entry> records;

    // IW3 uses the CRT's rand() function to obtain the random value that
    // it compares to the corresponding tracer probability. It is tempting
    // to do much the same thing here since we are, after all, trying to
    // reproduce its tracer selection.
    //
    // The problem with doing this in IW4 is that every additional call to
    // the engine's random number generator has the effect of advancing its
    // state. We would end up changing the random values subsequently
    // obtained by any other part of the client sharing that generator,
    // including code that has nothing to do with the weapon's tracer.
    //
    // What matters for the purposes of reproducing the IW3 selection is
    // the distribution of the value supplied to the probability calculation.
    // We can obtain a value with the same distribution from a generator of
    // our own and leave the engine's random state alone.
    //
    // @@ We make no attempt to reproduce the actual sequence of random
    //    values that would have been obtained from the CRT in IW3.
    //
    std::mutex tracer_mutex;
    std::minstd_rand tracer_random (std::random_device {} ());

    const char*
    weapon_name (const Game::WeaponDef* def)
    {
      for (unsigned int i (1), n (Game::BG_GetNumWeapons ()); i < n; ++i)
      {
        const auto* c (Game::BG_GetWeaponCompleteDef (i));

        if (c != nullptr && c->weapDef == def)
          return c->szInternalName;
      }

      return nullptr;
    }

    // Obtain the contents of the rawfile in a form suitable for passing
    // to the compatibility record parser.
    //
    // The length reported by DB_GetRawFileLen() is the amount of storage
    // we need to make available to DB_GetRawBuffer(). What we subsequently
    // want to pass to the parser is the actual text of the record, without
    // the terminating null character or any unused portion of the buffer.
    //
    // We establish its length after extracting the contents of the rawfile.
    // Note that an empty rawfile results in an empty string which we can
    // simply pass to the parser and let it diagnose the absence of the
    // record header in the usual way.
    //
    std::string
    record_text (Game::RawFile* rawfile)
    {
      int n (Game::DB_GetRawFileLen (rawfile));

      if (n <= 0)
        return {};

      std::string r (static_cast<std::size_t> (n), '\0');
      Game::DB_GetRawBuffer (rawfile, r.data (), n);
      r.resize (std::strlen (r.c_str ()));

      return r;
    }

    // Establish whether we can provide the gameplay behaviour described by
    // the compatibility records present in the asset database before we
    // allow the level to start.
    //
    // We could defer this check until the first time we encounter a weapon
    // with a compatibility record. The difficulty with that arrangement is
    // that by then the game may have been running for quite some time and
    // we may have reached a point at which we can no longer sensibly deal
    // with our inability to reproduce the behaviour of the weapon.
    //
    // Since the server is responsible for implementing the gameplay
    // described in the record, every client connected to it would be
    // playing with a weapon whose behaviour differs from what its converter
    // expected. And there may be some assumption made elsewhere in the
    // converted assets or game script that depends on the behaviour in
    // question.
    //
    // So we treat the compatibility records as part of the requirements
    // for running the level and validate them up front. At this point we
    // don't need to know anything about the weapons that the game script
    // will end up making available to the players. We can enumerate the
    // rawfiles and identify the records by their names, which gives us
    // the information necessary to diagnose the problem.
    //
    // Note that for the purposes of the server we are concerned with the
    // validity of the record and our ability to implement its gameplay
    // capabilities. An unsupported renderer capability is of no consequence
    // to the server's ability to run the level.
    //
    void
    validate_records ()
    {
      std::optional<std::string> error;

      Game::DB_EnumXAssets (Game::ASSET_TYPE_RAWFILE, [] (Game::XAssetHeader h, void* data)
      {
        auto& error (*static_cast<std::optional<std::string>*> (data));
        auto* rawfile (h.rawfile);

        if (error || rawfile == nullptr || rawfile->name == nullptr)
          return;

        std::string_view name (rawfile->name);

        if (!name.starts_with (WeaponCompatRecord::prefix))
          return;

        std::string_view weapon (name.substr (WeaponCompatRecord::prefix.size ()));

        WeaponCompatRecord::Record r;

        if (auto e = WeaponCompatRecord::Parse (record_text (rawfile), r))
          error = std::format ("weapon {} has an invalid compatibility record {}: {}", weapon, name, *e);
        else if (!r.unsupported_gameplay.empty ())
          error = std::format ("weapon {} needs gameplay that this version of IW4x doesn't support (\"{}\" in {})",
                              weapon, r.unsupported_gameplay.front (), name);

      }, &error, false);

      if (error)
        Logger::Error (Game::ERR_DROP, "Could not start the level: {}", *error);
    }

    void
    load_penetration_table_hk ()
    {
      Utils::Hook::Call<void ()> (load_penetration_table) ();

      validate_records ();
    }
  }

  std::optional<WeaponCompat::Record> WeaponCompat::Find(const Game::WeaponDef* def)
  {
    if (def == nullptr)
      return std::nullopt;

    std::lock_guard l (records_mutex);

    if (auto i (records.find (def)); i != records.end ())
      return i->second.found ? std::optional<Record> (i->second.record) : std::nullopt;

    entry& e (records[def]);

    e.found = false;

    const char* name (weapon_name (def));

    if (name == nullptr)
      return std::nullopt;

    std::string file (std::format ("{}{}", WeaponCompatRecord::prefix, name));

    auto* asset (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_RAWFILE, file.c_str ()));

    if (asset == nullptr || asset->asset.header.rawfile == nullptr)
      return std::nullopt;

    if (auto error = WeaponCompatRecord::Parse (record_text (asset->asset.header.rawfile), e.record))
    {
      // Under normal circumstances a server cannot get here with an
      // invalid record. We would have established that the record is
      // invalid during the initialization of the level (validate_records()
      // above), at which point we would have refused to start it.
      //
      // On the client side we have to account for the possibility that
      // the record available to us is invalid regardless of what was
      // checked by the server. In this case there is very little we can
      // sensibly do with the record, so we let the weapon retain the stock
      // behaviour and report the reason for doing so.
      //
      // Note that we have already put an entry for the weapon into the
      // cache with found set to false. Subsequent lookups will thus return
      // the same result without repeatedly attempting to parse the record
      // and issuing the diagnostic every time we come across the weapon.
      //
      Logger::Print (Game::CON_CHANNEL_ERROR,
                     "Weapon {} keeps the stock behaviour: its compatibility record {}: {}\n",
                     name, file, *error);

      return std::nullopt;
    }

    // A client is free to draw the weapon with whatever subset of the
    // requested renderer capabilities it knows how to implement. In
    // particular, the presence of a renderer capability that we don't
    // know about doesn't prevent us from reproducing the rest of the
    // weapon's appearance.
    //
    // The expectation is that the parts we cannot reproduce will retain
    // the corresponding IW4 behaviour. This is useful in the case of a
    // client connecting to a server running a newer version of IW4x,
    // where refusing the entire record would needlessly introduce more
    // differences in the appearance of the weapon than are warranted by
    // the difference in versions.
    //
    // Gameplay capabilities are the responsibility of the server, which
    // has a separate validation step. There is no reason for the client to
    // reject an otherwise usable record on account of a gameplay
    // capability it doesn't recognize.
    //
    // We report each unsupported renderer capability here so that the
    // resulting difference in appearance can be accounted for if someone
    // ends up investigating it.
    //
    for (const auto& c : e.record.unsupported_renderer)
    {
      Logger::Print (Game::CON_CHANNEL_ERROR,
                     "Weapon {} draws the stock way where its compatibility record {} asks for \"{}\", which this version of IW4x doesn't support\n",
                     name, file, c);
    }

    e.found = true;

    return e.record;
  }

  int WeaponCompat::SelectTracer(int localClientNum, Game::WeaponDef* def, Game::centity_s* cent, bool predicted)
  {
    bool developer (*Game::com_developer && (*Game::com_developer)->current.integer);

    auto r (Find (def));

    if (!r || !r->iw3_tracer)
    {
      int t (reinterpret_cast<select_tracer_t> (select_tracer) (localClientNum, def, cent));

      if (developer)
      {
        const char* n (weapon_name (def));

        Logger::Print ("Tracer {}: stock {} {}\n", n != nullptr ? n : "?", predicted ? "predicted" : "event", t);
      }

      return t;
    }

    int v;
    {
      std::lock_guard l (tracer_mutex);
      v = std::uniform_int_distribution<int> (0, 32767) (tracer_random);
    }

    bool t (*WeaponCompatRecord::SelectTracer (r, predicted, v));

    if (developer)
    {
      const char* n (weapon_name (def));

      Logger::Print ("Tracer {}: IW3 {} {} of {} {}\n",
                     n != nullptr ? n : "?",
                     predicted ? "predicted" : "event",
                     v,
                     predicted ? r->iw3_tracer->first_person_chance : r->iw3_tracer->chance,
                     t ? 1 : 0);
    }

    return t ? 1 : 0;
  }

  bool WeaponCompat::SuppressesMissileFire(unsigned int weapon)
  {
    const Game::WeaponDef* def (Game::BG_GetWeaponDef (weapon));

    auto r (Find (def));

    if (!r || !r->iw3_missile_fire)
      return false;

    if (*Game::com_developer && (*Game::com_developer)->current.integer)
    {
      std::lock_guard l (suppressed_mutex);

      if (suppressed[def]++ == 0)
      {
        const char* n (weapon_name (def));

        Logger::Print ("Missile fire {}: IW3\n", n != nullptr ? n : "?");
      }
    }

    return true;
  }

  bool WeaponCompat::SkipsStick(const Game::WeaponDef* def, unsigned int entity)
  {
    if (entity >= Game::MAX_CLIENTS)
      return false;

    auto r (Find (def));

    if (!r || !r->iw3_stickiness)
      return false;

    return WeaponCompatRecord::IW3SkipsStick (def->stickiness, entity, static_cast<unsigned int> (Game::MAX_CLIENTS));
  }

  float WeaponCompat::CrosshairOffset(const Game::cg_s* cg, const Game::WeaponDef* def)
  {
    float o (Utils::Hook::Call<float (const Game::cg_s*)> (crosshair_offset) (cg));

    auto r (Find (def));

    if (!r || !r->iw3_ads_crosshair)
      return o;

    const auto* b (reinterpret_cast<const std::uint8_t*> (cg));
    float ads (*reinterpret_cast<const float*> (b + cg_weapon_pos_frac));
    bool in (*reinterpret_cast<const int*> (b + cg_position_to_ads) != 0);
    float t (*reinterpret_cast<const float*> (b + cg_tan_half_fov_y));
    float f (WeaponCompatRecord::IW3AdsCrosshairFraction (ads, in, def->fAdsCrosshairInFrac, def->fAdsCrosshairOutFrac));

    return WeaponCompatRecord::IW3AdsCrosshairOffset (o, def->fAdsAimPitch, f, t);
  }

  void WeaponCompat::HideViewModelTags(Game::DObj* obj, unsigned int weapon)
  {
    auto r (Find (Game::BG_GetWeaponDef (weapon)));

    if (!r || !r->iw3_hide_tags)
    {
      Utils::Hook::Call<void (Game::DObj*, unsigned int)> (hide_tags) (obj, weapon);
      return;
    }

    // What IW4 ultimately passes to DObjSetHidePartBits() is a bit set in
    // which every bit corresponds to a bone of the DObj. The construction
    // of this set is the part of the operation where the difference between
    // IW3 and IW4 manifests itself.
    //
    // For the IW3 interpretation of the hide tags we only need to resolve
    // each tag to its corresponding bone and set the bit for that particular
    // bone. There is no need to traverse the model's bone hierarchy since
    // the descendants of the tagged bone are meant to retain their visibility.
    //
    // Note that the numbering of bits in the part bit set is perhaps a
    // little unexpected. Bone 0 corresponds to the most significant bit
    // of the first 32-bit word, with subsequent bones occupying bits in
    // descending significance. Bone 32 then corresponds to the most
    // significant bit of the second word, and so on.
    //
    // This is why we shift the high bit of a word to the right by the
    // bone's index within that word. Using the more usual arrangement
    // where bit zero is the least significant bit would result in hiding
    // a different bone in most cases.
    //
    // Once we have constructed the set of hidden bones we can pass it to
    // the same DObj function IW4 would have used. This leaves the actual
    // application of the hidden state to the model entirely up to the
    // existing renderer code.
    //
    std::uint32_t bits[6] {};

    const auto* c (Game::BG_GetWeaponCompleteDef (weapon));

    for (int i (0); i != 32 && c->hideTags[i] != 0; ++i)
    {
      unsigned char b (254);

      if (Game::DObjGetBoneIndex (obj, c->hideTags[i], &b))
        bits[b >> 5] |= 0x80000000u >> (b & 31);
    }

    Utils::Hook::Call<void (Game::DObj*, const std::uint32_t*)> (dobj_set_hide_part_bits) (obj, bits);
  }

  int WeaponCompat::SelectEventTracer(int localClientNum, Game::WeaponDef* def, Game::centity_s* cent)
  {
    return SelectTracer (localClientNum, def, cent, false);
  }

  int WeaponCompat::SelectPredictedTracer(int localClientNum, Game::WeaponDef* def, Game::centity_s* cent)
  {
    return SelectTracer (localClientNum, def, cent, true);
  }

  WeaponCompat::WeaponCompat()
  {
    Events::AfterDatabaseLoaded ([]
    {
      {
        std::lock_guard l (records_mutex);
        records.clear ();
      }

      std::lock_guard l (suppressed_mutex);
      suppressed.clear ();
    });

    Utils::Hook (select_event_tracer_call, SelectEventTracer, HOOK_CALL).install ()->quick ();
    Utils::Hook (select_predicted_tracer_call, SelectPredictedTracer, HOOK_CALL).install ()->quick ();
    Utils::Hook (load_penetration_table_call, load_penetration_table_hk, HOOK_CALL).install ()->quick ();
    Utils::Hook (grenade_fire_notify, WeaponCompat_GrenadeFireStub, HOOK_JUMP).install ()->quick ();
    Utils::Hook (rocket_fire_notify, WeaponCompat_RocketFireStub, HOOK_JUMP).install ()->quick ();
    Utils::Hook (missile_stick, WeaponCompat_StickinessStub, HOOK_JUMP).install ()->quick ();
    Utils::Hook (crosshair_offset_call, WeaponCompat_CrosshairOffsetStub, HOOK_CALL).install ()->quick ();
    Utils::Hook (hide_view_model_tags_call, HideViewModelTags, HOOK_CALL).install ()->quick ();
  }
}

bool WeaponCompat_SuppressesMissileFire(unsigned int weapon)
{
  return Components::WeaponCompat::SuppressesMissileFire (weapon);
}

bool WeaponCompat_SkipsStick(const Game::WeaponDef* def, unsigned int entity)
{
  return Components::WeaponCompat::SkipsStick (def, entity);
}

float WeaponCompat_CrosshairOffset(const Game::cg_s* cg, const Game::WeaponDef* def)
{
  return Components::WeaponCompat::CrosshairOffset (cg, def);
}
