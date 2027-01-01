#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/Command.hpp"
#include "Components/Modules/Dedicated.hpp"
#include "Components/Modules/Renderer.hpp"
#include "Components/Modules/FastFiles.hpp"
#include "DynamicSpecular.hpp"

namespace Components::IW5
{
  Utils::Memory::Allocator DynamicSpecular::allocator;

  namespace
  {
    constexpr unsigned int none = ~0u;

    constexpr Game::MaterialTechniqueType light_techniques[] =
    {
      Game::TECHNIQUE_LIGHT_SPOT,
      Game::TECHNIQUE_LIGHT_OMNI,
      Game::TECHNIQUE_LIGHT_SPOT_SHADOW
    };

    DynamicLight
    light_of (Game::MaterialTechniqueType t)
    {
      return t == Game::TECHNIQUE_LIGHT_OMNI        ? DynamicLight::omni :
             t == Game::TECHNIQUE_LIGHT_SPOT_SHADOW ? DynamicLight::spot_shadow :
                                                      DynamicLight::spot;
    }

    bool
    material_argument (unsigned int type)
    {
      return type == Game::MTL_ARG_MATERIAL_VERTEX_CONST ||
             type == Game::MTL_ARG_MATERIAL_PIXEL_CONST ||
             type == Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER;
    }

    bool
    pixel_argument (unsigned int type)
    {
      return type == Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER ||
             type == Game::MTL_ARG_CODE_PIXEL_SAMPLER ||
             type == Game::MTL_ARG_CODE_PIXEL_CONST ||
             type == Game::MTL_ARG_MATERIAL_PIXEL_CONST ||
             type == Game::MTL_ARG_LITERAL_PIXEL_CONST;
    }

    // The order the game expects the arguments in within each of the
    // per-primitive, per-object and stable groups: by type, then by name
    // for material arguments and by register otherwise.
    //
    bool
    before (const Game::MaterialShaderArgument& a, const Game::MaterialShaderArgument& b)
    {
      if (a.type != b.type)
        return a.type < b.type;

      if (material_argument (a.type))
        return a.u.nameHash < b.u.nameHash;

      return a.dest < b.dest;
    }

    struct arguments
    {
      std::vector<Game::MaterialShaderArgument> args;
      unsigned int prim;
      unsigned int object;

      explicit
      arguments (const Game::MaterialPass& p)
        : args (p.args, p.args + p.perPrimArgCount + p.perObjArgCount + p.stableArgCount),
          prim (static_cast<unsigned char> (p.perPrimArgCount)),
          object (static_cast<unsigned char> (p.perObjArgCount))
      {
      }

      unsigned int
      group (std::size_t i) const
      {
        return i < prim ? 0 : i < prim + object ? 1 : 2;
      }

      void
      insert (unsigned int g, const Game::MaterialShaderArgument& a)
      {
        std::size_t b (g == 0 ? 0 : g == 1 ? prim : prim + object);
        std::size_t e (g == 0 ? prim : g == 1 ? prim + object : args.size ());

        std::size_t i (b);
        while (i != e && before (args[i], a))
          ++i;

        args.insert (args.begin () + i, a);

        if (g == 0)
          ++prim;
        else if (g == 1)
          ++object;
      }
    };

    Game::MaterialShaderArgument
    material (Game::MaterialShaderArgumentType type, unsigned int dest, const char* name)
    {
      Game::MaterialShaderArgument a {};
      a.type = type;
      a.dest = static_cast<unsigned short> (dest);
      a.u.nameHash = Game::R_HashString (name);
      return a;
    }
  }

  DynamicSpecularRegisters DynamicSpecular::
  Layout (const Game::MaterialPass& pass, DynamicLight light, const Set& set)
  {
    DynamicSpecularRegisters r {};
    r.color_map = r.normal_map = r.detail_map = r.specular_map = r.attenuation = r.shadow_map = none;
    r.fog_color = r.light_position = r.light_diffuse = r.light_specular = none;
    r.spot_direction = r.spot_factors = r.env_map_parms = r.detail_scale = r.shadow_adjust = none;

    // Samplers 1 and 2 are the custom samplers (the reflection probe and
    // the lightmap), which the pass may bind without an argument.
    //
    std::set<unsigned int> samplers {1, 2};
    std::set<unsigned int> constants;

    int n (pass.perPrimArgCount + pass.perObjArgCount + pass.stableArgCount);

    for (int i (0); i != n; ++i)
    {
      const Game::MaterialShaderArgument& a (pass.args[i]);

      if (!pixel_argument (a.type))
        continue;

      if (a.type == Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER || a.type == Game::MTL_ARG_CODE_PIXEL_SAMPLER)
        samplers.insert (a.dest);
      else
      {
        unsigned int rows (a.type == Game::MTL_ARG_CODE_PIXEL_CONST
                           ? std::max (1u, static_cast<unsigned int> (static_cast<unsigned char> (a.u.codeConst.rowCount)))
                           : 1u);

        for (unsigned int k (0); k != rows; ++k)
          constants.insert (a.dest + k);
      }

      switch (a.type)
      {
        case Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER:
        {
          if (a.u.nameHash == Game::R_HashString ("colorMap"))
            r.color_map = a.dest;
          else if (a.u.nameHash == Game::R_HashString ("normalMap"))
            r.normal_map = a.dest;
          else if (a.u.nameHash == Game::R_HashString ("detailMap"))
            r.detail_map = a.dest;
          else
            throw std::runtime_error (std::format ("pixel shader samples material texture {:#010x} as s{}", a.u.nameHash, a.dest));
          break;
        }
        case Game::MTL_ARG_CODE_PIXEL_SAMPLER:
        {
          if (a.u.codeSampler == Game::TEXTURE_SRC_CODE_LIGHT_ATTENUATION)
            r.attenuation = a.dest;
          else if (a.u.codeSampler == Game::TEXTURE_SRC_CODE_SHADOWMAP_SPOT)
            r.shadow_map = a.dest;
          else
            throw std::runtime_error (std::format ("pixel shader samples code texture {} as s{}", a.u.codeSampler, a.dest));
          break;
        }
        case Game::MTL_ARG_CODE_PIXEL_CONST:
        {
          switch (a.u.codeConst.index)
          {
            case Game::CONST_SRC_CODE_LIGHT_POSITION:             r.light_position = a.dest; break;
            case Game::CONST_SRC_CODE_LIGHT_DIFFUSE:              r.light_diffuse = a.dest;  break;
            case Game::CONST_SRC_CODE_LIGHT_SPOTDIR:              r.spot_direction = a.dest; break;
            case Game::CONST_SRC_CODE_LIGHT_SPOTFACTORS:          r.spot_factors = a.dest;   break;
            case Game::CONST_SRC_CODE_SPOT_SHADOWMAP_PIXEL_ADJUST: r.shadow_adjust = a.dest;  break;
            default:
              throw std::runtime_error (std::format ("pixel shader reads code constant {} as c{}", a.u.codeConst.index, a.dest));
          }
          break;
        }
        case Game::MTL_ARG_MATERIAL_PIXEL_CONST:
        {
          if (a.u.nameHash != Game::R_HashString ("detailScale"))
            throw std::runtime_error (std::format ("pixel shader reads material constant {:#010x} as c{}", a.u.nameHash, a.dest));

          r.detail_scale = a.dest;
          break;
        }
        case Game::MTL_ARG_LITERAL_PIXEL_CONST:
        {
          const float* l (a.u.literalConst);

          if (l == nullptr || l[0] != 0.0f || l[1] != 0.0f || l[2] != 0.0f || l[3] != 0.0f)
            throw std::runtime_error (std::format ("pixel shader reads a literal other than the zero fog color as c{}", a.dest));

          r.fog_color = a.dest;
          break;
        }
        default:
          break;
      }
    }

    auto need ([] (unsigned int v, bool required, const char* what)
    {
      if (required && v == none)
        throw std::runtime_error (std::format ("pixel shader has no {}", what));
    });

    bool spot (light != DynamicLight::omni);
    bool shadowed (light == DynamicLight::spot_shadow);
    bool detail (set.detail != SurfaceDetail::none);

    need (r.color_map, true, "color map");
    need (r.attenuation, true, "light attenuation");
    need (r.light_position, true, "light position");
    need (r.light_diffuse, true, "light diffuse color");
    need (r.fog_color, true, "fog color");
    need (r.normal_map, set.normal_map, "normal map");
    need (r.detail_map, detail, "detail map");
    need (r.detail_scale, detail, "detail scale");
    need (r.spot_direction, spot, "spot direction");
    need (r.spot_factors, spot, "spot factors");
    need (r.shadow_map, shadowed, "spot shadow map");
    need (r.shadow_adjust, shadowed, "spot shadow map adjustment");

    if (!set.normal_map && r.normal_map != none)
      throw std::runtime_error ("pixel shader samples a normal map the set doesn't have");

    unsigned int s (3);
    while (samplers.count (s) != 0)
      ++s;

    if (s >= 16)
      throw std::runtime_error ("pixel shader leaves no sampler for the specular map");

    r.specular_map = s;

    unsigned int next (1);
    auto take ([&constants, &next] ()
    {
      while (constants.count (next) != 0)
        ++next;

      constants.insert (next);
      return next;
    });

    r.light_specular = take ();
    r.env_map_parms = take ();

    for (unsigned int& l: r.literals)
      l = take ();

    return r;
  }

  void DynamicSpecular::
  Build (const Game::MaterialTechniqueSet& base, const Set& set)
  {
    auto add ([] (Game::XAssetType type, Game::XAssetHeader header) -> Game::XAssetEntry*
    {
      using DB_AddXAsset_t = Game::XAssetEntry* (Game::XAssetType, Game::XAssetHeader*);
      return Utils::Hook::Call<DB_AddXAsset_t> (0x14012E6E0) (type, &header);
    });

    auto* derived (allocator.allocate<Game::MaterialTechniqueSet> ());

    *derived = base;
    derived->name = allocator.duplicateString (set.name);
    derived->hasBeenUploaded = false;

    if (base.remappedTechniqueSet == &base)
      derived->remappedTechniqueSet = derived;

    for (Game::MaterialTechniqueType t: light_techniques)
    {
      const Game::MaterialTechnique* technique (base.techniques[t]);

      if (technique == nullptr)
        throw std::runtime_error (std::format ("{} has no technique {}", base.name, static_cast<int> (t)));

      std::size_t size (sizeof (Game::MaterialTechnique) +
                        sizeof (Game::MaterialPass) * (technique->passCount > 0 ? technique->passCount - 1 : 0));

      auto* copy (static_cast<Game::MaterialTechnique*> (allocator.allocate (size)));
      std::memcpy (copy, technique, size);
      copy->name = allocator.duplicateString (std::string (technique->name) + program_suffix);

      for (unsigned short p (0); p != copy->passCount; ++p)
      {
        Game::MaterialPass& pass (copy->passArray[p]);
        DynamicLight light (light_of (t));

        DynamicSpecularRegisters g;

        try
        {
          g = Layout (pass, light, set);
        }
        catch (const std::runtime_error& e)
        {
          throw std::runtime_error (std::format ("technique {} pass {}: {}", technique->name, p, e.what ()));
        }

        std::vector<unsigned int> program (DynamicSpecularProgram ({light, set.normal_map, set.detail}, g));

        const char* source (pass.pixelShader != nullptr && pass.pixelShader->name != nullptr
                            ? pass.pixelShader->name
                            : technique->name);
        std::string name (std::string (source[0] == ',' ? source + 1 : source) + program_suffix);

        // Two sets with the same light pass derive the same program. The
        // database keeps the first shader of a name, so we check that the
        // one there is ours before sharing it.
        //
        Game::MaterialPixelShader* shader (nullptr);

        if (const Game::XAssetEntry* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_PIXELSHADER, name.c_str ());
            e != nullptr && e->asset.header.pixelShader != nullptr)
        {
          const auto& d (e->asset.header.pixelShader->prog.loadDef);

          if (d.program == nullptr || d.programSize != program.size () ||
              std::memcmp (d.program, program.data (), program.size () * sizeof (unsigned int)) != 0)
            throw std::runtime_error (std::format ("pixel shader {} already exists with another program", name));

          shader = e->asset.header.pixelShader;
        }
        else
        {
          auto* data (allocator.allocateArray<unsigned int> (program.size ()));
          std::memcpy (data, program.data (), program.size () * sizeof (unsigned int));

          Game::MaterialPixelShader s {};
          s.name = allocator.duplicateString (name);
          s.prog.loadDef.program = data;
          s.prog.loadDef.programSize = static_cast<unsigned short> (program.size ());
          s.prog.loadDef.loadForRenderer = pass.pixelShader != nullptr ? pass.pixelShader->prog.loadDef.loadForRenderer : 0;

          Utils::Hook::Call<void (Game::MaterialPixelShader*)> (0x14001A4C0) (&s);

          if (pass.pixelShader != nullptr && pass.pixelShader->prog.ps != nullptr && s.prog.ps == nullptr)
            throw std::runtime_error ("pixel shader " + name + " could not be created");

          Game::XAssetEntry* added (add (Game::ASSET_TYPE_PIXELSHADER, {.pixelShader = &s}));

          if (added == nullptr)
            throw std::runtime_error ("pixel shader " + name + " could not be added");

          shader = added->asset.header.pixelShader;
        }

        pass.pixelShader = shader;

        // The specular color is a per-light constant like the diffuse one,
        // so it goes into the diffuse color's group.
        //
        arguments args (pass);
        unsigned int diffuse (2);

        for (std::size_t i (0); i != args.args.size (); ++i)
        {
          const Game::MaterialShaderArgument& a (args.args[i]);

          if (a.type == Game::MTL_ARG_CODE_PIXEL_CONST && a.u.codeConst.index == Game::CONST_SRC_CODE_LIGHT_DIFFUSE)
            diffuse = args.group (i);
        }

        Game::MaterialShaderArgument specular {};
        specular.type = Game::MTL_ARG_CODE_PIXEL_CONST;
        specular.dest = static_cast<unsigned short> (g.light_specular);
        specular.u.codeConst.index = Game::CONST_SRC_CODE_LIGHT_SPECULAR;
        specular.u.codeConst.firstRow = 0;
        specular.u.codeConst.rowCount = 1;

        args.insert (diffuse, specular);
        args.insert (2, material (Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER, g.specular_map, "specularMap"));
        args.insert (2, material (Game::MTL_ARG_MATERIAL_PIXEL_CONST, g.env_map_parms, "envMapParms"));

        auto* stored (allocator.allocateArray<Game::MaterialShaderArgument> (args.args.size ()));
        std::memcpy (stored, args.args.data (), args.args.size () * sizeof (Game::MaterialShaderArgument));

        pass.args = stored;
        pass.perPrimArgCount = static_cast<char> (args.prim);
        pass.perObjArgCount = static_cast<char> (args.object);
        pass.stableArgCount = static_cast<char> (args.args.size () - args.prim - args.object);
      }

      derived->techniques[t] = copy;
    }

    if (add (Game::ASSET_TYPE_TECHNIQUE_SET, {.techniqueSet = derived}) == nullptr)
      throw std::runtime_error ("technique set could not be added");
  }

  DynamicSpecular::
  DynamicSpecular ()
  {
    // The bases are the saturating sets, which Saturation builds as their
    // own bases arrive, so we build right after them.
    //
    AssetHandler::OnAdd ([] (Game::XAssetType type, Game::XAssetHeader, Game::XAssetHeader added)
    {
      if (type != Game::ASSET_TYPE_TECHNIQUE_SET || added.techniqueSet == nullptr || added.techniqueSet->name == nullptr)
        return;

      for (const Set& set: sets)
      {
        if (std::strcmp (added.techniqueSet->name, set.base) != 0)
          continue;

        // As in Saturation: a set a zone supplied is not ours to replace.
        //
        if (const auto* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, set.name);
            e != nullptr && e->zoneIndex != 0)
          continue;

        try
        {
          Build (*added.techniqueSet, set);
          Logger::Print ("Built technique set {} from {} of zone {}\n", set.name, set.base, FastFiles::Current ());
        }
        catch (const std::runtime_error& e)
        {
          Logger::PrintError (Game::CON_CHANNEL_ERROR, "Unable to build technique set {}: {}\n", set.name, e.what ());
        }
      }
    });

    if (Dedicated::IsEnabled ())
      return;

    Command::Add ("iw5SpecularSelfTest", [] () {Renderer::OnNextBackendFrame (TestDynamicSpecular);});
  }
}
