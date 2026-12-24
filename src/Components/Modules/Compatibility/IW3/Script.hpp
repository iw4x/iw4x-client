#pragma once

#include "ScriptRecord.hpp"

namespace Components::IW3
{
  class Script : public Component
  {
  public:
    Script ();

  private:
    static void
    LoadLevelScript (const char* script);
  };
}
