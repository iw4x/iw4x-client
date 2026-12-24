#include "World.hpp"
#include "ReflectionProbeShader.hpp"

#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/Dedicated.hpp"
#include "Components/Modules/Renderer.hpp"
#include "Components/Modules/Scheduler.hpp"

#include <atomic>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace Components::IW3
{
  namespace
  {
    constexpr std::uintptr_t setup_pass = 0x14006BD30;
    constexpr std::uintptr_t setup_pass_calls[]
    {
      0x14003A600, 0x140049897, 0x140050904, 0x140050A58, 0x140050B72,
      0x140050CA2, 0x140050DD2, 0x140050F05, 0x140051054, 0x14005118D,
      0x1400512EA, 0x14005143A, 0x14005155C, 0x1400516A6, 0x140054FD4
    };

    constexpr std::uintptr_t create_pixel_shader = 0x14001A4C0;
    constexpr std::uintptr_t renderer_draw = 0x148CC8028;

    constexpr unsigned char custom_sampler_reflection_probe = 1;

    static_assert (offsetof (Game::GfxWorld, draw) == 0x78);

    constexpr unsigned int transform_probe = 0x1;

    struct world_state
    {
      std::atomic<const Game::GfxWorld*> world {nullptr};

      std::atomic<bool> probes {false};
      std::atomic<unsigned int> generation {0};
      std::atomic<bool> pending {false};
    };

    world_state state;

    const Game::GfxWorld* evaluated_world (nullptr);

    struct variant
    {
      Game::MaterialPixelShader shader {};
      std::vector<unsigned int> program;
      std::string name;

      const unsigned int* source = nullptr;
      unsigned short source_size = 0;

      unsigned int transforms = 0;
    };

    struct variant_key
    {
      const Game::MaterialPixelShader* shader;
      unsigned int transforms;

      bool
      operator== (const variant_key&) const = default;
    };

    struct variant_key_hash
    {
      std::size_t
      operator() (const variant_key& k) const noexcept
      {
        return std::hash<const void*> () (k.shader) ^ (static_cast<std::size_t> (k.transforms) << 1);
      }
    };

    unsigned int released_generation (0);
    std::unordered_map<variant_key, std::unique_ptr<variant>, variant_key_hash> variants;
    std::unordered_set<variant_key, variant_key_hash> plain;
    std::unordered_set<variant_key, variant_key_hash> failed;
    std::vector<std::unique_ptr<variant>> retired;

    struct transform
    {
      unsigned int bit;
      std::string_view suffix;
      std::string_view failure;
      Shader::Result (*apply) (const std::vector<unsigned int>& program, const char* shader);
    };

    const transform transforms[]
    {
      {
        transform_probe,
        "_iw3probe",
        "decode the world's IW3 reflection probes and draws them the IW4 way",
        [] (const std::vector<unsigned int>& p, const char* shader)
        {
          return DecodeReflectionProbe (p.data (), p.size (), ProbeDecodeFor (shader));
        }
      }
    };

    const Game::GfxWorld*
    renderer_world ()
    {
      const Game::GfxWorldDraw* d (*reinterpret_cast<Game::GfxWorldDraw* const*> (renderer_draw));

      if (d == nullptr)
        return nullptr;

      return reinterpret_cast<const Game::GfxWorld*> (reinterpret_cast<const char*> (d) - offsetof (Game::GfxWorld, draw));
    }

    bool
    in_effect (const std::atomic<bool>& flag)
    {
      const Game::GfxWorld* w (renderer_world ());
      return flag && w != nullptr && w == state.world;
    }

    void
    retire (std::unique_ptr<variant>& v)
    {
      if (v->shader.prog.ps != nullptr)
        v->shader.prog.ps->Release ();

      v->shader.prog.ps = nullptr;
      retired.push_back (std::move (v));
    }

    variant*
    find_variant (const Game::MaterialPixelShader* shader, unsigned int requested)
    {
      variant_key k {shader, requested};

      if (auto i (variants.find (k)); i != variants.end ())
      {
        if (i->second->source == shader->prog.loadDef.program &&
            i->second->source_size == shader->prog.loadDef.programSize)
          return i->second.get ();

        retire (i->second);
        variants.erase (i);
      }

      if (plain.contains (k) || failed.contains (k))
        return nullptr;

      const auto& def (shader->prog.loadDef);
      const char* name (shader->name != nullptr ? shader->name : "");

      if (def.program == nullptr)
      {
        plain.insert (k);
        return nullptr;
      }

      std::vector<unsigned int> program (def.program, def.program + def.programSize);
      std::string suffix;
      unsigned int applied (0);
      bool error (false);

      for (const transform& t: transforms)
      {
        if ((requested & t.bit) == 0)
          continue;

        Shader::Result r (t.apply (program, name));

        if (r.program)
        {
          program = std::move (*r.program);
          suffix += t.suffix;
          applied |= t.bit;
        }
        else if (!r.error.empty ())
        {
          error = true;
          Logger::PrintError (Game::CON_CHANNEL_ERROR, "Pixel shader {} can't {}: it {}\n", name, t.failure, r.error);
        }
      }

      if (applied == 0)
      {
        (error ? failed : plain).insert (k);
        return nullptr;
      }

      auto v (std::make_unique<variant> ());
      v->program = std::move (program);
      v->name = name + suffix;
      v->shader.name = v->name.c_str ();
      v->shader.prog.loadDef.program = v->program.data ();
      v->shader.prog.loadDef.programSize = static_cast<unsigned short> (v->program.size ());
      v->shader.prog.loadDef.loadForRenderer = def.loadForRenderer;
      v->source = def.program;
      v->source_size = def.programSize;
      v->transforms = applied;

      Utils::Hook::Call<void (Game::MaterialPixelShader*)> (create_pixel_shader) (&v->shader);

      if (v->shader.prog.ps == nullptr)
      {
        failed.insert (k);
        Logger::PrintError (Game::CON_CHANNEL_ERROR,
                            "Pixel shader {} can't be drawn the IW3 way and is drawn the IW4 way: its variant {} could not be created\n",
                            name, v->name);
        return nullptr;
      }

      return variants.emplace (k, std::move (v)).first->second.get ();
    }

    void
    reset_state ()
    {
      state.probes = false;
    }

    void
    print_state ()
    {
      const Game::GfxWorld* current (renderer_world ());
      std::string w (current != nullptr && current->name != nullptr ? current->name : "");
      std::string file (std::format ("{}{}", WorldRecord::prefix, w));

      Logger::Print ("world {}: {} reflection probes, generation {}, record {} {}\n",
                     w.empty () ? "(none)" : w,
                     in_effect (state.probes) ? "IW3" : "IW4",
                     state.generation.load (),
                     file,
                     Game::DB_FindXAssetEntry (Game::ASSET_TYPE_RAWFILE, file.c_str ()) != nullptr ? "loaded" : "not loaded");

      Renderer::OnNextBackendFrame ([] (IDirect3DDevice9*)
      {
        Logger::Print ("render thread: {} variants, {} plain, {} failed, made at generation {}\n",
                       variants.size (), plain.size (), failed.size (), released_generation);

        for (const auto& [k, v]: variants)
        {
          Logger::Print ("  {} -> {}\n", k.shader->name != nullptr ? k.shader->name : "", v->name);
        }
      });
    }
  }

  void World::
  Release ()
  {
    for (auto& [k, v]: variants)
    {
      v->program = {};
      v->shader.prog.loadDef.program = nullptr;
      retire (v);
    }

    variants.clear ();
    plain.clear ();
    failed.clear ();

    released_generation = state.generation;
  }

  void World::
  SetupPass (Game::GfxCmdBufContext context, unsigned int pass_index)
  {
    auto original (Utils::Hook::Call<void (Game::GfxCmdBufContext, unsigned int)> (setup_pass));

    if (released_generation != state.generation)
      Release ();

    if (!in_effect (state.probes))
      return original (context, pass_index);

    Game::GfxCmdBufState* s (context.state);
    const Game::MaterialPass& pass (s->technique->passArray[pass_index]);

    if ((pass.customSamplerFlags & custom_sampler_reflection_probe) == 0 || pass.pixelShader == nullptr)
      return original (context, pass_index);

    variant* v (find_variant (pass.pixelShader, transform_probe));

    if (v == nullptr)
      return original (context, pass_index);

    Game::MaterialPixelShader* shader (&v->shader);

    if (s->pixelShader == shader)
    {
      s->pixelShader = pass.pixelShader;
      original (context, pass_index);
      s->pixelShader = shader;
    }
    else
    {
      original (context, pass_index);
      s->prim.device->SetPixelShader (shader->prog.ps);
      s->pixelShader = shader;
    }
  }

  void World::
  Evaluate ()
  {
    const Game::GfxWorld* current (renderer_world ());

    if (current != evaluated_world)
    {
      evaluated_world = current;
      ++state.generation;
    }

    reset_state ();
    state.world = nullptr;

    if (current == nullptr || current->name == nullptr)
      return;

    std::string w (current->name);
    std::string file (std::format ("{}{}", WorldRecord::prefix, w));
    std::optional<std::string> text (FindRawFile (file));

    if (!text)
      return;

    WorldRecord record;

    if (auto e = WorldRecord::Parse (*text, record))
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

    if (record.reflection_probes)
    {
      state.world = current;
      state.probes = true;
      Logger::Print ("World {} has IW3 reflection probes; they are decoded the IW3 way\n", w);
    }
  }

  World::
  World ()
  {
    if (Dedicated::IsEnabled ())
      return;

    for (std::uintptr_t c: setup_pass_calls)
    {
      Utils::Hook (c, SetupPass, HOOK_CALL).install ()->quick ();
    }

    AssetHandler::OnAdd ([] (Game::XAssetType type, Game::XAssetHeader, Game::XAssetHeader added)
    {
      if (type == Game::ASSET_TYPE_RAWFILE                  &&
          added.rawfile != nullptr                          &&
          added.rawfile->name != nullptr                    &&
          std::string_view (added.rawfile->name).starts_with (WorldRecord::prefix))
      {
        state.pending = true;
        return;
      }

      if (type == Game::ASSET_TYPE_GFXWORLD)
      {
        reset_state ();
        ++state.generation;
        state.pending = true;
      }
    });

    auto check ([] ()
    {
      if (state.pending.exchange (false) || renderer_world () != evaluated_world)
        Evaluate ();
    });

    Scheduler::Loop (check, Scheduler::Pipeline::MAIN);
    Scheduler::Loop (check, Scheduler::Pipeline::CLIENT);

    Renderer::OnDeviceRecoveryBegin (Release);

    Command::Add ("probeEncoding", [] () {print_state ();});
    Command::Add ("probeEncodingSelfTest", [] () {Renderer::OnNextBackendFrame (TestReflectionProbeDecode);});
  }
}
