#include "GammaShader.hpp"

#include <algorithm>
#include <bit>

namespace Components::IW3
{
  using namespace Common::Shader;

  namespace
  {
    constexpr unsigned int texcoord_usage = 5;

    constexpr unsigned int temp_limit = 32;
    constexpr unsigned int const_limit = 224;

    unsigned int
    type_bits (unsigned int type)
    {
      return ((type & 0x7) << 28) | (((type >> 3) & 0x3) << 11);
    }

    unsigned int
    destination (unsigned int type, unsigned int n, unsigned int mask)
    {
      return parameter_bit | type_bits (type) | n | (mask << write_mask_shift);
    }

    unsigned int
    source (unsigned int type,
            unsigned int n,
            unsigned int swizzle,
            bool negate = false)
    {
      return parameter_bit | type_bits (type) | n | (swizzle << swizzle_shift) |
             (negate ? negate_modifier : 0);
    }

    constexpr unsigned int
    replicate (unsigned int c)
    {
      return c * 0x55;
    }

    bool
    declaration (unsigned int opcode)
    {
      return opcode == dcl_opcode ||
             opcode == def_opcode ||
             opcode == defi_opcode ||
             opcode == defb_opcode;
    }

    unsigned int
    writes (const unsigned int* program,
            const Instruction& in,
            unsigned int type,
            unsigned int n)
    {
      if (in.length == 0 || declaration (in.opcode))
        return 0;

      unsigned int t (program[in.offset + 1]);

      return RegisterType (t) == type && RegisterNumber (t) == n ? WriteMask (t) : 0;
    }

    std::optional<unsigned int>
    constant_end (const unsigned int* program, const Program& p)
    {
      std::optional<std::vector<Constant>> cs (Constants (program, p.end));

      if (!cs)
        return std::nullopt;

      unsigned int r (0);

      for (const Constant& c: *cs)
      {
        if (c.set == float4_set)
          r = std::max (r, c.index + c.count);
      }

      for (const auto& in: p.instructions)
      {
        if (in.opcode == dcl_opcode ||
            in.opcode == defi_opcode ||
            in.opcode == defb_opcode)
          continue;

        std::size_t n (in.opcode == def_opcode ? 1 : in.length);

        for (std::size_t k (0); k != n; ++k)
        {
          unsigned int t (program[in.offset + 1 + k]);

          if (RegisterType (t) == const_register)
            r = std::max (r, RegisterNumber (t) + 1);
        }
      }

      return r;
    }

    unsigned int
    temporary_end (const unsigned int* program, const Program& p)
    {
      unsigned int r (0);

      for (const auto& in: p.instructions)
      {
        if (declaration (in.opcode))
          continue;

        for (std::size_t k (0); k != in.length; ++k)
        {
          unsigned int t (program[in.offset + 1 + k]);

          if (RegisterType (t) == temp_register)
            r = std::max (r, RegisterNumber (t) + 1);
        }
      }

      return r;
    }

    struct register_set
    {
      unsigned int t[6];
      unsigned int ca, cb, cc;
    };

    std::optional<std::string>
    allocate (const unsigned int* program, const Program& p, register_set& r)
    {
      unsigned int tn (temporary_end (program, p));
      auto cn (constant_end (program, p));

      if (!cn)
        return "has a malformed constant table";

      if (tn + 6 > temp_limit || *cn + 3 > const_limit)
        return "has no registers left for the IW3 calculation";

      for (unsigned int k (0); k != 6; ++k)
      {
        r.t[k] = tn + k;
      }

      r.ca = *cn;
      r.cb = *cn + 1;
      r.cc = *cn + 2;

      return std::nullopt;
    }

    std::vector<unsigned int>
    definitions (const register_set& r)
    {
      auto f32 = [] (float f) {return std::bit_cast<unsigned int> (f);};

      return {
        Op (def_opcode, 5), destination (const_register, r.ca, 0xF),
        f32 (1.0f / 2.4f), f32 (1.055f), f32 (-0.055f), f32 (12.92f),
        Op (def_opcode, 5), destination (const_register, r.cb, 0xF),
        f32 (0.0031308f), f32 (1.0f / 1.055f), f32 (0.055f / 1.055f),
        f32 (2.4f),
        Op (def_opcode, 5), destination (const_register, r.cc, 0xF),
        f32 (1.0f / 12.92f), f32 (0.04045f), f32 (0.0f), f32 (1.0f / 65536.0f)
      };
    }

    unsigned int
    rgb (unsigned int n)
    {
      return destination (temp_register, n, 0x7);
    }

    unsigned int
    all (unsigned int n)
    {
      return source (temp_register, n, swizzle_xyzw);
    }

    void
    encode_srgb (std::vector<unsigned int>& s,
                 const register_set& r,
                 unsigned int x,
                 unsigned int u,
                 unsigned int v,
                 unsigned int w)
    {
      s.insert (s.end (), {Op (max_opcode, 3), rgb (x), all (x),
                           source (const_register, r.cc, replicate (2))});

      for (unsigned int c (0); c != 3; ++c)
      {
        s.insert (s.end (), {Op (pow_opcode, 3),
                             destination (temp_register, u, 1u << c),
                             source (temp_register, x, replicate (c)),
                             source (const_register, r.ca, replicate (0))});
      }

      s.insert (s.end (), {Op (mad_opcode, 4), rgb (u), all (u),
                           source (const_register, r.ca, replicate (1)),
                           source (const_register, r.ca, replicate (2))});

      s.insert (s.end (), {Op (mul_opcode, 3), rgb (v), all (x),
                           source (const_register, r.ca, replicate (3))});

      s.insert (s.end (), {Op (add_opcode, 3), rgb (w), all (x),
                           source (const_register, r.cb, replicate (0), true)});

      s.insert (s.end (), {Op (cmp_opcode, 4), rgb (x), all (w), all (u),
                           all (v)});
    }

    void
    decode_srgb (std::vector<unsigned int>& s,
                 const register_set& r,
                 unsigned int x,
                 unsigned int target,
                 unsigned int swizzle,
                 unsigned int u,
                 unsigned int v,
                 unsigned int w)
    {
      s.insert (s.end (), {Op (max_opcode, 3), rgb (x), all (x),
                           source (const_register, r.cc, replicate (2))});

      s.insert (s.end (), {Op (mad_opcode, 4), rgb (u), all (x),
                           source (const_register, r.cb, replicate (1)),
                           source (const_register, r.cb, replicate (2))});

      for (unsigned int c (0); c != 3; ++c)
      {
        s.insert (s.end (), {Op (pow_opcode, 3),
                             destination (temp_register, v, 1u << c),
                             source (temp_register, u, replicate (c)),
                             source (const_register, r.cb, replicate (3))});
      }

      s.insert (s.end (), {Op (mul_opcode, 3), rgb (u), all (x),
                           source (const_register, r.cc, replicate (0))});

      s.insert (s.end (), {Op (add_opcode, 3), rgb (w), all (x),
                           source (const_register, r.cc, replicate (1), true)});

      s.insert (s.end (), {Op (cmp_opcode, 4), target,
                           source (temp_register, w, swizzle),
                           source (temp_register, v, swizzle),
                           source (temp_register, u, swizzle)});
    }

    bool
    fog_mix (const unsigned int* program, const Instruction& in)
    {
      if ((in.opcode != mad_opcode && in.opcode != lrp_opcode) ||
          in.length != 4)
        return false;

      unsigned int t (program[in.offset + 2]);
      unsigned int s ((t >> swizzle_shift) & 0xFF);

      return RegisterType (t) == input_register &&
             s % 0x55 == 0 &&
             (t & modifier_mask) == 0 &&
             (t & relative_bit) == 0;
    }

    unsigned int
    reads (unsigned int token)
    {
      unsigned int s ((token >> swizzle_shift) & 0xFF), r (0);

      for (unsigned int c (0); c != 4; ++c)
      {
        r |= 1u << ((s >> (2 * c)) & 0x3);
      }

      return r;
    }

    std::vector<unsigned int>
    components (unsigned int mask)
    {
      std::vector<unsigned int> r;

      for (unsigned int c (0); c != 4; ++c)
      {
        if ((mask & (1u << c)) != 0)
          r.push_back (c);
      }

      return r;
    }

    unsigned int
    gather (unsigned int token, const std::vector<unsigned int>& to)
    {
      unsigned int s ((token >> swizzle_shift) & 0xFF), r (0);

      for (unsigned int k (0); k != 4; ++k)
      {
        r |= ((s >> (2 * to[k < 3 ? k : 2])) & 0x3) << (2 * k);
      }

      return (token & ~(0xFFu << swizzle_shift)) | (r << swizzle_shift);
    }

    unsigned int
    scatter (const std::vector<unsigned int>& to)
    {
      unsigned int r (0);

      for (unsigned int k (0); k != 3; ++k)
      {
        r |= k << (2 * to[k]);
      }

      return r;
    }

    struct alpha_source
    {
      unsigned int token;
      std::size_t write;
    };

    std::optional<alpha_source>
    find_alpha (const unsigned int* program, const Program& p)
    {
      const auto& ins (p.instructions);

      for (std::size_t k (ins.size ()); k != 0; --k)
      {
        const Instruction& in (ins[k - 1]);

        if ((writes (program, in, color_out_register, 0) & 0x8) == 0)
          continue;

        if (in.opcode != mov_opcode)
          return std::nullopt;

        unsigned int t (program[in.offset + 2]);
        unsigned int type (RegisterType (t));

        if ((type != temp_register && type != input_register) ||
            (t & relative_bit) != 0 ||
            (t & modifier_mask) != 0)
          return std::nullopt;

        unsigned int c ((t >> (swizzle_shift + 6)) & 0x3);

        return alpha_source {(t & ~(0xFFu << swizzle_shift)) |
                             (replicate (c) << swizzle_shift),
                             k - 1};
      }

      return std::nullopt;
    }

    bool
    is_alpha (const unsigned int* program,
              const Program& p,
              const alpha_source& a,
              unsigned int token,
              std::size_t k)
    {
      unsigned int s ((token >> swizzle_shift) & 0xFF);
      unsigned int as ((a.token >> swizzle_shift) & 0xFF);

      if (RegisterType (token) != RegisterType (a.token) ||
          RegisterNumber (token) != RegisterNumber (a.token) ||
          s != as ||
          (token & relative_bit) != 0 ||
          (token & modifier_mask) != 0)
        return false;

      if (RegisterType (token) != temp_register)
        return true;

      unsigned int c (1u << (as & 0x3));
      std::size_t b (k < a.write ? k : a.write + 1);
      std::size_t e (k < a.write ? a.write : k);

      for (std::size_t i (b); i < e; ++i)
      {
        if ((writes (program, p.instructions[i], temp_register, RegisterNumber (token)) &
             c) != 0)
          return false;
      }

      return true;
    }

    bool
    premultiplied_by (const unsigned int* program,
                      const Program& p,
                      const alpha_source& a,
                      std::size_t k,
                      unsigned int depth);

    bool
    premultiplied_source (const unsigned int* program,
                          const Program& p,
                          const alpha_source& a,
                          unsigned int token,
                          unsigned int mask,
                          std::size_t k,
                          unsigned int depth)
    {
      if (RegisterType (token) != temp_register || (token & relative_bit) != 0)
        return false;

      unsigned int n (RegisterNumber (token)), m (0);

      for (unsigned int c (0); c != 4; ++c)
      {
        if ((mask & (1u << c)) != 0)
          m |= 1u << ((token >> (swizzle_shift + 2 * c)) & 0x3);
      }

      for (unsigned int c (0); c != 4; ++c)
      {
        if ((m & (1u << c)) == 0)
          continue;

        std::size_t j (k);
        for (; j != 0; --j)
        {
          if ((writes (program, p.instructions[j - 1], temp_register, n) &
               (1u << c)) != 0)
            break;
        }

        if (j == 0 || !premultiplied_by (program, p, a, j - 1, depth + 1))
          return false;
      }

      return true;
    }

    bool
    premultiplied_by (const unsigned int* program,
                      const Program& p,
                      const alpha_source& a,
                      std::size_t k,
                      unsigned int depth)
    {
      if (depth == 16)
        return false;

      const Instruction& in (p.instructions[k]);

      auto operand = [program, &in] (std::size_t i)
      {
        return program[in.offset + 1 + i];
      };

      auto pm = [program, &p, &a, &in, k, depth] (unsigned int t)
      {
        return premultiplied_source (program,
                                     p,
                                     a,
                                     t,
                                     WriteMask (program[in.offset + 1]),
                                     k,
                                     depth);
      };

      if (fog_mix (program, in))
        return pm (operand (3));

      switch (in.opcode)
      {
        case mov_opcode:
          return in.length == 2 && pm (operand (1));

        case mul_opcode:
        {
          if (in.length != 3)
            return false;

          return is_alpha (program, p, a, operand (1), k) ||
                 is_alpha (program, p, a, operand (2), k) ||
                 pm (operand (1)) ||
                 pm (operand (2));
        }

        case cmp_opcode:
        {
          if (in.length != 4)
            return false;

          unsigned int c (operand (1) & ~modifier_mask);

          if (is_alpha (program, p, a, c, k))
            return pm (operand (3));

          bool r (false);
          for (std::size_t i (2); i != 4; ++i)
          {
            if (RegisterType (operand (i)) == const_register)
              continue;

            if (!pm (operand (i)))
              return false;

            r = true;
          }

          return r;
        }
      }

      return false;
    }

    bool
    texcoord_input (const unsigned int* program,
                    const Program& p,
                    unsigned int token)
    {
      for (const auto& in: p.instructions)
      {
        if (in.opcode != dcl_opcode || in.length != 2)
          continue;

        unsigned int usage (program[in.offset + 1]);
        unsigned int reg (program[in.offset + 2]);

        if (RegisterType (reg) == input_register &&
            RegisterNumber (reg) == RegisterNumber (token))
          return (usage & 0x1F) == texcoord_usage;
      }

      return false;
    }

    // Return the fog factor operand if the instruction scales a colour by
    // the fog factor interpolated from the vertex shader, that is, has the
    // form mul D, X, vN.w (in either order).
    //
    std::optional<unsigned int>
    fog_scale (const unsigned int* program,
               const Program& p,
               const Instruction& in)
    {
      if (in.opcode != mul_opcode || in.length != 3)
        return std::nullopt;

      for (std::size_t i (2); i != 4; ++i)
      {
        unsigned int t (program[in.offset + i]);
        unsigned int s ((t >> swizzle_shift) & 0xFF);

        if (RegisterType (t) == input_register &&
            s % 0x55 == 0 &&
            (t & modifier_mask) == 0 &&
            (t & relative_bit) == 0 &&
            texcoord_input (program, p, t))
          return t;
      }

      return std::nullopt;
    }

    // The fog pass of a multiply material adds the fog its first pass
    // multiplied away:
    //
    //   mad  W.xyz, C, -A, A     // W = 1 - M, M = lerp (1, C, A)
    //   mul  T.xyz, W, vN.w      // T = f * W
    //   mul  oC0.xyz, F, T       // f * F * (1 - M)
    //
    // Which on top of the first pass gives D * M + f * F * (1 - M), that
    // is, the surface behind multiplied by M with the fog mixed in as the
    // first pass left it. IW3 computes the same in gamma space, and the
    // first pass of such a material (which is blended the IW3 way) already
    // multiplies by the encoded M. So we redo the fog term in gamma space
    // with the same encoded M, and decode the result.
    //
    // Note that W is gone by the time the colour is written so we recover
    // it from T, guarding against a zero factor (in which case there is no
    // fog to add anyway).
    //
    Result
    add_gamma_fog (const unsigned int* program,
                   std::size_t size,
                   const Program& p,
                   std::size_t out,
                   unsigned int scaled,
                   unsigned int fog,
                   unsigned int factor)
    {
      Result r;

      const Instruction& o (p.instructions[out]);
      unsigned int target (program[o.offset + 1]);
      std::vector<unsigned int> to (components (WriteMask (target)));

      if (to.size () != 3)
      {
        r.error = "adds the fog to other than three components";
        return r;
      }

      if ((target & modifier_mask) != 0 || (fog & relative_bit) != 0)
      {
        r.error = "adds the fog with a shift or relative addressing";
        return r;
      }

      register_set g;
      if (auto e = allocate (program, p, g))
      {
        r.error = *e;
        return r;
      }

      unsigned int gs (g.t[0]), gf (g.t[1]), u (g.t[2]), v (g.t[3]), w (g.t[4]);
      unsigned int al (g.t[5]);

      auto one_minus = [&g] (std::vector<unsigned int>& s, unsigned int x)
      {
        s.insert (s.end (), {Op (add_opcode, 3), rgb (x),
                             source (temp_register, x, swizzle_xyzw, true),
                             source (const_register, g.ca, replicate (1))});
        s.insert (s.end (), {Op (add_opcode, 3), rgb (x), all (x),
                             source (const_register, g.ca, replicate (2))});
      };

      std::vector<unsigned int> seq;

      seq.insert (seq.end (), {Op (max_opcode, 3),
                               destination (temp_register, al, 0x1),
                               factor,
                               source (const_register, g.cc, replicate (3))});
      seq.insert (seq.end (), {Op (rcp_opcode, 2),
                               destination (temp_register, al, 0x1),
                               source (temp_register, al, replicate (0))});
      seq.insert (seq.end (), {Op (mul_opcode, 3), rgb (gs),
                               gather (scaled, to),
                               source (temp_register, al, replicate (0))});

      one_minus (seq, gs);
      encode_srgb (seq, g, gs, u, v, w);
      one_minus (seq, gs);

      seq.insert (seq.end (), {Op (mul_opcode, 3), rgb (gs), all (gs), factor});
      seq.insert (seq.end (), {Op (mov_opcode, 2), rgb (gf), gather (fog, to)});

      encode_srgb (seq, g, gf, u, v, w);

      seq.insert (seq.end (), {Op (mul_opcode, 3), rgb (gs), all (gs), all (gf)});

      decode_srgb (seq, g, gs, target, scatter (to), u, v, w);

      std::vector<unsigned int> defs (definitions (g));
      std::vector<unsigned int> q;
      q.reserve (size + defs.size () + seq.size ());

      q.insert (q.end (), program, program + p.first);
      q.insert (q.end (), defs.begin (), defs.end ());
      q.insert (q.end (), program + p.first, program + o.offset);
      q.insert (q.end (), seq.begin (), seq.end ());
      q.insert (q.end (), program + o.offset + 1 + o.length, program + p.end);
      q.push_back (end_token);

      if (q.size () > 0xFFFF)
      {
        r.error = "would be too long";
        return r;
      }

      r.program = std::move (q);
      return r;
    }
  }

  Result
  MixGammaFog (const unsigned int* program, std::size_t size)
  {
    Result r;

    if (!FindConstant (program, size, "fogColorLinear", 2))
      return r;

    Program p;
    if (auto e = Parse (program, size, p))
    {
      r.error = *e;
      return r;
    }

    const auto& ins (p.instructions);

    std::size_t out (ins.size ());
    for (std::size_t k (ins.size ()); k != 0; --k)
    {
      if ((writes (program, ins[k - 1], color_out_register, 0) & 0x7) != 0)
      {
        out = k - 1;
        break;
      }
    }

    if (out == ins.size ())
    {
      r.error = "doesn't write its colour";
      return r;
    }

    std::size_t mix (ins.size ());

    if (fog_mix (program, ins[out]))
      mix = out;
    else
    {
      const Instruction& o (ins[out]);

      for (std::size_t s (1); s < o.length && mix == ins.size (); ++s)
      {
        unsigned int t (program[o.offset + 1 + s]);

        if (RegisterType (t) != temp_register)
          continue;

        for (std::size_t k (out); k != 0; --k)
        {
          unsigned int m (writes (program, ins[k - 1], temp_register, RegisterNumber (t)));

          if ((m & reads (t)) == 0)
            continue;

          if (fog_mix (program, ins[k - 1]))
            mix = k - 1;

          break;
        }
      }
    }

    if (mix == ins.size ())
    {
      const Instruction& o (ins[out]);

      if (o.opcode == mul_opcode && o.length == 3)
      {
        for (std::size_t s (2); s != 4; ++s)
        {
          unsigned int t (program[o.offset + s]);

          if (RegisterType (t) != temp_register ||
              (t & modifier_mask) != 0 ||
              (t & relative_bit) != 0)
            continue;

          unsigned int used (0);

          for (unsigned int c: components (WriteMask (program[o.offset + 1])))
            used |= 1u << ((t >> (swizzle_shift + 2 * c)) & 0x3);

          for (std::size_t k (out); k != 0; --k)
          {
            unsigned int m (writes (program, ins[k - 1], temp_register, RegisterNumber (t)));

            if (m == 0)
              continue;

            if ((m & used) != used)
              break;

            if (auto f = fog_scale (program, p, ins[k - 1]))
              return add_gamma_fog (program, size, p, out, t, program[o.offset + 5 - s], *f);

            break;
          }
        }
      }

      r.error = "doesn't end its colour calculation with a fog mix";
      return r;
    }

    const Instruction& m (ins[mix]);
    unsigned int target (program[m.offset + 1]);
    unsigned int factor (program[m.offset + 2]);
    unsigned int a (program[m.offset + 3]);
    unsigned int b (program[m.offset + 4]);

    std::vector<unsigned int> to (components (WriteMask (target)));

    if (to.size () != 3)
    {
      r.error = "mixes in the fog into other than three components";
      return r;
    }

    if ((target & modifier_mask) != 0 ||
        (a & relative_bit) != 0 ||
        (b & relative_bit) != 0)
    {
      r.error = "mixes in the fog with a shift or relative addressing";
      return r;
    }

    if (!texcoord_input (program, p, factor))
    {
      r.error = "mixes in the fog with a factor that isn't interpolated "
                "from the vertex shader";
      return r;
    }

    std::optional<alpha_source> alpha (find_alpha (program, p));
    bool pf (false), ps (false);

    if (alpha)
    {
      pf = premultiplied_source (program,
                                 p,
                                 *alpha,
                                 b,
                                 WriteMask (target),
                                 mix,
                                 0);

      ps = pf && (mix == out ||
                  ins[out].opcode == mov_opcode ||
                  ins[out].opcode == cmp_opcode);

      if (pf && !is_alpha (program, p, *alpha, alpha->token, mix))
      {
        r.error = "changes the alpha its colour is premultiplied by "
                  "between the fog mix and the output";
        return r;
      }
    }

    register_set g;
    if (auto e = allocate (program, p, g))
    {
      r.error = *e;
      return r;
    }

    unsigned int gs (g.t[0]), gf (g.t[1]), u (g.t[2]), v (g.t[3]), w (g.t[4]);
    unsigned int al (g.t[5]);

    std::vector<unsigned int> seq;

    a = gather (a, to);
    b = gather (b, to);

    if (m.opcode == mad_opcode)
      seq.insert (seq.end (), {Op (add_opcode, 3), rgb (gs), a, b});
    else
      seq.insert (seq.end (), {Op (mov_opcode, 2), rgb (gs), a});

    seq.insert (seq.end (), {Op (mov_opcode, 2), rgb (gf), b});

    if (pf)
    {
      seq.insert (seq.end (), {Op (max_opcode, 3),
                               destination (temp_register, al, 0x1),
                               alpha->token,
                               source (const_register, g.cc, replicate (3))});
      seq.insert (seq.end (), {Op (rcp_opcode, 2),
                               destination (temp_register, al, 0x1),
                               source (temp_register, al, replicate (0))});
      seq.insert (seq.end (), {Op (mul_opcode, 3), rgb (gf), all (gf),
                               source (temp_register, al, replicate (0))});

      if (ps)
        seq.insert (seq.end (), {Op (mul_opcode, 3), rgb (gs), all (gs),
                                 source (temp_register, al, replicate (0))});
    }

    encode_srgb (seq, g, gs, u, v, w);
    encode_srgb (seq, g, gf, u, v, w);

    seq.insert (seq.end (), {Op (lrp_opcode, 4), rgb (gs), factor, all (gs),
                             all (gf)});

    if (ps)
    {
      decode_srgb (seq, g, gs, rgb (gf), swizzle_xyzw, u, v, w);

      seq.insert (seq.end (), {Op (mul_opcode, 3), target,
                               source (temp_register, gf, scatter (to)),
                               alpha->token});
    }
    else
      decode_srgb (seq, g, gs, target, scatter (to), u, v, w);

    std::vector<unsigned int> defs (definitions (g));
    std::vector<unsigned int> q;
    q.reserve (size + defs.size () + seq.size ());

    q.insert (q.end (), program, program + p.first);
    q.insert (q.end (), defs.begin (), defs.end ());
    q.insert (q.end (), program + p.first, program + m.offset);
    q.insert (q.end (), seq.begin (), seq.end ());
    q.insert (q.end (), program + m.offset + 1 + m.length, program + p.end);
    q.push_back (end_token);

    if (q.size () > 0xFFFF)
    {
      r.error = "would be too long";
      return r;
    }

    r.program = std::move (q);
    return r;
  }

  Result
  EncodeGammaOutput (const unsigned int* program, std::size_t size)
  {
    Result r;

    Program p;
    if (auto e = Parse (program, size, p))
    {
      r.error = *e;
      return r;
    }

    unsigned int written (0);
    for (const auto& in: p.instructions)
    {
      written |= writes (program, in, color_out_register, 0);
    }

    if ((written & 0x7) != 0x7)
    {
      r.error = "doesn't write its colour";
      return r;
    }

    bool premultiplied (false);

    if (std::optional<alpha_source> alpha = find_alpha (program, p))
    {
      const auto& ins (p.instructions);

      for (unsigned int c (0); c != 3; ++c)
      {
        std::size_t k (ins.size ());
        for (; k != 0; --k)
        {
          if ((writes (program, ins[k - 1], color_out_register, 0) &
               (1u << c)) != 0)
            break;
        }

        bool pm (premultiplied_by (program, p, *alpha, k - 1, 0));

        if (c != 0 && pm != premultiplied)
        {
          r.error = "premultiplies only some components of its colour";
          return r;
        }

        premultiplied = pm;
      }
    }

    register_set g;
    if (auto e = allocate (program, p, g))
    {
      r.error = *e;
      return r;
    }

    unsigned int c (g.t[0]), x (g.t[1]), u (g.t[2]), v (g.t[3]), w (g.t[4]);

    std::vector<unsigned int> defs (definitions (g));
    std::vector<unsigned int> q;
    q.reserve (size + defs.size () + 64);

    q.insert (q.end (), program, program + p.first);
    q.insert (q.end (), defs.begin (), defs.end ());

    for (const auto& in: p.instructions)
    {
      std::size_t o (q.size ());
      q.insert (q.end (),
                program + in.offset,
                program + in.offset + 1 + in.length);

      if (writes (program, in, color_out_register, 0) != 0)
        q[o + 1] = (q[o + 1] & ~register_bits) | type_bits (temp_register) | c;
    }

    if (premultiplied)
    {
      q.insert (q.end (), {Op (max_opcode, 3),
                           destination (temp_register, v, 0x1),
                           source (temp_register, c, swizzle_wwww),
                           source (const_register, g.cc, replicate (3))});
      q.insert (q.end (), {Op (rcp_opcode, 2),
                           destination (temp_register, v, 0x1),
                           source (temp_register, v, replicate (0))});
      q.insert (q.end (), {Op (mul_opcode, 3), rgb (x), all (c),
                           source (temp_register, v, replicate (0))});
    }
    else
      q.insert (q.end (), {Op (mov_opcode, 2), rgb (x), all (c)});

    encode_srgb (q, g, x, u, v, w);

    if (premultiplied)
      q.insert (q.end (), {Op (mul_opcode, 3),
                           destination (color_out_register, 0, 0x7),
                           all (x),
                           source (temp_register, c, swizzle_wwww)});
    else
      q.insert (q.end (), {Op (mov_opcode, 2),
                           destination (color_out_register, 0, 0x7),
                           all (x)});

    if ((written & 0x8) != 0)
      q.insert (q.end (), {Op (mov_opcode, 2),
                           destination (color_out_register, 0, 0x8),
                           source (temp_register, c, swizzle_wwww)});

    q.push_back (end_token);

    if (q.size () > 0xFFFF)
    {
      r.error = "would be too long";
      return r;
    }

    r.program = std::move (q);
    return r;
  }
}
