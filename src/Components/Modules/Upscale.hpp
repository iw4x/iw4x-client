#pragma once

namespace Components
{
  class Upscale : public Component
  {
  public:
    Upscale ();

    static Game::Reader_t
    Reader (Game::Reader_t);
  };
}
