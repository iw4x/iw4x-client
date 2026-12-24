#pragma once

namespace Components::IW3
{
  class MaterialSort : public Component
  {
  public:
    MaterialSort ();

  private:
    static bool
    Less (unsigned int a, unsigned int b);
  };
}
