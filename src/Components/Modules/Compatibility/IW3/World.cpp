#include "World.hpp"
#include "GammaShader.hpp"
#include "ReflectionProbeShader.hpp"

#include "Components/Modules/Compatibility/Common/World.hpp"

#include "Components/Modules/Dedicated.hpp"
#include "Components/Modules/Renderer.hpp"

#include <atomic>
#include <memory>
#include <unordered_set>

namespace Components::IW3
{
  namespace
  {
    constexpr unsigned int state_bits_src_blend = 0x0000000F;
    constexpr unsigned int state_bits_blend_op = 0x00000700;
    constexpr unsigned int state_bits_gamma_write = 0x40000000;
    constexpr unsigned int blend_one = 2;

    static_assert (offsetof (Game::GfxCmdBufState, refStateBits) == 0xB54);
    static_assert (offsetof (Game::GfxCmdBufState, activeStateBits) == 0xB5C);

    unsigned int transform_probe;
    unsigned int transform_fog;
    unsigned int transform_output;

    using material_set = std::unordered_set<const Game::Material*>;

    struct world_state
    {
      std::atomic<const Game::GfxWorld*> world {nullptr};

      std::atomic<bool> probes {false};
      std::atomic<bool> fog {false};
      std::atomic<bool> blend {false};
      std::atomic<bool> glow {false};

      std::atomic<const Game::Material*> glow_setup {nullptr};
      std::atomic<const Game::Material*> glow_setup_color2 {nullptr};
      std::atomic<const Game::Material*> glow_apply {nullptr};

      std::atomic<std::shared_ptr<const material_set>> gamma_materials;
    };

    world_state state;

    bool
    in_effect (const std::atomic<bool>& flag)
    {
      const Game::GfxWorld* w (Common::World::Current ());
      return flag && w != nullptr && w == state.world;
    }

    void
    gamma_write_off (Game::GfxCmdBufState& s, unsigned int = 0)
    {
      s.prim.device->SetRenderState (D3DRS_SRGBWRITEENABLE, FALSE);
      s.activeStateBits[0] &= ~state_bits_gamma_write;
      s.refStateBits[0] &= ~state_bits_gamma_write;
    }

    void
    src_blend_one (Game::GfxCmdBufState& s, unsigned int)
    {
      s.prim.device->SetRenderState (D3DRS_SRCBLEND, D3DBLEND_ONE);
      s.activeStateBits[0] = (s.activeStateBits[0] & ~state_bits_src_blend) | blend_one;
      s.refStateBits[0] = (s.refStateBits[0] & ~state_bits_src_blend) | blend_one;
    }

    void
    output_gamma_write_off (Game::GfxCmdBufState& s, unsigned int applied)
    {
      if ((applied & transform_output) != 0)
        gamma_write_off (s);
    }

    const Game::Material*
    find_material (const char* name)
    {
      const Game::XAssetEntry* e (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_MATERIAL, name));
      return e != nullptr ? e->asset.header.material : nullptr;
    }

    void
    reset_state ()
    {
      state.probes = false;
      state.fog = false;
      state.blend = false;
      state.glow = false;
      state.gamma_materials.store (nullptr);
      state.world = nullptr;
    }

    void
    print_state ()
    {
      const Game::GfxWorld* current (Common::World::Current ());
      std::string w (current != nullptr && current->name != nullptr ? current->name : "");
      std::string file (std::format ("{}{}", WorldRecord::prefix, w));
      std::shared_ptr<const material_set> materials (state.gamma_materials.load ());

      Logger::Print ("world {}: {} reflection probes, {} fog, {} glow, {} IW3 blended materials, generation {}, record {} {}\n",
                     w.empty () ? "(none)" : w,
                     in_effect (state.probes) ? "IW3" : "IW4",
                     in_effect (state.fog) ? "IW3" : "IW4",
                     in_effect (state.glow) ? "IW3" : "IW4",
                     state.blend && materials != nullptr ? materials->size () : 0,
                     Common::World::Generation (),
                     file,
                     Game::DB_FindXAssetEntry (Game::ASSET_TYPE_RAWFILE, file.c_str ()) != nullptr ? "loaded" : "not loaded");

      Common::World::PrintVariants ();
    }
  }

  Common::World::PassRequest World::
  Pass (const Game::GfxCmdBufState& s, const Game::MaterialPass& pass, unsigned int pass_index)
  {
    if (in_effect (state.glow))
    {
      const Game::Material* m (s.material);

      if (m == state.glow_setup || m == state.glow_setup_color2)
        return {0, gamma_write_off};

      if (m == state.glow_apply)
        return {0, src_blend_one};
    }

    bool probes (in_effect (state.probes));
    bool fog (in_effect (state.fog));
    std::shared_ptr<const material_set> materials (in_effect (state.blend) ? state.gamma_materials.load () : nullptr);

    if ((!probes && !fog && materials == nullptr) || pass.pixelShader == nullptr)
      return {};

    const Game::Material* material (s.material);
    unsigned int bits (material->stateBitsTable[material->stateBitsEntry[s.techType] + pass_index].loadBits[0]);
    bool gamma ((bits & state_bits_gamma_write) != 0);

    unsigned int requested (0);

    if (probes && (pass.customSamplerFlags & Common::World::custom_sampler_reflection_probe) != 0)
      requested |= transform_probe;

    if (fog && gamma)
      requested |= transform_fog;

    if (materials != nullptr && gamma && (bits & state_bits_blend_op) != 0 && materials->contains (material))
      requested |= transform_output;

    return {requested, requested != 0 ? output_gamma_write_off : nullptr};
  }

  void World::
  Evaluate (const Game::GfxWorld& world, const std::string& file, const std::string& text)
  {
    std::string w (world.name);
    WorldRecord record;

    if (auto e = WorldRecord::Parse (text, record))
    {
      Game::Com_Error (Game::ERR_DROP, "World %s can't be drawn: its compatibility record %s: %s",
                       w.c_str (), file.c_str (), e->c_str ());
      return;
    }

    if (!record.unsupported_renderer.empty ())
    {
      Game::Com_Error (Game::ERR_DROP, "World %s can't be drawn: its compatibility record %s asks for \"%s\", which this version of IW4x doesn't support",
                       w.c_str (), file.c_str (), record.unsupported_renderer.front ().c_str ());
      return;
    }

    if (!record.unsupported_gameplay.empty ())
    {
      Game::Com_Error (Game::ERR_DROP, "World %s can't be played: its compatibility record %s asks for \"%s\", which this version of IW4x doesn't support",
                       w.c_str (), file.c_str (), record.unsupported_gameplay.front ().c_str ());
      return;
    }

    auto materials (std::make_shared<material_set> ());

    for (const std::string& m: record.gamma_blend)
    {
      const Game::Material* material (find_material (m.c_str ()));

      if (material == nullptr)
      {
        Game::Com_Error (Game::ERR_DROP, "World %s can't be drawn: its compatibility record %s names the material %s to blend the IW3 way, which isn't loaded",
                         w.c_str (), file.c_str (), m.c_str ());
        return;
      }

      materials->insert (material);
    }

    if (record.glow && state.glow_apply == nullptr)
    {
      const Game::Material* setup (find_material ("glow_consistent_setup"));
      const Game::Material* setup_color2 (find_material ("glow_consistent_setup_color2"));
      const Game::Material* apply (find_material ("glow_apply_bloom"));

      if (setup == nullptr || setup_color2 == nullptr || apply == nullptr)
      {
        Game::Com_Error (Game::ERR_DROP, "World %s can't be drawn: its compatibility record %s asks for the IW3 glow but the glow materials aren't loaded",
                         w.c_str (), file.c_str ());
        return;
      }

      state.glow_setup = setup;
      state.glow_setup_color2 = setup_color2;
      state.glow_apply = apply;
    }

    if (record.reflection_probes || record.fog_blend || record.glow || !materials->empty ())
      state.world = &world;

    if (record.reflection_probes)
    {
      state.probes = true;
      Logger::Print ("World {} has IW3 reflection probes; they are decoded the IW3 way\n", w);
    }

    if (record.fog_blend)
    {
      state.fog = true;
      Logger::Print ("World {} has IW3 fog; it is mixed in the IW3 way\n", w);
    }

    if (record.glow)
    {
      state.glow = true;
      Logger::Print ("World {} has IW3 glow; it is produced the IW3 way\n", w);
    }

    if (!materials->empty ())
    {
      std::size_t n (materials->size ());
      state.gamma_materials.store (std::move (materials));
      state.blend = true;
      Logger::Print ("World {} has {} IW3 materials that blend; they are blended the IW3 way\n", w, n);
    }
  }

  World::
  World ()
  {
    if (Dedicated::IsEnabled ())
      return;

    transform_probe = Common::World::AddTransform (
      "_iw3probe",
      "decode the world's IW3 reflection probes and draws them the IW4 way",
      [] (const std::vector<unsigned int>& p, const char* shader)
      {
        return DecodeReflectionProbe (p.data (), p.size (), ProbeDecodeFor (shader));
      });

    transform_fog = Common::World::AddTransform (
      "_iw3fog",
      "mix in the world's fog the IW3 way and mixes it in the IW4 way",
      [] (const std::vector<unsigned int>& p, const char*)
      {
        return MixGammaFog (p.data (), p.size ());
      });

    transform_output = Common::World::AddTransform (
      "_iw3blend",
      "blend an IW3 material the IW3 way and blends it the IW4 way",
      [] (const std::vector<unsigned int>& p, const char*)
      {
        return EncodeGammaOutput (p.data (), p.size ());
      });

    Common::World::AddGame (WorldRecord::prefix, reset_state, Evaluate, Pass);

    Command::Add ("probeEncoding", [] () {print_state ();});
    Command::Add ("probeEncodingSelfTest", [] () {Renderer::OnNextBackendFrame (TestReflectionProbeDecode);});
  }
}
