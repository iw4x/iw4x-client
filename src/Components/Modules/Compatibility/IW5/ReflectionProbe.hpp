#pragma once

#include "Components/Modules/Compatibility/Common/Shader.hpp"

namespace Components::IW5
{
  // IW5 selects the reflection probe level as 4.5 - 5 * gloss where IW4
  // uses 6 - 8 * gloss, and it multiplies the probe sample by the float
  // nearest sqrt(2) before IW4's own squaring. The first belongs to the
  // material: every IW5 specular shader does it, whatever the world. The
  // second belongs to the world: IW5's probe images are stored at half
  // the linear intensity, and its water shaders (the same programs as
  // IW4's) decode them without the factor.
  //
  constexpr float iw4_level_scale = -8.0f;
  constexpr float iw4_level_bias = 6.0f;
  constexpr float iw5_level_scale = -5.0f;
  constexpr float iw5_level_bias = 4.5f;
  constexpr unsigned int iw5_probe_scale = 0x3FB504F3; // sqrt(2)

  // The highest constant register the inserted definitions may take. The
  // four above it are the saturation's.
  //
  constexpr unsigned int highest_free_constant = 219;

  // Change IW4's level selection to IW5's in every reflection probe sample.
  // Return no program and no error if the program doesn't sample the probe.
  //
  Common::Shader::Result
  SelectProbeLevel (const unsigned int* program, std::size_t size);

  // Scale every reflection probe sample by sqrt(2) as IW5 does.
  //
  Common::Shader::Result
  DecodeReflectionProbe (const unsigned int* program, std::size_t size);

  // Whether a pixel shader decodes IW5's probes with the scale. IW5's
  // water shaders don't.
  //
  bool
  DecodesWithScale (std::string_view shader);

  void
  TestReflectionProbe (IDirect3DDevice9* device);
}
