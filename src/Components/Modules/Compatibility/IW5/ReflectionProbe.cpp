#include "ReflectionProbe.hpp"

#include <bit>
#include <map>
#include <set>

namespace Components::IW5
{
  using namespace Common::Shader;

  namespace
  {
    constexpr unsigned int type_bits = 0x70001800;
    constexpr unsigned int result_mask = 0x00F00000;
    constexpr unsigned int partial_precision = 0x00200000;
    constexpr unsigned int write_w = 0x8;
    constexpr unsigned int write_xyz = 0x7;

    struct program_info
    {
      Program program;
      std::set<unsigned int> constants;
      std::map<unsigned int, std::array<unsigned int, 4>> definitions;
      std::optional<unsigned int> probe;
    };

    bool
    declaration (unsigned int opcode)
    {
      return opcode == dcl_opcode || opcode == def_opcode || opcode == defi_opcode || opcode == defb_opcode;
    }

    unsigned int
    reg (unsigned int token)
    {
      return token & (type_bits | register_number_mask);
    }

    std::optional<std::string>
    read (const unsigned int* program, std::size_t size, program_info& r)
    {
      if (!PixelShader30 (program, size))
        return "is not a ps_3_0 program";

      std::optional<std::vector<Constant>> constants (Constants (program, size));

      if (!constants)
        return "has a constant table we can't read";

      for (const Constant& c: *constants)
      {
        if (c.set == sampler_set && c.name == "reflectionProbeSampler")
          r.probe = c.index;

        if (c.set == float4_set)
          for (unsigned int k (0); k != std::max (c.count, 1u); ++k)
            r.constants.insert (c.index + k);
      }

      if (auto e = Parse (program, size, r.program))
        return e;

      for (const Instruction& in: r.program.instructions)
      {
        if (in.opcode == def_opcode && in.length == 5)
          r.definitions[RegisterNumber (program[in.offset + 1])] = {program[in.offset + 2],
                                                                     program[in.offset + 3],
                                                                     program[in.offset + 4],
                                                                     program[in.offset + 5]};

        for (std::size_t k (1); k <= in.length; ++k)
        {
          if (in.opcode == def_opcode && k > 1)
            break;

          if (in.opcode == dcl_opcode && k == 1)
            continue;

          unsigned int t (program[in.offset + k]);

          if (RegisterType (t) == const_register)
          {
            if ((t & relative_bit) != 0)
              return "addresses constants relatively";

            r.constants.insert (RegisterNumber (t));
          }
        }
      }

      return std::nullopt;
    }

    std::optional<unsigned int>
    free_constant (const program_info& p)
    {
      for (unsigned int r (highest_free_constant + 1); r-- != 0;)
        if (p.constants.count (r) == 0)
          return r;

      return std::nullopt;
    }

    bool
    samples_probe (const unsigned int* program, const Instruction& in, unsigned int probe)
    {
      return (in.opcode == texldl_opcode || in.opcode == tex_opcode || in.opcode == texldd_opcode) &&
             in.length >= 3 &&
             reg (program[in.offset + 3]) == reg (parameter_bit | 0x20000800 | probe);
    }

    // The value a replicated constant source reads, with its negation.
    //
    std::optional<float>
    literal (const program_info& p, unsigned int token)
    {
      unsigned int m (token & modifier_mask);
      unsigned int s (Swizzle (token));
      unsigned int c (s & 3);

      if (RegisterType (token) != const_register || (token & relative_bit) != 0 ||
          (m != 0 && m != negate_modifier) || s != c * 0x55)
        return std::nullopt;

      auto i (p.definitions.find (RegisterNumber (token)));

      if (i == p.definitions.end ())
        return std::nullopt;

      float v (std::bit_cast<float> (i->second[c]));
      return m == negate_modifier ? -v : v;
    }

    std::vector<unsigned int>
    with_definition (std::vector<unsigned int> program, const program_info& p, unsigned int r, const std::array<unsigned int, 4>& v)
    {
      const unsigned int d[] {Op (def_opcode, 5), parameter_bit | 0x20000000 | r | 0x000F0000, v[0], v[1], v[2], v[3]};
      program.insert (program.begin () + static_cast<std::ptrdiff_t> (p.program.first), std::begin (d), std::end (d));
      return program;
    }
  }

  Result
  SelectProbeLevel (const unsigned int* program, std::size_t size)
  {
    Result r;
    program_info p;

    if (auto e = read (program, size, p))
    {
      r.error = *e;
      return r;
    }

    if (!p.probe)
      return r;

    const auto& ops (p.program.instructions);
    std::set<std::size_t> levels;

    for (std::size_t i (0); i != ops.size (); ++i)
    {
      if (!samples_probe (program, ops[i], *p.probe))
        continue;

      if (ops[i].opcode != texldl_opcode)
      {
        r.error = "samples the reflection probe without an explicit level";
        return r;
      }

      unsigned int coordinate (program[ops[i].offset + 2]);

      if (RegisterType (coordinate) != temp_register || (coordinate & (modifier_mask | relative_bit)) != 0 ||
          ((coordinate >> 22) & 3) != 3)
      {
        r.error = "doesn't take the reflection probe level from the w of a temporary register";
        return r;
      }

      // The level is the w that the last instruction writing it computed.
      //
      std::optional<std::size_t> writer;

      for (std::size_t j (i); j-- != 0;)
      {
        if (declaration (ops[j].opcode) || ops[j].length == 0)
          continue;

        unsigned int d (program[ops[j].offset + 1]);

        if (reg (d) == reg (coordinate) && (WriteMask (d) & write_w) != 0)
        {
          writer = j;
          break;
        }
      }

      if (!writer)
      {
        r.error = "samples the reflection probe at a level it never computes";
        return r;
      }

      const Instruction& mad (ops[*writer]);
      unsigned int d (program[mad.offset + 1]);

      if (mad.opcode != mad_opcode || mad.length != 4 || WriteMask (d) != write_w || (d & result_mask & ~partial_precision) != 0)
      {
        r.error = "doesn't compute the reflection probe level with a single mad into w";
        return r;
      }

      std::optional<float> scale (literal (p, program[mad.offset + 3]));
      std::optional<float> bias (literal (p, program[mad.offset + 4]));

      if (!scale || !bias ||
          std::bit_cast<unsigned int> (*scale) != std::bit_cast<unsigned int> (iw4_level_scale) ||
          std::bit_cast<unsigned int> (*bias) != std::bit_cast<unsigned int> (iw4_level_bias))
      {
        r.error = "doesn't compute the reflection probe level as IW4's 6 - 8 * gloss";
        return r;
      }

      levels.insert (mad.offset);
    }

    if (levels.empty ())
    {
      r.error = "declares the reflection probe sampler but never samples it";
      return r;
    }

    std::optional<unsigned int> c (free_constant (p));

    if (!c)
    {
      r.error = "uses every constant register";
      return r;
    }

    std::vector<unsigned int> out (program, program + size);

    for (std::size_t o: levels)
    {
      out[o + 3] = parameter_bit | 0x20000000 | *c;
      out[o + 4] = parameter_bit | 0x20000000 | *c | (0x55u << swizzle_shift);
    }

    r.program = with_definition (std::move (out), p, *c,
                                 {std::bit_cast<unsigned int> (iw5_level_scale), std::bit_cast<unsigned int> (iw5_level_bias), 0, 0});
    return r;
  }

  Result
  DecodeReflectionProbe (const unsigned int* program, std::size_t size)
  {
    Result r;
    program_info p;

    if (auto e = read (program, size, p))
    {
      r.error = *e;
      return r;
    }

    if (!p.probe)
      return r;

    std::optional<unsigned int> c (free_constant (p));

    if (!c)
    {
      r.error = "uses every constant register";
      return r;
    }

    std::vector<unsigned int> out;
    out.reserve (size + 16);

    std::size_t copied (0);
    std::size_t samples (0);

    for (const Instruction& in: p.program.instructions)
    {
      if (!samples_probe (program, in, *p.probe))
        continue;

      unsigned int d (program[in.offset + 1]);

      if (RegisterType (d) != temp_register)
      {
        r.error = "samples the reflection probe into a register that isn't temporary";
        return r;
      }

      if ((WriteMask (d) & write_xyz) != write_xyz)
      {
        r.error = "doesn't keep the colour of the reflection probe sample";
        return r;
      }

      if ((d & result_mask & ~partial_precision) != 0 || (d & modifier_mask) != 0)
      {
        r.error = "modifies the reflection probe sample as it writes it";
        return r;
      }

      std::size_t end (in.offset + 1 + in.length);
      out.insert (out.end (), program + copied, program + end);
      copied = end;

      unsigned int sample (parameter_bit | reg (d));

      out.insert (out.end (),
                  {Op (mul_opcode, 3),
                   sample | (d & partial_precision) | (write_xyz << write_mask_shift),
                   sample | (swizzle_xyzw << swizzle_shift),
                   parameter_bit | 0x20000000 | *c});

      ++samples;
    }

    if (samples == 0)
    {
      r.error = "declares the reflection probe sampler but never samples it";
      return r;
    }

    out.insert (out.end (), program + copied, program + size);

    if (out.size () > 0xFFFF)
    {
      r.error = "would be too long";
      return r;
    }

    r.program = with_definition (std::move (out), p, *c, {iw5_probe_scale, 0, 0, 0});
    return r;
  }

  bool
  DecodesWithScale (std::string_view shader)
  {
    if (!shader.empty () && shader.front () == ',')
      shader.remove_prefix (1);

    return !shader.starts_with ("water_");
  }
}
