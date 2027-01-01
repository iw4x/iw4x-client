#pragma once

#include "Components/Modules/Compatibility/Common/Shader.hpp"

namespace Components::IW3
{
  enum class ProbeDecode
  {
    lit,
    water
  };

  ProbeDecode
  ProbeDecodeFor (std::string_view shader);

  Common::Shader::Result
  DecodeReflectionProbe (const unsigned int* program, std::size_t size, ProbeDecode decode);

  void
  TestReflectionProbeDecode (IDirect3DDevice9* device);
}
