#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/FastFiles.hpp"
#include "SkinTechnique.hpp"

namespace Components
{
  Utils::Memory::Allocator SkinTechnique::Allocator;

  namespace
  {
    constexpr unsigned int end_token = 0x0000FFFF;
    constexpr unsigned int comment_opcode = 0xFFFE;
    constexpr unsigned int mul_opcode = 5;
    constexpr unsigned int texldl_opcode = 95;
    constexpr unsigned int register_mask = 0x30001FFF;
    constexpr unsigned int register_number_mask = 0x7FF;
    constexpr unsigned int source_modifier_mask = 0x0F000000;
    constexpr unsigned int constant_wwww = 0xA0FF0000;
    constexpr unsigned int ctab = 0x42415443; // 'CTAB'

    unsigned int
    length (unsigned int token)
    {
      return (token >> 24) & 0xF;
    }

    // Establish which register the shader compiler has assigned to a
    // constant with the specified name.
    //
    // The information we need is in the constant table which the Direct3D
    // shader compiler embeds in the program as a comment. We have the
    // original program available as part of the pixel shader asset, so
    // there is little reason for us to involve the renderer or depend on
    // the corresponding D3DX functionality to obtain this information.
    //
    // The arrangement here is that the first word of the program identifies
    // the shader version and is followed by any comments emitted by the
    // compiler. The constant table is identified by the four-character
    // code CTAB at the beginning of one such comment. The offsets in the
    // table are relative to the beginning of the data following this code.
    //
    // Of particular interest to us are the number of constants and the
    // offset of the array describing them. Each entry in this array is
    // 20 bytes long and contains, among other things, the offset of the
    // constant's name, followed by the register set and the index of the
    // first register occupied by the constant within that set.
    //
    // Note that the register index by itself is insufficient to identify
    // a register since the shader has several independently numbered
    // register sets. For our purposes we are interested in set 2, which
    // contains the floating-point constants, and set 3, which contains
    // the samplers.
    //
    // @@ For now we assume the constant table appears before the first
    //    actual instruction, which is the arrangement used by the compiler
    //    for the stock shader programs we are dealing with.
    //
    std::optional<unsigned int>
    find_constant (const unsigned int* program,
                   std::size_t size,
                   const char* name,
                   unsigned short set)
    {
      for (std::size_t i (1); i < size && program[i] != end_token;)
      {
        unsigned int token (program[i]);

        if ((token & 0xFFFF) != comment_opcode)
          return std::nullopt;

        std::size_t n ((token >> 16) & 0x7FFF);

        if (n > 0 && i + 1 + n <= size && program[i + 1] == ctab)
        {
          const auto* base (reinterpret_cast<const char*> (program + i + 2));

          std::size_t bytes ((n - 1) * 4);

          auto u32 = [base] (std::size_t o)
          {
            unsigned int v;
            std::memcpy (&v, base + o, 4);
            return v;
          };

          unsigned int count (u32 (12));
          unsigned int info (u32 (16));

          for (unsigned int c (0); c != count; ++c)
          {
            std::size_t e (info + c * 20);

            if (e + 20 > bytes)
              return std::nullopt;

            unsigned int name_offset (u32 (e));

            unsigned short reg_set, reg_index;
            std::memcpy (&reg_set, base + e + 4, 2);
            std::memcpy (&reg_index, base + e + 6, 2);

            if (name_offset < bytes &&
                reg_set == set &&
                std::strncmp (base + name_offset, name, bytes - name_offset) == 0)
              return reg_index;
          }

          return std::nullopt;
        }

        i += 1 + n;
      }

      return std::nullopt;
    }
  }

  std::optional<std::vector<unsigned int>> SkinTechnique::
  ScaleProbe (const unsigned int* program, std::size_t size)
  {
    auto probe (find_constant (program, size, "reflectionProbeSampler", 3));

    if (!probe)
      return std::nullopt;

    auto env (find_constant (program, size, "envMapParms", 2));

    if (!env)
      throw std::runtime_error ("samples the reflection probe without envMapParms");

    std::optional<std::size_t> sample;
    std::size_t i (1);

    for (; i < size && program[i] != end_token;)
    {
      unsigned int token (program[i]);

      if ((token & 0xFFFF) == comment_opcode)
      {
        i += 1 + ((token >> 16) & 0x7FFF);
        continue;
      }

      std::size_t n (length (token));

      if (i + n >= size)
        throw std::runtime_error ("last instruction runs past the program");

      if ((token & 0xFFFF) == texldl_opcode &&
          (program[i + 3] & register_number_mask) == *probe)
      {
        if (sample)
          throw std::runtime_error ("samples the reflection probe twice");

        sample = i;
      }

      i += 1 + n;
    }

    if (i >= size)
      throw std::runtime_error ("program has no end token");

    if (!sample)
      throw std::runtime_error ("never samples the reflection probe");

    // Having found the instruction that samples the reflection probe, we
    // now need to establish where we can introduce the scaling of its
    // contribution without affecting the rest of the shading calculation.
    //
    // As it happens, in the stock programs the sample is followed
    // immediately by an instruction that multiplies its RGB components by
    // themselves. This is how the program decodes the value obtained from
    // the reflection probe. In terms of the shader assembly, the sequence
    // we expect to see is something along these lines:
    //
    //   texldl rN, rM, sP
    //   mul    rN.xyz, rN, rN
    //
    // There is a reason for introducing our multiplication after the
    // decoding has taken place. If we were to scale the sampled value
    // prior to this multiplication, the scaling factor itself would end
    // up being squared. For a sampled component x and a scaling factor f,
    // we would obtain (xf)^2 instead of the desired x^2 * f.
    //
    // So what we want the resulting program to do is:
    //
    //   texldl rN, rM, sP
    //   mul    rN.xyz, rN, rN
    //   mul    rN.xyz, rN, cE.wwww
    //
    // Where cE is the constant register occupied by envMapParms. Note that
    // only the RGB components participate in this operation. We retain the
    // destination write mask used by the decoding instruction so that the
    // remaining component of the register is left alone.
    //
    // We can construct the new instruction largely from the one already
    // present in the program. The destination is the same and the first
    // source is the register containing the decoded sample, with any
    // source modifier removed. The second source is a reference to the
    // floating-point constant register with its w component replicated
    // across all four components.
    //
    // The suitability of this approach depends on the compiler having
    // emitted the decoding instruction in the form we expect. We check for
    // this arrangement before modifying the program since if we cannot
    // establish that the decoded sample is still in the expected register,
    // there is no telling what we would end up scaling.
    //
    // @@ This is intentionally a fairly narrowly scoped transformation of
    //    the known stock programs. A different compiler may well produce
    //    an equivalent calculation in a form that this code cannot handle.
    //
    unsigned int sampled (program[*sample + 1] & register_mask);
    std::size_t square (*sample + 1 + length (program[*sample]));

    if (square + 4 > size                                 ||
        (program[square] & 0xFFFF) != mul_opcode          ||
        length (program[square]) != 3                     ||
        (program[square + 1] & register_mask) != sampled  ||
        ((program[square + 1] >> 16) & 0xF) != 0x7        ||
        (program[square + 2] & register_mask) != sampled  ||
        (program[square + 3] & register_mask) != sampled)
      throw std::runtime_error ("doesn't square the reflection probe sample");

    std::vector<unsigned int> r (program, program + size);

    unsigned int scale[] = {
      (program[square] & 0xFFFF) | (3u << 24),
      program[square + 1],
      program[square + 2] & ~source_modifier_mask,
      constant_wwww | *env};

    r.insert (r.begin () + square + 4, std::begin (scale), std::end (scale));

    return r;
  }

  std::string SkinTechnique::
  SkinName (const char* name)
  {
    std::string s (name[0] == ',' ? name + 1 : name);
    std::size_t p (s.find ("r0c0n0s0"));

    if (p == std::string::npos)
      throw std::runtime_error ("name " + s + " has no r0c0n0s0");

    return s.substr (0, p) + "skin_" + s.substr (p);
  }

  void SkinTechnique::
  Build (const Game::MaterialTechniqueSet& base)
  {
    // The assets we construct below are associated with the zone that
    // brought in the base technique set from which we derived them. Some
    // of the storage referenced by these assets is ours, including the
    // modified shader programs, which we need to keep around for as long
    // as the corresponding assets are present in the database.
    //
    // We only get here if the database doesn't already contain a usable
    // instance of our derived technique set (see the check in the asset
    // addition callback below). If we have built one before, the premise
    // is that the zone to which it belonged has since been unloaded,
    // taking the assets we added to it out of the database.
    //
    // At this point the storage backing those assets should no longer be
    // referenced, so we can dispose of everything allocated during the
    // previous construction of the technique set.
    //
    // @@ Note that this relies on the lifetime of the derived assets
    //    following that of their originating zone. If we ever arrange for
    //    these assets to outlive that zone, we will need a corresponding
    //    change in how we manage this storage.
    //
    Allocator.clear ();

    auto add = [] (Game::XAssetType type, Game::XAssetHeader header)
    {
      using DB_AddXAsset_t = Game::XAssetEntry* (Game::XAssetType, Game::XAssetHeader*);
      return Utils::Hook::Call<DB_AddXAsset_t> (0x14012E6E0) (type, &header);
    };

    auto* set (Allocator.allocate<Game::MaterialTechniqueSet> ());

    *set = base;
    set->name = Allocator.duplicateString (Name);
    set->hasBeenUploaded = false;

    if (base.remappedTechniqueSet == &base)
      set->remappedTechniqueSet = set;

    std::unordered_map<const Game::MaterialTechnique*, Game::MaterialTechnique*> techniques;
    std::unordered_map<const Game::MaterialPixelShader*, Game::MaterialPixelShader*> shaders;

    for (auto*& slot: set->techniques)
    {
      if (slot == nullptr)
        continue;

      if (auto i (techniques.find (slot)); i != techniques.end ())
      {
        slot = i->second;
        continue;
      }

      const Game::MaterialTechnique& t (*slot);

      std::size_t size (sizeof (Game::MaterialTechnique) +
                        sizeof (Game::MaterialPass) * (t.passCount > 0 ? t.passCount - 1 : 0));

      auto* copy (static_cast<Game::MaterialTechnique*> (Allocator.allocate (size)));

      std::memcpy (copy, &t, size);

      bool changed (false);

      for (unsigned short p (0); p != copy->passCount; ++p)
      {
        Game::MaterialPass& pass (copy->passArray[p]);
        const Game::MaterialPixelShader* s (pass.pixelShader);

        if (s == nullptr || s->prog.loadDef.program == nullptr)
          throw std::runtime_error ("technique " + std::string (t.name) + " has a pass without a pixel shader program");

        if (auto i (shaders.find (s)); i != shaders.end ())
        {
          pass.pixelShader = i->second;
          changed = true;
          continue;
        }

        auto program (ScaleProbe (s->prog.loadDef.program, s->prog.loadDef.programSize));

        if (!program)
          continue;

        auto* data (Allocator.allocateArray<unsigned int> (program->size ()));

        std::memcpy (data, program->data (), program->size () * sizeof (unsigned int));

        Game::MaterialPixelShader shader {};

        shader.name = Allocator.duplicateString (SkinName (s->name));
        shader.prog.loadDef.program = data;
        shader.prog.loadDef.programSize = static_cast<unsigned short> (program->size ());
        shader.prog.loadDef.loadForRenderer = s->prog.loadDef.loadForRenderer;

        // At this point we have constructed the same sort of load definition
        // that we would have obtained from a fastfile containing this pixel
        // shader. We still need to obtain the corresponding renderer
        // resource if we are running with the renderer for which the
        // program was compiled.
        //
        // There is some code in the game that already knows how to deal
        // with precisely this situation. It is used both when a shader is
        // encountered during zone loading and when the game has to recreate
        // its shaders following a device reset.
        //
        // In particular, this function takes care of acquiring the device
        // lock before attempting to create the shader. It consults the
        // renderer specified in the load definition to establish whether
        // there is any reason to create the corresponding resource in the
        // first place.
        //
        // Note that a pixel shader asset may be perfectly usable without
        // having an associated Direct3D shader object. On a dedicated
        // server, for example, we still need to be able to construct the
        // technique set even though we have no device on which to create
        // its shaders.
        //
        // We use the game's own function here so that a shader constructed
        // by us ends up in much the same state as one loaded from a
        // fastfile under the same circumstances.
        //
        Utils::Hook::Call<void (Game::MaterialPixelShader*)> (0x14001A4C0) (&shader);

        if (s->prog.ps != nullptr && shader.prog.ps == nullptr)
          throw std::runtime_error ("pixel shader " + std::string (shader.name) + " could not be created");

        // One somewhat subtle aspect of adding an asset to the database
        // is that the address we supply here is not necessarily the address
        // by which the asset will subsequently be known to the game.
        //
        // In the case of a pixel shader the database makes a copy of the
        // asset structure in the corresponding asset pool. It is this copy
        // that the game will subsequently find when enumerating the pixel
        // shaders in the database, for example when recreating their
        // associated Direct3D resources after a device reset.
        //
        // It is thus necessary for the material pass to reference the
        // instance of the shader residing in the asset pool. If we were
        // to retain a separate copy of the shader in the material pass,
        // then after a device reset the game would update the shader in
        // the pool and the pass would continue to reference a copy
        // containing the old Direct3D shader object.
        //
        // For much the same reason we record the address of the pooled
        // instance in our mapping from the original shader to its skin
        // variant. Every pass that ends up using this variant should be
        // referring to the same database-managed asset.
        //
        Game::XAssetEntry* e (add (Game::ASSET_TYPE_PIXELSHADER, {.pixelShader = &shader}));

        if (e == nullptr)
          throw std::runtime_error ("pixel shader " + std::string (shader.name) + " could not be added");

        shaders.emplace (s, e->asset.header.pixelShader);

        pass.pixelShader = e->asset.header.pixelShader;

        changed = true;
      }

      if (changed)
      {
        copy->name = Allocator.duplicateString (SkinName (t.name));

        techniques.emplace (slot, copy);

        slot = copy;
      }
      else
        techniques.emplace (slot, slot);
    }

    if (shaders.empty ())
      throw std::runtime_error ("no pass of the base samples the reflection probe");

    if (add (Game::ASSET_TYPE_TECHNIQUE_SET, {.techniqueSet = set}) == nullptr)
      throw std::runtime_error ("technique set could not be added");
  }

  SkinTechnique::SkinTechnique ()
  {
    AssetHandler::OnAdd ([] (Game::XAssetType type, Game::XAssetHeader, Game::XAssetHeader added)
    {
      if (type != Game::ASSET_TYPE_TECHNIQUE_SET || added.techniqueSet == nullptr)
        return;

      if (std::strcmp (added.techniqueSet->name, BaseName) != 0)
        return;

      // The fact that the database has just added a technique set with
      // the name we are interested in doesn't necessarily mean that we
      // have acquired the technique set from which we can derive our skin
      // variant.
      //
      // Consider a zone that contains a material referencing the base
      // technique set and happens to be loaded before the zone containing
      // the definition of that technique set. In this case the database
      // establishes an entry for the unresolved asset by making a copy of
      // the default technique set and giving it the name of the asset
      // being referenced.
      //
      // As far as the name is concerned, this entry is indistinguishable
      // from the one we are waiting for. Its contents, of course, have
      // little to do with the technique set from which we intend to derive
      // the skin variant. Attempting to build from it would at best fail
      // to find the expected shader programs.
      //
      // We can distinguish the two cases by examining the zone index in
      // the database entry. An entry with a zone index of zero is a
      // default asset. We leave it alone and wait for the zone that
      // supplies the actual definition of the base technique set.
      //
      if (const auto* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, BaseName);
          e == nullptr || e->zoneIndex == 0)
        return;

      // More than one of the zones loaded by the game may contain a
      // definition of the base technique set. We only need to construct the
      // skin variant on the first such occasion since the resulting asset
      // will be made available through the database to any other zone
      // subsequently referencing it.
      //
      // As in the case of the base technique set above, the presence of
      // an entry with our name doesn't by itself establish that we have
      // already constructed the asset. A converted material may have
      // referenced the skin variant before we had an opportunity to derive
      // it from the base, in which case there will be a default entry
      // waiting for us to supply the actual asset.
      //
      // Note that at this point we are executing as part of the database's
      // asset addition mechanism and the calling thread already holds
      // the database write lock. Normally we would use DB_IsXAssetDefault()
      // to establish whether an asset is a default one, but that function
      // attempts to acquire a read lock on the database.
      //
      // Since the write lock cannot be released until we return from this
      // callback, attempting to acquire the read lock here would leave us
      // waiting indefinitely. We have access to the entry under the
      // existing write lock, so we can establish its status by examining
      // the zone index ourselves.
      //
      if (const auto* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, Name);
          e != nullptr && e->zoneIndex != 0)
        return;

      try
      {
        Build (*added.techniqueSet);

        Logger::Print ("Built technique set {} from {} of zone {}\n", Name, BaseName, FastFiles::Current ());
      }
      catch (const std::runtime_error& e)
      {
        Logger::PrintError (Game::CON_CHANNEL_ERROR, "Unable to build technique set {}: {}\n", Name, e.what ());
      }
    });
  }
}
