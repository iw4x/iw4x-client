#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/Command.hpp"
#include "Components/Modules/Renderer.hpp"
#include "Components/Modules/Dedicated.hpp"
#include "Components/Modules/Events.hpp"
#include "Components/Modules/FastFiles.hpp"
#include "Components/Modules/Compatibility/Common/Record.hpp"
#include "Program.hpp"
#include "Thermal.hpp"

namespace Components::IW5
{
  Utils::Memory::Allocator Thermal::allocator;

  namespace
  {
    // The loop in R_AddDObjSurfacesCamera (0x1400204C0) that walks a
    // model's surfaces keeps a pointer to the current material slot in r10
    // and the surface index in esi. At its head (0x1400205B0) it points
    // r10 at rg.thermalBody instead when the model draws in thermal vision,
    // and then reads the material through r10 (0x1400205F9, 0x140020661)
    // and steps it by 8 (0x1400206F5). We replace the 17 bytes that pick
    // the slot.
    //
    constexpr std::uintptr_t select_slot = 0x1400205B0;
    constexpr std::size_t select_slot_size = 17;
    constexpr std::uintptr_t thermal_body = 0x148CC8468;

    constexpr std::uintptr_t setup_pass_const_state = 0x350;

    // Models have at most this many surfaces (XModel's numsurfs is a
    // byte), so one slot per surface covers any model.
    //
    constexpr unsigned int slot_count = 256;

    Dvar::Var color_scale;
    Dvar::Var color_offset;
    Dvar::Var detail_scale;

    Common::RecordCache<const Game::Material*, const Game::Material*> proxies;

    const Game::Material*
    load_proxy (const Game::Material& material)
    {
      std::string file (std::format ("{}{}", Thermal::record_prefix, material.info.name));
      std::optional<std::string> text (Common::FindRawFile (file));

      if (!text)
        return nullptr;

      Thermal::Record r;

      if (auto e = Thermal::Record::Parse (*text, r))
      {
        Logger::Print (Game::CON_CHANNEL_ERROR,
                       "Material {} draws the stock way: its compatibility record {}: {}\n",
                       material.info.name, file, *e);
        return nullptr;
      }

      for (const std::string& c: r.unsupported_renderer)
      {
        Logger::Print (Game::CON_CHANNEL_ERROR,
                       "Material {} draws the stock way where its compatibility record {} asks for \"{}\", which this version of IW4x doesn't support\n",
                       material.info.name, file, c);
      }

      if (r.thermal.empty ())
        return nullptr;

      const Game::XAssetEntry* e (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_MATERIAL, r.thermal.c_str ()));

      if (e == nullptr || e->zoneIndex == 0 || e->asset.header.material == nullptr)
      {
        Logger::Print (Game::CON_CHANNEL_ERROR,
                       "Material {} draws with the thermal body material in thermal vision: its thermal material {} isn't loaded\n",
                       material.info.name, r.thermal);
        return nullptr;
      }

      return e->asset.header.material;
    }
  }

  std::optional<std::string> Thermal::Record::
  Parse (std::string_view text, Record& record)
  {
    std::vector<Common::RecordLine> lines;

    if (auto e = Common::ReadRecord (text, record_header, {"renderer"}, lines))
      return e;

    Record r;

    for (const Common::RecordLine& l: lines)
    {
      if (l.Names ("renderer", "thermal"))
      {
        if (l.arguments.size () != 1)
          return l.Error ("doesn't name one material");

        if (!r.thermal.empty ())
          return l.Error ("repeats a capability");

        r.thermal = l.arguments[0];
      }
      else
        r.unsupported_renderer.emplace_back (l.text);
    }

    record = std::move (r);
    return std::nullopt;
  }

  const Game::Material* Thermal::
  Find (const Game::Material* material)
  {
    if (material == nullptr || material->info.name == nullptr)
      return nullptr;

    return proxies.Find (material, [material] () {return load_proxy (*material);});
  }

  void Thermal::
  Build (const Game::MaterialTechniqueSet& zfeather)
  {
    auto add ([] (Game::XAssetType type, Game::XAssetHeader header) -> Game::XAssetEntry*
    {
      using DB_AddXAsset_t = Game::XAssetEntry* (Game::XAssetType, Game::XAssetHeader*);
      return Utils::Hook::Call<DB_AddXAsset_t> (0x14012E6E0) (type, &header);
    });

    const Game::MaterialTechnique* emissive (zfeather.techniques[Game::TECHNIQUE_EMISSIVE]);

    if (emissive == nullptr || emissive->passCount != 1)
      throw std::runtime_error ("it has no single-pass emissive technique");

    const Game::MaterialPass& source (emissive->passArray[0]);

    // The emissive pass's vertex shader transforms the position and passes
    // the texture coordinates through as IW5's vs_thermal_dtex does. What
    // else it writes, from featherParms and the fog, our pixel shader
    // doesn't read, so the pass keeps every argument but the pixel shader's
    // and that material constant.
    //
    std::vector<Game::MaterialShaderArgument> args;
    unsigned int prim (0), object (0);

    int n (source.perPrimArgCount + source.perObjArgCount + source.stableArgCount);

    for (int i (0); i != n; ++i)
    {
      const Game::MaterialShaderArgument& a (source.args[i]);

      if (a.type != Game::MTL_ARG_MATERIAL_VERTEX_CONST &&
          a.type != Game::MTL_ARG_LITERAL_VERTEX_CONST &&
          a.type != Game::MTL_ARG_CODE_VERTEX_CONST)
        continue;

      if (a.type == Game::MTL_ARG_MATERIAL_VERTEX_CONST)
        continue;

      args.push_back (a);

      if (i < source.perPrimArgCount)
        ++prim;
      else if (i < source.perPrimArgCount + source.perObjArgCount)
        ++object;
    }

    // Then the pixel shader's, in the game's order for the stable group:
    // material samplers and constants by name, then the literal.
    //
    auto* offset (allocator.allocateArray<float> (4));
    offset[0] = 0.0f;
    offset[1] = 1.0f;
    offset[2] = 1.0f;
    offset[3] = 0.0f;

    auto material ([] (Game::MaterialShaderArgumentType type, unsigned int dest, const char* name)
    {
      Game::MaterialShaderArgument a {};
      a.type = type;
      a.dest = static_cast<unsigned short> (dest);
      a.u.nameHash = Game::R_HashString (name);
      return a;
    });

    std::vector<Game::MaterialShaderArgument> samplers
    {
      material (Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER, ThermalRegisters::color_map, "colorMap"),
      material (Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER, ThermalRegisters::normal_map, "normalMap"),
      material (Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER, ThermalRegisters::heat_map, "heatmap")
    };

    std::ranges::sort (samplers, {}, [] (const Game::MaterialShaderArgument& a) {return a.u.nameHash;});

    std::size_t stable (args.size ());

    auto at ([&args, stable] (Game::MaterialShaderArgumentType type)
    {
      auto i (args.begin () + stable);

      while (i != args.end () && i->type <= type)
        ++i;

      return i;
    });

    args.insert (at (Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER), samplers.begin (), samplers.end ());
    args.insert (at (Game::MTL_ARG_MATERIAL_PIXEL_CONST),
                 material (Game::MTL_ARG_MATERIAL_PIXEL_CONST, ThermalRegisters::heat_map_detail, "heatMapDetail"));

    Game::MaterialShaderArgument literal {};
    literal.type = Game::MTL_ARG_LITERAL_PIXEL_CONST;
    literal.dest = ThermalRegisters::color_offset;
    literal.u.literalConst = offset;
    args.insert (at (Game::MTL_ARG_LITERAL_PIXEL_CONST), literal);

    // The pixel shader.
    //
    std::vector<unsigned int> code (ThermalProgram ());
    auto* data (allocator.allocateArray<unsigned int> (code.size ()));
    std::memcpy (data, code.data (), code.size () * sizeof (unsigned int));

    Game::MaterialPixelShader shader {};
    shader.name = allocator.duplicateString (program);
    shader.prog.loadDef.program = data;
    shader.prog.loadDef.programSize = static_cast<unsigned short> (code.size ());
    shader.prog.loadDef.loadForRenderer = source.pixelShader != nullptr ? source.pixelShader->prog.loadDef.loadForRenderer : 0;

    Utils::Hook::Call<void (Game::MaterialPixelShader*)> (0x14001A4C0) (&shader);

    if (source.pixelShader != nullptr && source.pixelShader->prog.ps != nullptr && shader.prog.ps == nullptr)
      throw std::runtime_error ("pixel shader could not be created");

    Game::XAssetEntry* e (add (Game::ASSET_TYPE_PIXELSHADER, {.pixelShader = &shader}));

    if (e == nullptr)
      throw std::runtime_error ("pixel shader could not be added");

    // The technique. Its flags lose what only the emissive pass's pixel
    // arguments asked for (the resolved scene and the float z buffer).
    //
    auto* technique (allocator.allocate<Game::MaterialTechnique> ());
    *technique = *emissive;
    technique->name = allocator.duplicateString (program);
    technique->flags &= ~static_cast<unsigned short> (0x1 | 0x2 | 0x40 | 0x80);

    Game::MaterialPass& pass (technique->passArray[0]);
    pass.pixelShader = e->asset.header.pixelShader;
    pass.customSamplerFlags = 0;

    auto* stored (allocator.allocateArray<Game::MaterialShaderArgument> (args.size ()));
    std::memcpy (stored, args.data (), args.size () * sizeof (Game::MaterialShaderArgument));

    pass.args = stored;
    pass.perPrimArgCount = static_cast<char> (prim);
    pass.perObjArgCount = static_cast<char> (object);
    pass.stableArgCount = static_cast<char> (args.size () - prim - object);

    auto* set (allocator.allocate<Game::MaterialTechniqueSet> ());
    *set = zfeather;
    set->name = allocator.duplicateString (technique_set);
    set->hasBeenUploaded = false;
    set->remappedTechniqueSet = set;

    for (Game::MaterialTechnique*& t: set->techniques)
      t = nullptr;

    for (Game::MaterialTechniqueType t: {Game::TECHNIQUE_UNLIT,
                                         Game::TECHNIQUE_EMISSIVE,
                                         Game::TECHNIQUE_EMISSIVE_DFOG,
                                         Game::TECHNIQUE_EMISSIVE_SHADOW,
                                         Game::TECHNIQUE_EMISSIVE_SHADOW_DFOG})
      set->techniques[t] = technique;

    if (add (Game::ASSET_TYPE_TECHNIQUE_SET, {.techniqueSet = set}) == nullptr)
      throw std::runtime_error ("technique set could not be added");
  }

  void Thermal::
  SetupPass (Game::GfxCmdBufContext context, unsigned int)
  {
    // IW5 sets these per view as the code constant thermalColorOffset:
    // offset, scale, detail scale and 0.
    //
    float c[4] = {color_offset.get<float> (), color_scale.get<float> (), detail_scale.get<float> (), 0.0f};

    Game::GfxCmdBufState* state (context.state);
    state->prim.device->SetPixelShaderConstantF (ThermalRegisters::color_offset, c, 1);

    // As in Saturation::SetupPass.
    //
    auto* cache (reinterpret_cast<std::uint64_t*> (reinterpret_cast<unsigned char*> (state) + setup_pass_const_state));
    cache[ThermalRegisters::color_offset] = ~0ull;
  }

  Thermal::
  Thermal ()
  {
    AssetHandler::OnAdd ([] (Game::XAssetType type, Game::XAssetHeader, Game::XAssetHeader added)
    {
      if (type != Game::ASSET_TYPE_TECHNIQUE_SET || added.techniqueSet == nullptr ||
          added.techniqueSet->name == nullptr || std::strcmp (added.techniqueSet->name, base) != 0)
        return;

      if (const auto* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, base);
          e == nullptr || e->zoneIndex == 0)
        return;

      if (const auto* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, technique_set);
          e != nullptr && e->zoneIndex != 0)
        return;

      try
      {
        Build (*added.techniqueSet);
        Logger::Print ("Built technique set {} from {} of zone {}\n", technique_set, base, FastFiles::Current ());
      }
      catch (const std::runtime_error& e)
      {
        Logger::PrintError (Game::CON_CHANNEL_ERROR, "Unable to build technique set {}: {}\n", technique_set, e.what ());
      }
    });

    Events::AfterDatabaseLoaded ([] () {proxies.Clear ();});

    // Everything else concerns drawing.
    //
    if (Dedicated::IsEnabled ())
      return;

    color_scale = Dvar::Register<float> ("r_thermalColorScale", 1.0f, -4.0f, 4.0f, Game::DVAR_CHEAT,
      "Scale of the thermal colors (offset + scale * color) of IW5 materials");
    color_offset = Dvar::Register<float> ("r_thermalColorOffset", 0.0f, -4.0f, 4.0f, Game::DVAR_CHEAT,
      "Offset of the thermal colors (offset + scale * color) of IW5 materials");
    detail_scale = Dvar::Register<float> ("r_thermalDetailScale", 1.0f, -4.0f, 4.0f, Game::DVAR_CHEAT,
      "Scale of the detail that is added to the thermal map of IW5 materials from the normal map");

    Command::Add ("iw5ThermalSelfTest", [] () {Renderer::OnNextBackendFrame (TestThermal);});

    Utils::Hook (select_slot, Thermal_SelectMaterial_Stub, HOOK_JUMP).install ()->quick ();
    Utils::Hook::Nop (select_slot + 12, select_slot_size - 12);
  }
}

extern "C"
{
  // Return the slot the surface's material is read from in thermal vision.
  // The first surface's slot is the start of the model's material array,
  // which we keep since the loop only ever steps the pointer we give it.
  //
  Game::Material**
  Thermal_SelectMaterial (Game::Material** slot, unsigned int index)
  {
    using namespace Components::IW5;

    thread_local Game::Material** materials;
    thread_local Game::Material* slots[slot_count];

    auto** body (reinterpret_cast<Game::Material**> (thermal_body));

    if (index == 0)
      materials = slot;

    if (index >= slot_count || materials == nullptr)
      return body;

    const Game::Material* proxy (Thermal::Find (materials[index]));

    slots[index] = proxy != nullptr ? const_cast<Game::Material*> (proxy) : *body;
    return &slots[index];
  }
}
