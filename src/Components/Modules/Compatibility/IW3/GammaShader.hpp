#pragma once

#include "Shader.hpp"

namespace Components::IW3
{
  Shader::Result
  MixGammaFog (const unsigned int* program, std::size_t size);

  Shader::Result
  EncodeGammaOutput (const unsigned int* program, std::size_t size);
}
