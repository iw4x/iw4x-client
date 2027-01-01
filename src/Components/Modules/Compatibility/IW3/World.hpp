#pragma once

#include "WorldRecord.hpp"

#include "Components/Modules/Compatibility/Common/World.hpp"

namespace Components::IW3
{
  // Draw an IW3 world the IW3 way, as its compatibility record asks (see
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
