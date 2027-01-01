#pragma once

#include "WorldRecord.hpp"

#include "Components/Modules/Compatibility/Common/World.hpp"

namespace Components::IW5
{
  // Draw an IW5 world the IW5 way, as its compatibility record asks (see
  // Common::World).
  //
  class World : public Component
  {
  public:
    World ();

  private:
    static Common::World::PassRequest
    Pass (const Game::GfxCmdBufState& state, const Game::MaterialPass& pass, unsigned int pass_index);

    static void
    Evaluate (const Game::GfxWorld& world, const std::string& file, const std::string& text);
  };
}
