#include "SkinTechnique.hpp"
#include "Components/Modules/Compatibility/Common/Shader.hpp"

#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/FastFiles.hpp"

#include <unordered_map>

namespace Components::IW3
{
  using namespace Common::Shader;

  namespace
  {
    constexpr const char* technique_set = "mc_l_sm_skin_r0c0n0s0";
    constexpr const char* base_technique_set = "mc_l_sm_r0c0n0s0";

    constexpr std::uintptr_t add_asset = 0x14012E6E0;
    constexpr std::uintptr_t create_pixel_shader = 0x14001A4C0;

    constexpr unsigned int register_mask = 0x30001FFF;
    constexpr unsigned int constant_wwww = 0xA0FF0000;

    Utils::Memory::Allocator allocator;

    std::optional<std::vector<unsigned int>>
    scale_probe (const unsigned int* program, std::size_t size)
    {
      std::optional<unsigned int> probe (FindConstant (program, size, "reflectionProbeSampler", sampler_set));

      if (!probe)
        return std::nullopt;

      std::optional<unsigned int> env (FindConstant (program, size, "envMapParms", float4_set));

      if (!env)
        throw std::runtime_error ("samples the reflection probe without envMapParms");

      Program p;

      if (auto e = Parse (program, size, p))
        throw std::runtime_error (*e);

      const Instruction* sample (nullptr);

      for (const Instruction& in: p.instructions)
      {
        if (in.opcode != texldl_opcode || RegisterNumber (program[in.offset + 3]) != *probe)
          continue;

        if (sample != nullptr)
          throw std::runtime_error ("samples the reflection probe twice");

        sample = &in;
      }

      if (sample == nullptr)
        throw std::runtime_error ("never samples the reflection probe");

      unsigned int sampled (program[sample->offset + 1] & register_mask);
      std::size_t square (sample->offset + 1 + sample->length);

      if (square + 4 > size                                ||
          Opcode (program[square]) != mul_opcode           ||
          InstructionLength (program[square]) != 3         ||
          (program[square + 1] & register_mask) != sampled ||
          WriteMask (program[square + 1]) != 0x7           ||
          (program[square + 2] & register_mask) != sampled ||
          (program[square + 3] & register_mask) != sampled)
        throw std::runtime_error ("doesn't square the reflection probe sample");

      std::vector<unsigned int> r (program, program + size);

      const unsigned int scale[]
      {
        Op (mul_opcode, 3),
        program[square + 1],
        program[square + 2] & ~modifier_mask,
        constant_wwww | *env
      };

      r.insert (r.begin () + static_cast<std::ptrdiff_t> (square + 4), std::begin (scale), std::end (scale));
      return r;
    }

    std::string
    skin_name (const char* name)
    {
      std::string s (name[0] == ',' ? name + 1 : name);
      std::size_t p (s.find ("r0c0n0s0"));

      if (p == std::string::npos)
        throw std::runtime_error ("name " + s + " has no r0c0n0s0");

      return s.substr (0, p) + "skin_" + s.substr (p);
    }

    Game::XAssetEntry*
    add (Game::XAssetType type, Game::XAssetHeader header)
    {
      return Utils::Hook::Call<Game::XAssetEntry* (Game::XAssetType, Game::XAssetHeader*)> (add_asset) (type, &header);
    }

    Game::MaterialPixelShader*
    scaled_shader (const Game::MaterialPixelShader& s)
    {
      std::optional<std::vector<unsigned int>> program (scale_probe (s.prog.loadDef.program, s.prog.loadDef.programSize));

      if (!program)
        return nullptr;

      auto* data (allocator.allocateArray<unsigned int> (program->size ()));
      std::memcpy (data, program->data (), program->size () * sizeof (unsigned int));

      Game::MaterialPixelShader shader {};
      shader.name = allocator.duplicateString (skin_name (s.name));
      shader.prog.loadDef.program = data;
      shader.prog.loadDef.programSize = static_cast<unsigned short> (program->size ());
      shader.prog.loadDef.loadForRenderer = s.prog.loadDef.loadForRenderer;

      Utils::Hook::Call<void (Game::MaterialPixelShader*)> (create_pixel_shader) (&shader);

      if (s.prog.ps != nullptr && shader.prog.ps == nullptr)
        throw std::runtime_error ("pixel shader " + std::string (shader.name) + " could not be created");

      Game::XAssetEntry* e (add (Game::ASSET_TYPE_PIXELSHADER, {.pixelShader = &shader}));

      if (e == nullptr)
        throw std::runtime_error ("pixel shader " + std::string (shader.name) + " could not be added");

      return e->asset.header.pixelShader;
    }

    void
    build (const Game::MaterialTechniqueSet& base)
    {
      allocator.clear ();

      auto* set (allocator.allocate<Game::MaterialTechniqueSet> ());
      *set = base;
      set->name = allocator.duplicateString (technique_set);
      set->hasBeenUploaded = false;

      if (base.remappedTechniqueSet == &base)
        set->remappedTechniqueSet = set;

      std::unordered_map<const Game::MaterialTechnique*, Game::MaterialTechnique*> techniques;
      std::unordered_map<const Game::MaterialPixelShader*, Game::MaterialPixelShader*> shaders;

      for (Game::MaterialTechnique*& slot: set->techniques)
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

        auto* copy (static_cast<Game::MaterialTechnique*> (allocator.allocate (size)));
        std::memcpy (copy, &t, size);

        bool changed (false);

        for (unsigned short p (0); p != copy->passCount; ++p)
        {
          Game::MaterialPass& pass (copy->passArray[p]);
          const Game::MaterialPixelShader* s (pass.pixelShader);

          if (s == nullptr || s->prog.loadDef.program == nullptr)
            throw std::runtime_error ("technique " + std::string (t.name) + " has a pass without a pixel shader program");

          auto i (shaders.find (s));

          if (i == shaders.end ())
          {
            Game::MaterialPixelShader* scaled (scaled_shader (*s));

            if (scaled == nullptr)
              continue;

            i = shaders.emplace (s, scaled).first;
          }

          pass.pixelShader = i->second;
          changed = true;
        }

        if (changed)
          copy->name = allocator.duplicateString (skin_name (t.name));

        techniques.emplace (slot, changed ? copy : slot);
        slot = changed ? copy : slot;
      }

      if (shaders.empty ())
        throw std::runtime_error ("no pass of the base samples the reflection probe");

      if (add (Game::ASSET_TYPE_TECHNIQUE_SET, {.techniqueSet = set}) == nullptr)
        throw std::runtime_error ("technique set could not be added");
    }

    bool
    loaded_by_zone (const char* name)
    {
      const Game::XAssetEntry* e (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, name));
      return e != nullptr && e->zoneIndex != 0;
    }
  }

  SkinTechnique::
  SkinTechnique ()
  {
    AssetHandler::OnAdd ([] (Game::XAssetType type, Game::XAssetHeader, Game::XAssetHeader added)
    {
      if (type != Game::ASSET_TYPE_TECHNIQUE_SET || added.techniqueSet == nullptr)
        return;

      if (std::strcmp (added.techniqueSet->name, base_technique_set) != 0)
        return;

      if (!loaded_by_zone (base_technique_set) || loaded_by_zone (technique_set))
        return;

      try
      {
        build (*added.techniqueSet);
        Logger::Print ("Built technique set {} from {} of zone {}\n", technique_set, base_technique_set, FastFiles::Current ());
      }
      catch (const std::runtime_error& e)
      {
        Logger::PrintError (Game::CON_CHANNEL_ERROR, "Unable to build technique set {}: {}\n", technique_set, e.what ());
      }
    });
  }
}
