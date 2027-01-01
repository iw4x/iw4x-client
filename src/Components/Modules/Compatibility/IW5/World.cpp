#include "World.hpp"
#include "ReflectionProbe.hpp"

#include "Components/Modules/Dedicated.hpp"

#include <atomic>

namespace Components::IW5
{
  namespace
  {
    unsigned int transform_probe;

    struct world_state
    {
      std::atomic<const Game::GfxWorld*> world {nullptr};
      std::atomic<bool> probes {false};
    };

    world_state state;

    void
    reset_state ()
    {
      state.probes = false;
      state.world = nullptr;
    }
  }

  std::optional<std::string> WorldRecord::
  Parse (std::string_view text, WorldRecord& record)
  {
    std::vector<Common::RecordLine> lines;

    if (auto e = Common::ReadRecord (text, header, {"gameplay", "renderer"}, lines))
      return e;

    WorldRecord r;

    for (const Common::RecordLine& l: lines)
    {
      if (l.Names ("renderer", "iw5_reflection_probes"))
      {
        if (auto e = l.Set (r.reflection_probes))
          return e;
      }
      else
        Common::KeepUnsupported (l, r.unsupported_gameplay, r.unsupported_renderer);
    }

    record = std::move (r);
    return std::nullopt;
  }

  Common::World::PassRequest World::
  Pass (const Game::GfxCmdBufState&, const Game::MaterialPass& pass, unsigned int)
  {
    const Game::GfxWorld* w (Common::World::Current ());

    if (!state.probes || w == nullptr || w != state.world || pass.pixelShader == nullptr)
      return {};

    // IW5's water shaders decode its probes without the scale, so on an IW5
    // world water draws with its own shader, as in IW5.
    //
    if ((pass.customSamplerFlags & Common::World::custom_sampler_reflection_probe) != 0 &&
        DecodesWithScale (pass.pixelShader->name != nullptr ? pass.pixelShader->name : ""))
      return {transform_probe, nullptr};

    return {};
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

    if (record.reflection_probes)
    {
      state.world = &world;
      state.probes = true;
      Logger::Print ("World {} has IW5 reflection probes; they are decoded the IW5 way\n", w);
    }
  }

  World::
  World ()
  {
    if (Dedicated::IsEnabled ())
      return;

    transform_probe = Common::World::AddTransform (
      "_iw5probe",
      "decode the world's IW5 reflection probes and draws them the IW4 way",
      [] (const std::vector<unsigned int>& p, const char*)
      {
        return DecodeReflectionProbe (p.data (), p.size ());
      });

    Common::World::AddGame (WorldRecord::prefix, reset_state, Evaluate, Pass);
  }
}
