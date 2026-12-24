#pragma once

namespace Components::IW3
{
  class DroppedAmmo : public Component
  {
  public:
    DroppedAmmo ();

  private:
    static int
    Drop (char* item, int weapon);
  };
}
