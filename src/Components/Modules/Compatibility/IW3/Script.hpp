#pragma once

#include "ScriptRecord.hpp"

namespace Components::IW3
{
  class Script : public Component
  {
  public:
    Script ();

    static std::optional<std::string_view>
    Source (std::string_view path);

  private:
    static void
    LoadLevelScript (const char* script);
  };
}
