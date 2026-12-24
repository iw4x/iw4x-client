#pragma once

#include "WorldRecord.hpp"

namespace Components::IW3
{
  class World : public Component
  {
  public:
    World ();

  private:
    static void
    SetupPass (Game::GfxCmdBufContext context, unsigned int pass);

    static void
    Evaluate ();

    static void
    Release ();
  };
}
