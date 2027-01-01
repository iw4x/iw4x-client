#include "Program.hpp"

#include <initializer_list>
#include <string_view>

namespace Components::IW5
{
  namespace
  {
    constexpr unsigned int pixel_version = 0xFFFF0300;
    constexpr unsigned int end_token = 0x0000FFFF;
    constexpr unsigned int parameter = 0x80000000;

    constexpr unsigned int mov_opcode = 1;
    constexpr unsigned int add_opcode = 2;
    constexpr unsigned int mad_opcode = 4;
    constexpr unsigned int mul_opcode = 5;
    constexpr unsigned int rcp_opcode = 6;
    constexpr unsigned int rsq_opcode = 7;
    constexpr unsigned int dp3_opcode = 8;
    constexpr unsigned int dp4_opcode = 9;
    constexpr unsigned int exp_opcode = 14;
    constexpr unsigned int lrp_opcode = 18;
    constexpr unsigned int dcl_opcode = 31;
    constexpr unsigned int pow_opcode = 32;
    constexpr unsigned int nrm_opcode = 36;
    constexpr unsigned int tex_opcode = 66;
    constexpr unsigned int def_opcode = 81;
    constexpr unsigned int cmp_opcode = 88;

    // IW5 samples the spot shadow map with texldp, which divides the
    // coordinates by w. That's texld with control 1.
    //
    constexpr unsigned int texldp_opcode = tex_opcode | (1u << 16);

    constexpr unsigned int type_temp = 0;
    constexpr unsigned int type_input = 1;
    constexpr unsigned int type_const = 2;
    constexpr unsigned int type_color_out = 8;
    constexpr unsigned int type_sampler = 10;

    constexpr unsigned int usage_color = 10;
    constexpr unsigned int usage_texcoord = 5;
    constexpr unsigned int texture_2d = 2;

    constexpr unsigned int saturate = 0x00100000;
    constexpr unsigned int pp = 0x00200000;
    constexpr unsigned int negate = 0x01000000;
    constexpr unsigned int absolute_negate = 0x0C000000;

    struct reg
    {
      unsigned int type;
      unsigned int number;
    };

    constexpr reg r (unsigned int n) {return {type_temp, n};}
    constexpr reg v (unsigned int n) {return {type_input, n};}
    constexpr reg c (unsigned int n) {return {type_const, n};}
    constexpr reg s (unsigned int n) {return {type_sampler, n};}
    constexpr reg oc (unsigned int n) {return {type_color_out, n};}

    constexpr unsigned int
    token (reg x)
    {
      return parameter | ((x.type & 7) << 28) | ((x.type & 0x18) << 8) | x.number;
    }

    constexpr unsigned int
    component (char x)
    {
      return x == 'x' ? 0 : x == 'y' ? 1 : x == 'z' ? 2 : 3;
    }

    constexpr unsigned int
    mask (std::string_view m)
    {
      unsigned int b (0);

      for (char x: m)
        b |= 1u << component (x);

      return b << 16;
    }

    constexpr unsigned int
    swizzle (std::string_view m)
    {
      unsigned int b (0);

      for (unsigned int i (0); i != 4; ++i)
        b |= component (m[i < m.size () ? i : m.size () - 1]) << (2 * i);

      return b << 16;
    }

    constexpr unsigned int
    d (reg x, std::string_view m = "xyzw", unsigned int modifier = 0)
    {
      return token (x) | mask (m) | modifier;
    }

    constexpr unsigned int
    src (reg x, std::string_view m = "xyzw", unsigned int modifier = 0)
    {
      return token (x) | swizzle (m) | modifier;
    }

    class program
    {
    public:
      program ()
      {
        tokens_.push_back (pixel_version);
      }

      void
      op (unsigned int opcode, std::initializer_list<unsigned int> operands)
      {
        tokens_.push_back (opcode | (static_cast<unsigned int> (operands.size ()) << 24));
        tokens_.insert (tokens_.end (), operands);
      }

      void
      def (unsigned int n, const std::array<unsigned int, 4>& bits)
      {
        op (def_opcode, {d (c (n)), bits[0], bits[1], bits[2], bits[3]});
      }

      void
      input (unsigned int n, unsigned int usage, unsigned int index, std::string_view m = "xyzw")
      {
        op (dcl_opcode, {parameter | usage | (index << 16), d (v (n), m)});
      }

      void
      sampler (unsigned int n)
      {
        op (dcl_opcode, {parameter | (texture_2d << 27), d (s (n))});
      }

      std::vector<unsigned int>
      finish ()
      {
        tokens_.push_back (end_token);
        return std::move (tokens_);
      }

    private:
      std::vector<unsigned int> tokens_;
    };

    // The literals IW5's programs define, bit for bit: the normal map
    // decode, the gloss curve (9.37752, 7, -0.99925 and 1/ln 2), the
    // shadow and output constants, and the detail offset.
    //
    constexpr std::array<unsigned int, 4> normal_decode {0x40828F5C, 0x40821084, 0xC0051EB8, 0xC0042108};
    constexpr std::array<unsigned int, 4> gloss {0x41160A50, 0x40E00000, 0xBF7FCED9, 0x3FB8AA3B};
    constexpr std::array<unsigned int, 4> misc {0x00000000, 0x3F800000, 0x3E800000, 0xBF800000};
    constexpr std::array<unsigned int, 4> half {0xBF000000, 0x00000000, 0x00000000, 0x00000000};

    // The vertex shader outputs the light passes read, by input register.
    //
    constexpr unsigned int color = 0;
    constexpr unsigned int uv = 1;
    constexpr unsigned int normal = 2;
    constexpr unsigned int binormal = 3;
    constexpr unsigned int tangent = 4;
    constexpr unsigned int shadow = 5;
    constexpr unsigned int position = 6;
  }

  std::vector<unsigned int>
  DynamicSpecularProgram (const DynamicSpecularVariant& variant, const DynamicSpecularRegisters& g)
  {
    bool shadowed (variant.light == DynamicLight::spot_shadow);
    bool spot (variant.light != DynamicLight::omni);
    bool detail (variant.detail != SurfaceDetail::none);
    bool frame (variant.normal_map || variant.detail == SurfaceDetail::normal);

    unsigned int ck (g.literals[0]);
    unsigned int cg (g.literals[1]);
    unsigned int cm (g.literals[2]);
    unsigned int ch (g.literals[3]);

    program p;

    if (frame)
      p.def (ck, normal_decode);

    p.def (cg, gloss);
    p.def (cm, misc);

    if (variant.detail == SurfaceDetail::color)
      p.def (ch, half);

    p.input (color, usage_color, 0);
    p.input (uv, usage_texcoord, 0, "xy");
    p.input (normal, usage_texcoord, 1);

    if (frame)
    {
      p.input (binormal, usage_texcoord, 2, "xyz");
      p.input (tangent, usage_texcoord, 3, "xyz");
    }

    if (shadowed)
      p.input (shadow, usage_texcoord, 4);

    p.input (position, usage_texcoord, 5, "xyz");

    p.sampler (g.color_map);
    p.sampler (g.attenuation);
    p.sampler (g.specular_map);

    if (variant.normal_map)
      p.sampler (g.normal_map);

    if (detail)
      p.sampler (g.detail_map);

    if (shadowed)
      p.sampler (g.shadow_map);

    // The shadow first: four taps of percentage-closer filtering around
    // the projected position, averaged, and faded by the spot factors' w.
    //
    if (shadowed)
    {
      p.op (mul_opcode, {d (r (6), "xy"), src (c (g.shadow_adjust)), src (v (shadow), "w")});
      p.op (mov_opcode, {d (r (6), "zw"), src (c (cm), "x")});
      p.op (add_opcode, {d (r (7)), src (r (6), "xyww"), src (v (shadow))});
      p.op (add_opcode, {d (r (6)), src (r (6), "xyzw", negate), src (v (shadow))});
      p.op (texldp_opcode, {d (r (6)), src (r (6)), src (s (g.shadow_map))});
      p.op (mov_opcode, {d (r (6), "y"), src (r (6), "x")});
      p.op (texldp_opcode, {d (r (7)), src (r (7)), src (s (g.shadow_map))});
      p.op (mov_opcode, {d (r (6), "x"), src (r (7), "x")});
      p.op (mul_opcode, {d (r (7), "xy"), src (c (g.shadow_adjust), "zwzw"), src (v (shadow), "w")});
      p.op (mov_opcode, {d (r (7), "zw"), src (c (cm), "x")});
      p.op (add_opcode, {d (r (8)), src (r (7), "xyww"), src (v (shadow))});
      p.op (add_opcode, {d (r (7)), src (r (7), "xyzw", negate), src (v (shadow))});
      p.op (texldp_opcode, {d (r (7)), src (r (7)), src (s (g.shadow_map))});
      p.op (mov_opcode, {d (r (6), "w"), src (r (7), "x")});
      p.op (texldp_opcode, {d (r (7)), src (r (8)), src (s (g.shadow_map))});
      p.op (mov_opcode, {d (r (6), "z"), src (r (7), "x")});
      p.op (add_opcode, {d (r (6)), src (r (6)), src (v (shadow), "z", negate)});
      p.op (cmp_opcode, {d (r (6)), src (r (6)), src (c (cm), "y"), src (c (cm), "x")});
      p.op (dp4_opcode, {d (r (6), "x", pp), src (r (6)), src (c (cm), "z")});
      p.op (add_opcode, {d (r (6), "x", pp), src (r (6), "x"), src (c (cm), "w")});
      p.op (mov_opcode, {d (r (6), "y"), src (c (cm), "y")});
      p.op (mad_opcode, {d (r (6), "x", pp), src (c (g.spot_factors), "w"), src (r (6), "x"), src (r (6), "y")});
    }

    // The normal, from the normal map and, in the q0 sets, the detail
    // normal, through the tangent frame.
    //
    if (variant.normal_map)
    {
      p.op (tex_opcode, {d (r (0), "xyzw", pp), src (v (uv)), src (s (g.normal_map))});
      p.op (mad_opcode, {d (r (0), "xy", pp), src (r (0), "wyzw"), src (c (ck)), src (c (ck), "zwzw")});

      if (variant.detail == SurfaceDetail::normal)
      {
        p.op (mul_opcode, {d (r (0), "zw"), src (c (g.detail_scale), "xyxy"), src (v (uv), "xyxy")});
        p.op (tex_opcode, {d (r (1), "xyzw", pp), src (r (0), "zwzw"), src (s (g.detail_map))});
        p.op (mad_opcode, {d (r (0), "xy", pp), src (r (1), "wyzw"), src (c (ck)), src (r (0))});
        p.op (add_opcode, {d (r (0), "xy", pp), src (r (0)), src (c (ck), "zwzw")});
      }
    }
    else if (frame)
    {
      p.op (mul_opcode, {d (r (0), "xy"), src (c (g.detail_scale)), src (v (uv))});
      p.op (tex_opcode, {d (r (0), "xyzw", pp), src (r (0)), src (s (g.detail_map))});
      p.op (mad_opcode, {d (r (0), "xy", pp), src (r (0), "wyzw"), src (c (ck)), src (c (ck), "zwzw")});
    }

    if (frame)
    {
      p.op (mov_opcode, {d (r (1), "xyz"), src (v (normal))});
      p.op (mad_opcode, {d (r (0), "xzw", pp), src (r (0), "x"), src (v (tangent), "xyyz"), src (r (1), "xyyz")});
      p.op (mad_opcode, {d (r (0), "xyz", pp), src (r (0), "y"), src (v (binormal)), src (r (0), "xzww")});
      p.op (nrm_opcode, {d (r (1), "xyz"), src (r (0))});
    }
    else
      p.op (nrm_opcode, {d (r (1), "xyz"), src (v (normal))});

    // The view vector, the fresnel term from envMapParms and the
    // reflection vector.
    //
    p.op (nrm_opcode, {d (r (0), "xyz", pp), src (v (position))});
    p.op (dp3_opcode, {d (r (0), "w"), src (r (0)), src (r (1))});
    p.op (add_opcode, {d (r (1), "w"), src (r (0), "w"), src (r (0), "w")});
    p.op (add_opcode, {d (r (0), "w", pp), src (r (0), "w", absolute_negate), src (c (cm), "y")});
    p.op (pow_opcode, {d (r (2), "x", pp), src (r (0), "w"), src (c (g.env_map_parms), "z")});
    p.op (lrp_opcode, {d (r (0), "w", pp), src (r (2), "x"), src (c (g.env_map_parms), "y"), src (c (g.env_map_parms), "x")});
    p.op (mad_opcode, {d (r (0), "xyz", pp), src (r (1)), src (r (1), "w", negate), src (r (0))});

    // The light vector and the attenuation.
    //
    p.op (add_opcode, {d (r (2), "xyz"), src (c (g.light_position)), src (v (position), "xyzw", negate)});
    p.op (dp3_opcode, {d (r (1), "w"), src (r (2)), src (r (2))});
    p.op (rsq_opcode, {d (r (1), "w"), src (r (1), "w")});
    p.op (mul_opcode, {d (r (2), "xyz", pp), src (r (1), "w"), src (r (2))});
    p.op (rcp_opcode, {d (r (1), "w"), src (r (1), "w")});
    p.op (mul_opcode, {d (r (1), "w", saturate), src (r (1), "w"), src (c (g.light_position), "w")});
    p.op (tex_opcode, {d (r (3), "xyzw", pp), src (r (1), "w"), src (s (g.attenuation))});
    p.op (mul_opcode, {d (r (3), "xyz", pp), src (r (3)), src (r (3))});

    // The specular term: the gloss from the specular map's alpha, the
    // exponential lobe around the reflection vector, the light's specular
    // color, the squared specular map and the fresnel term.
    //
    p.op (dp3_opcode, {d (r (0), "x", pp), src (r (0)), src (r (2))});
    p.op (tex_opcode, {d (r (4), "xyzw", pp), src (v (uv)), src (s (g.specular_map))});
    p.op (mul_opcode, {d (r (0), "y", pp), src (r (4), "w"), src (c (cg), "x")});
    p.op (mul_opcode, {d (r (4), "xyz", pp), src (r (4)), src (r (4))});
    p.op (mul_opcode, {d (r (4), "xyz", pp), src (r (0), "w"), src (r (4))});
    p.op (exp_opcode, {d (r (0), "y", pp), src (r (0), "y")});
    p.op (add_opcode, {d (r (0), "xy", pp), src (r (0)), src (c (cg), "zyzw")});
    p.op (mul_opcode, {d (r (0), "x", pp), src (r (0), "y"), src (r (0), "x")});
    p.op (mul_opcode, {d (r (0), "x", pp), src (r (0), "x"), src (c (cg), "w")});
    p.op (exp_opcode, {d (r (0), "x", saturate | pp), src (r (0), "x")});
    p.op (mul_opcode, {d (r (0), "xyz", pp), src (r (0), "x"), src (c (g.light_specular))});
    p.op (mul_opcode, {d (r (0), "xyz", pp), src (r (0)), src (r (4))});

    // The color, with the d0 detail blended in, tinted and squared.
    //
    if (variant.detail == SurfaceDetail::color)
    {
      p.op (mul_opcode, {d (r (5), "xy"), src (c (g.detail_scale)), src (v (uv))});
      p.op (tex_opcode, {d (r (5)), src (r (5)), src (s (g.detail_map))});
      p.op (add_opcode, {d (r (5), "xyz", pp), src (r (5)), src (c (ch), "x")});
      p.op (tex_opcode, {d (r (4), "xyzw", pp), src (v (uv)), src (s (g.color_map))});
      p.op (mad_opcode, {d (r (4), "xyz", pp), src (r (5)), src (r (4), "w"), src (r (4))});
    }
    else
      p.op (tex_opcode, {d (r (4), "xyzw", pp), src (v (uv)), src (s (g.color_map))});

    p.op (mul_opcode, {d (r (4), "xyz", pp), src (r (4)), src (v (color))});
    p.op (mul_opcode, {d (r (4), "xyz", pp), src (r (4)), src (r (4))});

    p.op (dp3_opcode, {d (r (0), "w", saturate | pp), src (r (2)), src (r (1))});
    p.op (mul_opcode, {d (r (5), "xyz", pp), src (r (0), "w"), src (c (g.light_diffuse))});
    p.op (mad_opcode, {d (r (0), "xyz", pp), src (r (4)), src (r (5)), src (r (0))});

    // The spot cone, and the shadow inside it.
    //
    if (spot)
    {
      p.op (dp3_opcode, {d (r (1), "x", pp), src (r (2)), src (c (g.spot_direction))});
      p.op (mad_opcode, {d (r (1), "x", saturate | pp), src (r (1), "x"), src (c (g.spot_factors), "x"), src (c (g.spot_factors), "y")});
      p.op (pow_opcode, {d (r (0), "w", pp), src (r (1), "x"), src (c (g.spot_factors), "z")});
      p.op (mul_opcode, {d (r (3), "xyz", shadowed ? 0 : pp), src (r (3)), src (r (0), "w")});

      if (shadowed)
        p.op (mul_opcode, {d (r (3), "xyz", pp), src (r (6), "x"), src (r (3))});

      p.op (cmp_opcode, {d (r (3), "xyz", pp), src (r (1), "x", negate), src (c (cm), "x"), src (r (3))});
    }

    p.op (mad_opcode, {d (r (0), "xyz"), src (r (3)), src (r (0)), src (c (g.fog_color), "xyzw", negate)});
    p.op (mad_opcode, {d (oc (0), "xyz", pp), src (v (normal), "w"), src (r (0)), src (c (g.fog_color))});
    p.op (mov_opcode, {d (oc (0), "w", pp), src (c (cm), "y")});

    return p.finish ();
  }

  std::vector<unsigned int>
  ThermalProgram ()
  {
    using t = ThermalRegisters;

    constexpr unsigned int c_half (0);

    program p;

    p.def (c_half, half);
    p.input (0, usage_texcoord, 0, "xy");
    p.sampler (t::color_map);
    p.sampler (t::normal_map);
    p.sampler (t::heat_map);

    p.op (tex_opcode, {d (r (0), "xyzw", pp), src (v (0)), src (s (t::heat_map))});
    p.op (mad_opcode, {d (r (0), "xyz", pp), src (c (t::color_offset), "y"), src (r (0)), src (c (t::color_offset), "x")});
    p.op (tex_opcode, {d (r (1), "xyzw", pp), src (v (0)), src (s (t::normal_map))});
    p.op (add_opcode, {d (r (0), "w", pp), src (r (1), "z"), src (c (c_half), "x")});
    p.op (mov_opcode, {d (r (1), "z"), src (c (t::color_offset), "z")});
    p.op (mul_opcode, {d (r (1), "x"), src (r (1), "z"), src (c (t::heat_map_detail), "x")});
    p.op (mad_opcode, {d (r (0), "xyz", pp), src (r (1), "x"), src (r (0), "w"), src (r (0))});
    p.op (mul_opcode, {d (oc (0), "xyz", pp), src (r (0)), src (r (0))});
    p.op (tex_opcode, {d (r (0), "xyzw", pp), src (v (0)), src (s (t::color_map))});
    p.op (mov_opcode, {d (oc (0), "w", pp), src (r (0), "w")});

    return p.finish ();
  }
}
