#pragma once

#include "Components/Modules/Compatibility/Common/Shader.hpp"

namespace Components::IW3
{
  Common::Shader::Result
  MixGammaFog (const unsigned int* program, std::size_t size);

  Common::Shader::Result
  EncodeGammaOutput (const unsigned int* program, std::size_t size);
}
