#include "ReflectionProbeShader.hpp"

namespace Components::IW3
{
  using namespace Common::Shader;

  namespace
  {
    bool
    samples_probe (const unsigned int* program, const Instruction& in, unsigned int probe)
    {
      return (in.opcode == texldl_opcode || in.opcode == tex_opcode || in.opcode == texldd_opcode) &&
             in.length >= 3                                                                     &&
             RegisterType (program[in.offset + 3]) == sampler_register                          &&
             RegisterNumber (program[in.offset + 3]) == probe;
    }

    std::optional<std::string>
    append_decode (std::vector<unsigned int>& out, unsigned int destination, ProbeDecode decode)
    {
      if (RegisterType (destination) != temp_register)
        return "samples the reflection probe into a register that isn't temporary";

      if (WriteMask (destination) != 0xF)
        return "doesn't keep the alpha of the reflection probe sample";

      if ((destination & (saturate_bit | modifier_mask)) != 0)
        return "modifies the reflection probe sample as it writes it";

      unsigned int reg (parameter_bit | (destination & register_bits));
      unsigned int rgb (reg | (0x7u << write_mask_shift));
      unsigned int xyzw (reg | (swizzle_xyzw << swizzle_shift));
      unsigned int wwww (reg | (swizzle_wwww << swizzle_shift));

      out.insert (out.end (), {Op (mul_opcode, 3), rgb, xyzw, wwww});

      if (decode == ProbeDecode::water)
      {
        out.insert (out.end (), {Op (add_opcode, 3), rgb, xyzw, xyzw});
        out.insert (out.end (), {Op (add_opcode, 3), rgb | saturate_bit, xyzw, xyzw});
      }

      return std::nullopt;
    }
  }

  ProbeDecode
  ProbeDecodeFor (std::string_view shader)
  {
    if (!shader.empty () && shader.front () == ',')
      shader.remove_prefix (1);

    return shader.starts_with ("water_") ? ProbeDecode::water : ProbeDecode::lit;
  }

  Result
  DecodeReflectionProbe (const unsigned int* program, std::size_t size, ProbeDecode decode)
  {
    Result r;

    if (!PixelShader30 (program, size))
    {
      r.error = "is not a ps_3_0 program";
      return r;
    }

    std::optional<unsigned int> probe (FindConstant (program, size, "reflectionProbeSampler", sampler_set));

    if (!probe)
      return r;

    Program p;

    if (auto e = Parse (program, size, p))
    {
      r.error = *e;
      return r;
    }

    std::vector<unsigned int> out;
    out.reserve (size + 16);

    std::size_t copied (0);
    std::size_t samples (0);

    for (const Instruction& in: p.instructions)
    {
      if (!samples_probe (program, in, *probe))
        continue;

      std::size_t end (in.offset + 1 + in.length);
      out.insert (out.end (), program + copied, program + end);
      copied = end;

      if (auto e = append_decode (out, program[in.offset + 1], decode))
      {
        r.error = *e;
        return r;
      }

      ++samples;
    }

    if (samples == 0)
    {
      r.error = "declares the reflection probe sampler but never samples it";
      return r;
    }

    out.insert (out.end (), program + copied, program + p.end);
    out.push_back (end_token);

    if (out.size () > 0xFFFF)
    {
      r.error = "would be too long";
      return r;
    }

    r.program = std::move (out);
    return r;
  }
}
