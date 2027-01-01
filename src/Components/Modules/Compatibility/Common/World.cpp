#include "World.hpp"
#include "Record.hpp"

#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/Dedicated.hpp"
#include "Components/Modules/Renderer.hpp"
#include "Components/Modules/Scheduler.hpp"

#include <atomic>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace Components::Common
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

    static_assert (offsetof (Game::GfxWorld, draw) == 0x78);

    struct transform
    {
      unsigned int bit;
      std::string suffix;
      std::string failure;
      World::Transform apply;
    };

    struct game
    {
      std::string prefix;
      std::function<void ()> reset;
      World::Evaluate evaluate;
      World::Pass pass;
    };

    // Filled in by the constructors of the game components, before anything
    // draws.
    //
    std::vector<transform> transforms;
    std::vector<game> games;

    std::atomic<unsigned int> generation {0};
    std::atomic<bool> pending {false};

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
                            "Pixel shader {} is drawn as it is: its variant {} could not be created\n",
                            name, v->name);
        return nullptr;
      }

      return variants.emplace (k, std::move (v)).first->second.get ();
    }

    void
    reset_games ()
    {
      for (const game& g: games)
        g.reset ();
    }
  }

  unsigned int World::
  AddTransform (std::string_view suffix, std::string_view failure, Transform apply)
  {
    unsigned int bit (1u << transforms.size ());
    transforms.push_back ({bit, std::string (suffix), std::string (failure), apply});
    return bit;
  }

  void World::
  AddGame (std::string_view prefix, std::function<void ()> reset, Evaluate evaluate, Pass pass)
  {
    games.push_back ({std::string (prefix), std::move (reset), std::move (evaluate), std::move (pass)});
  }

  const Game::GfxWorld* World::
  Current ()
  {
    const Game::GfxWorldDraw* d (*reinterpret_cast<Game::GfxWorldDraw* const*> (renderer_draw));

    if (d == nullptr)
      return nullptr;

    return reinterpret_cast<const Game::GfxWorld*> (reinterpret_cast<const char*> (d) - offsetof (Game::GfxWorld, draw));
  }

  unsigned int World::
  Generation ()
  {
    return generation;
  }

  void World::
  PrintVariants ()
  {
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

    released_generation = generation;
  }

  void World::
  SetupPass (Game::GfxCmdBufContext context, unsigned int pass_index)
  {
    auto original (Utils::Hook::Call<void (Game::GfxCmdBufContext, unsigned int)> (setup_pass));

    if (released_generation != generation)
      Release ();

    Game::GfxCmdBufState* s (context.state);
    const Game::MaterialPass& pass (s->technique->passArray[pass_index]);

    unsigned int requested (0);
    void (*after[4]) (Game::GfxCmdBufState&, unsigned int) {};
    std::size_t afters (0);

    for (const game& g: games)
    {
      PassRequest r (g.pass (*s, pass, pass_index));
      requested |= r.transforms;

      if (r.after != nullptr && afters != std::size (after))
        after[afters++] = r.after;
    }

    auto finish ([&] (unsigned int applied)
    {
      for (std::size_t i (0); i != afters; ++i)
        after[i] (*s, applied);
    });

    variant* v (requested != 0 && pass.pixelShader != nullptr ? find_variant (pass.pixelShader, requested) : nullptr);

    if (v == nullptr)
    {
      original (context, pass_index);
      finish (0);
      return;
    }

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

    finish (v->transforms);
  }

  void World::
  Reevaluate ()
  {
    const Game::GfxWorld* current (Current ());

    if (current != evaluated_world)
    {
      evaluated_world = current;
      ++generation;
    }

    reset_games ();

    if (current == nullptr || current->name == nullptr)
      return;

    std::string w (current->name);
    const game* found (nullptr);
    std::string file;
    std::string text;

    for (const game& g: games)
    {
      std::string f (std::format ("{}{}", g.prefix, w));
      std::optional<std::string> t (FindRawFile (f));

      if (!t)
        continue;

      if (found != nullptr)
      {
        Game::Com_Error (Game::ERR_DROP, "World %s can't be drawn: it has both the compatibility records %s and %s",
                         w.c_str (), file.c_str (), f.c_str ());
        return;
      }

      found = &g;
      file = std::move (f);
      text = std::move (*t);
    }

    if (found != nullptr)
      found->evaluate (*current, file, text);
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
      if (type == Game::ASSET_TYPE_RAWFILE && added.rawfile != nullptr && added.rawfile->name != nullptr)
      {
        std::string_view n (added.rawfile->name);

        for (const game& g: games)
        {
          if (n.starts_with (g.prefix))
          {
            pending = true;
            return;
          }
        }

        return;
      }

      if (type == Game::ASSET_TYPE_GFXWORLD)
      {
        reset_games ();
        ++generation;
        pending = true;
      }
    });

    auto check ([] ()
    {
      if (pending.exchange (false) || Current () != evaluated_world)
        Reevaluate ();
    });

    Scheduler::Loop (check, Scheduler::Pipeline::MAIN);
    Scheduler::Loop (check, Scheduler::Pipeline::CLIENT);

    Renderer::OnDeviceRecoveryBegin (Release);
  }
}
