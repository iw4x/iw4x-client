#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/Dedicated.hpp"
#include "Components/Modules/FastFiles.hpp"
#include "Saturation.hpp"
#include "ReflectionProbe.hpp"
#include "Thermal.hpp"
#include "Components/Modules/Command.hpp"
#include "Components/Modules/Renderer.hpp"

namespace Components::IW5
{
  Utils::Memory::Allocator Saturation::allocator;

  namespace
  {
    constexpr unsigned int end_token = 0x0000FFFF;
    constexpr unsigned int comment_opcode = 0xFFFE;
    constexpr unsigned int mov_opcode = 1;
    constexpr unsigned int mad_opcode = 4;
    constexpr unsigned int mul_opcode = 5;
    constexpr unsigned int rsq_opcode = 7;
    constexpr unsigned int dp3_opcode = 8;
    constexpr unsigned int dp4_opcode = 9;
    constexpr unsigned int dcl_opcode = 31;
    constexpr unsigned int defb_opcode = 47;
    constexpr unsigned int defi_opcode = 48;
    constexpr unsigned int tex_opcode = 66;
    constexpr unsigned int def_opcode = 81;

    constexpr unsigned int parameter = 0x80000000;
    constexpr unsigned int type_mask = 0x70001800;
    constexpr unsigned int type_temp = 0x00000000;
    constexpr unsigned int type_input = 0x10000000;
    constexpr unsigned int type_const = 0x20000000;
    constexpr unsigned int type_output = 0x60000000;
    constexpr unsigned int type_sampler = 0x20000800;
    constexpr unsigned int number_mask = 0x7FF;
    constexpr unsigned int relative = 1u << 13;
    constexpr unsigned int swizzle_mask = 0x00FF0000;
    constexpr unsigned int modifier_mask = 0x0F000000;
    constexpr unsigned int result_mask = 0x00F00000;
    constexpr unsigned int partial_precision = 0x00200000;
    constexpr unsigned int write_mask = 0x000F0000;
    constexpr unsigned int write_x = 0x00010000;
    constexpr unsigned int write_y = 0x00020000;
    constexpr unsigned int write_z = 0x00040000;
    constexpr unsigned int write_w = 0x00080000;
    constexpr unsigned int write_xyz = 0x00070000;
    constexpr unsigned int write_xyzw = 0x000F0000;
    constexpr unsigned int xyzw = 0x00E40000;
    constexpr unsigned int wwww = 0x00FF0000;
    constexpr unsigned int usage_texcoord = 5;
    constexpr unsigned int temp_registers = 32;
    constexpr unsigned int ctab = 0x42415443; // 'CTAB'

    // The film block starts at the enable flag. The flag and the invert
    // flag 0x14 bytes later are each followed by three bytes of padding
    // in the vision settings, the scene's film settings and the view's.
    //
    constexpr std::size_t marker_offset = 0x01;
    constexpr std::size_t low_offset = 0x02;
    constexpr std::size_t high_offset = 0x16;
    constexpr unsigned char marker = 0xA5;

    constexpr std::size_t vision_film_offset = 0x24;
    constexpr std::size_t view_film_offset = 0x220;
    constexpr std::uintptr_t scene_film = 0x1404DF040;

    constexpr std::uintptr_t setup_pass = 0x14006BD30;
    constexpr std::uintptr_t lerp_vision_set = 0x1400BFAF0;
    constexpr std::uintptr_t lerp_float = 0x1400BFA10;
    constexpr std::uintptr_t apply_vision = 0x1400BF081;
    constexpr std::uintptr_t film_use_tweaks = 0x148CC45D0;

    using lerp_vision_set_t = void (const Game::visionSetVars_t*,
                                    const Game::visionSetVars_t*,
                                    Game::visionSetVars_t*,
                                    int,
                                    float);

    lerp_vision_set_t* lerp_vision_set_original;
    void (*setup_pass_original) (Game::GfxCmdBufContext*, unsigned int);

    constexpr std::size_t pixel_shader_const_state = 0x350;

    Dvar::Var hero_saturation;

    unsigned int
    length (unsigned int token)
    {
      return (token >> 24) & 0xF;
    }

    unsigned int
    instruction (unsigned int opcode, unsigned int operands)
    {
      return opcode | (operands << 24);
    }

    unsigned int
    type_and_number (unsigned int token)
    {
      return token & (type_mask | number_mask);
    }

    bool
    plain_destination (unsigned int token, unsigned int reg, unsigned int mask)
    {
      return type_and_number (token) == reg &&
             (token & write_mask) == mask &&
             (token & result_mask & ~partial_precision) == 0 &&
             (token & modifier_mask) == 0;
    }

    bool
    declaration (unsigned int opcode)
    {
      return opcode == dcl_opcode ||
             opcode == def_opcode ||
             opcode == defi_opcode ||
             opcode == defb_opcode;
    }

    struct op
    {
      std::size_t position;
      unsigned int opcode;
      unsigned int length;
    };

    // Walk the program's instructions, skipping comments. Also note the
    // highest temporary register used and every constant register the
    // program reads or defines.
    //
    std::vector<op>
    instructions (const unsigned int* program,
                  std::size_t size,
                  unsigned int& temps,
                  std::set<unsigned int>& constants)
    {
      std::vector<op> r;
      temps = 0;

      std::size_t i (1);
      for (; i < size && program[i] != end_token;)
      {
        unsigned int t (program[i]);
        unsigned int o (t & 0xFFFF);

        if (o == comment_opcode)
        {
          i += 1 + ((t >> 16) & 0x7FFF);
          continue;
        }

        unsigned int n (length (t));

        if (i + n >= size)
          throw std::runtime_error ("last instruction runs past the end of the program");

        for (unsigned int k (1); k <= n; ++k)
        {
          unsigned int a (program[i + k]);

          if (o == dcl_opcode && k == 1)
            continue;

          if (o == def_opcode && k > 1)
            break;

          if ((a & type_mask) == type_const)
          {
            if ((a & relative) != 0)
              throw std::runtime_error ("program addresses constants relatively");

            constants.insert (a & number_mask);
          }

          if (!declaration (o) && (a & type_mask) == type_temp && (a & parameter) != 0)
            temps = std::max (temps, (a & number_mask) + 1);
        }

        r.push_back ({i, o, n});
        i += 1 + n;
      }

      if (i >= size)
        throw std::runtime_error ("program has no end token");

      return r;
    }

    // Find the register the constant table assigns to the named sampler and
    // note the float registers it assigns to any constant.
    //
    std::optional<unsigned int>
    constant_table (const unsigned int* program,
                    std::size_t size,
                    const char* sampler,
                    std::set<unsigned int>& constants)
    {
      std::optional<unsigned int> r;

      for (std::size_t i (1); i < size && program[i] != end_token;)
      {
        unsigned int t (program[i]);

        if ((t & 0xFFFF) != comment_opcode)
          break;

        std::size_t n ((t >> 16) & 0x7FFF);

        if (n >= 1 && i + n < size && program[i + 1] == ctab)
        {
          const auto* data (reinterpret_cast<const unsigned char*> (program + i + 2));
          std::size_t bytes ((n - 1) * sizeof (unsigned int));

          auto word ([data, bytes] (std::size_t at) -> unsigned int
          {
            if (at + 4 > bytes)
              throw std::runtime_error ("constant table is truncated");

            unsigned int v;
            std::memcpy (&v, data + at, sizeof (v));
            return v;
          });

          unsigned int count (word (12));
          unsigned int info (word (16));

          for (unsigned int c (0); c != count; ++c)
          {
            std::size_t e (info + c * 20);
            unsigned int name (word (e));
            unsigned int set_index (word (e + 4));
            unsigned int reg_count (word (e + 8) & 0xFFFF);

            unsigned int set (set_index & 0xFFFF);
            unsigned int index (set_index >> 16);

            if (name >= bytes)
              throw std::runtime_error ("constant name is outside the table");

            const char* s (reinterpret_cast<const char*> (data + name));

            if (set == 3 && std::strncmp (s, sampler, bytes - name) == 0)
              r = index;

            if (set == 2)
              for (unsigned int k (0); k < std::max (reg_count, 1u); ++k)
                constants.insert (index + k);
          }
        }

        i += 1 + n;
      }

      return r;
    }

    float
    lerp (float from, float to, float fraction, int style)
    {
      return Utils::Hook::Call<float (float, float, float, int)> (lerp_float) (from, to, fraction, style);
    }

    // The rows of the matrix IW5 computes from the hero saturation, in the
    // same order of operations.
    //
    void
    rows (float s, float (&r)[3][4])
    {
      float d (1.0f - s);
      float w0 (d * 0.3086f);
      float w1 (d * 0.6094f);
      float w2 (d * 0.0820f);

      float m[3][4] = {{w0 + s, w1, w2, 0.0f},
                       {w0, w1 + s, w2, 0.0f},
                       {w0, w1, w2 + s, 0.0f}};

      std::memcpy (r, m, sizeof (m));
    }
  }

  float Saturation::
  Read (const void* film)
  {
    const auto* f (static_cast<const unsigned char*> (film));

    if (f[marker_offset] != marker)
      return 1.0f;

    std::uint16_t low, high;
    std::memcpy (&low, f + low_offset, sizeof (low));
    std::memcpy (&high, f + high_offset, sizeof (high));

    return std::bit_cast<float> (static_cast<std::uint32_t> (low) |
                                 (static_cast<std::uint32_t> (high) << 16));
  }

  void Saturation::
  Write (void* film, float value)
  {
    auto* f (static_cast<unsigned char*> (film));
    auto bits (std::bit_cast<std::uint32_t> (value));

    std::uint16_t low (static_cast<std::uint16_t> (bits));
    std::uint16_t high (static_cast<std::uint16_t> (bits >> 16));

    f[marker_offset] = marker;
    std::memcpy (f + low_offset, &low, sizeof (low));
    std::memcpy (f + high_offset, &high, sizeof (high));
  }

  void Saturation::
  Parse (Game::visionSetVars_t& vision, std::optional<float> value)
  {
    // IW5 gives a vision without the setting a hero saturation of 1.
    //
    Write (reinterpret_cast<unsigned char*> (&vision) + vision_film_offset, value.value_or (1.0f));
  }

  std::optional<std::vector<unsigned int>> Saturation::
  Saturate (const unsigned int* program, std::size_t size)
  {
    std::set<unsigned int> constants;
    std::optional<unsigned int> color_map (constant_table (program, size, "colorMapSampler", constants));

    if (!color_map)
      return std::nullopt;

    unsigned int temps;
    std::vector<op> ops (instructions (program, size, temps, constants));

    std::optional<std::size_t> sample;
    std::optional<std::size_t> header;

    for (const op& o: ops)
    {
      if (!header && !declaration (o.opcode))
        header = o.position;

      if (o.opcode == tex_opcode && o.length == 3 &&
          type_and_number (program[o.position + 3]) == (type_sampler | *color_map))
      {
        if (sample)
          throw std::runtime_error ("program samples the color map more than once");

        sample = o.position;
      }
    }

    if (!sample)
      throw std::runtime_error ("program declares the color map but doesn't sample it with texld");

    unsigned int color (type_and_number (program[*sample + 1]));

    if ((color & type_mask) != type_temp ||
        !plain_destination (program[*sample + 1], color, write_xyzw))
      throw std::runtime_error ("program doesn't sample the color map into a whole temporary register");

    // What follows has to be the multiplication by the vertex color and the
    // squaring, as in every lit pixel shader of the base sets. IW5
    // desaturates the result of the latter. The specular sets multiply into
    // another register and three of its components (r1.xyw, say), so we
    // follow whichever three the multiplication writes.
    //
    // The detail sets put up to two instructions in between. The d0 sets
    // blend the detail map into the color with a mad that reads the color
    // map's alpha and the color itself, and then multiply the blend by the
    // vertex color. The q0 sets scale their detail normal by the color
    // map's alpha, which leaves the color alone. We let such instructions
    // through and refuse any other that writes the color, since IW5 might
    // then desaturate something else than what we would.
    //
    unsigned int current (color);
    std::size_t vertex_color (*sample + 4);

    for (unsigned int skipped (0);; ++skipped)
    {
      if (vertex_color + 3 >= size)
        throw std::runtime_error ("program doesn't multiply the color map sample by the vertex color right away");

      unsigned int t (program[vertex_color]);

      if (t == instruction (mul_opcode, 3) && (program[vertex_color + 3] & type_mask) == type_input)
        break;

      unsigned int n (length (t));

      if (skipped == 2 || (t & 0xFFFF) == comment_opcode || vertex_color + n >= size)
        throw std::runtime_error ("program doesn't multiply the color map sample by the vertex color right away");

      unsigned int d (program[vertex_color + 1]);

      auto reads ([current] (unsigned int token, unsigned int swizzle)
      {
        return type_and_number (token) == current &&
               (token & swizzle_mask) == swizzle &&
               (token & (modifier_mask | relative)) == 0;
      });

      bool blend (t == instruction (mad_opcode, 4) &&
                  (d & type_mask) == type_temp &&
                  (d & write_mask) == write_xyz &&
                  (d & (result_mask & ~partial_precision)) == 0 &&
                  (d & modifier_mask) == 0 &&
                  reads (program[vertex_color + 3], wwww) &&
                  reads (program[vertex_color + 4], xyzw));

      if (blend)
        current = type_and_number (d);
      else if (type_and_number (d) == current)
        throw std::runtime_error ("program changes the color map sample before multiplying it by the vertex color");

      vertex_color += 1 + n;
    }

    std::size_t square (vertex_color + 4);

    if (square + 4 > size)
      throw std::runtime_error ("program doesn't multiply the color map sample by the vertex color right away");

    unsigned int tinted (program[vertex_color + 1]);
    unsigned int mask (tinted & write_mask);
    unsigned int target (type_and_number (tinted));

    std::vector<unsigned int> components;

    for (unsigned int c (0); c != 4; ++c)
      if ((mask & (write_x << c)) != 0)
        components.push_back (c);

    auto selects ([] (unsigned int token, unsigned int position)
    {
      return (token >> (16 + 2 * position)) & 3;
    });

    // Whether a source reads the red, green and blue of a register into the
    // written components in order.
    //
    auto reads_color ([&components, &selects] (unsigned int token, unsigned int reg)
    {
      if (type_and_number (token) != reg || (token & (modifier_mask | relative)) != 0)
        return false;

      for (std::size_t i (0); i != components.size (); ++i)
        if (selects (token, components[i]) != i)
          return false;

      return true;
    });

    // Whether a source reads the written components where they are.
    //
    auto reads_same ([&components, &selects, target] (unsigned int token)
    {
      if (type_and_number (token) != target || (token & (modifier_mask | relative)) != 0)
        return false;

      for (unsigned int c: components)
        if (selects (token, c) != c)
          return false;

      return true;
    });

    if ((target & type_mask) != type_temp ||
        components.size () != 3 ||
        !plain_destination (tinted, target, mask) ||
        !reads_color (program[vertex_color + 2], current) ||
        (program[vertex_color + 3] & type_mask) != type_input ||
        !reads_color (program[vertex_color + 3], type_and_number (program[vertex_color + 3])))
      throw std::runtime_error ("program doesn't multiply the color map sample by the vertex color right away");

    if (program[square] != instruction (mul_opcode, 3) ||
        !plain_destination (program[square + 1], target, mask) ||
        !reads_same (program[square + 2]) ||
        !reads_same (program[square + 3]))
      throw std::runtime_error ("program doesn't square the color right after multiplying it by the vertex color");

    for (unsigned int r: {red, green, blue, one})
      if (constants.count (r) != 0)
        throw std::runtime_error ("program already uses c" + std::to_string (r));

    if (temps >= temp_registers)
      throw std::runtime_error ("program uses every temporary register");

    unsigned int temp (parameter | type_temp | temps);
    unsigned int written (temp | partial_precision);

    // Gather the three components into x, y and z of a copy, and scatter
    // them back afterwards.
    //
    unsigned int gather (0);
    unsigned int scatter (0);

    for (unsigned int p (0); p != 4; ++p)
    {
      gather |= (p < 3 ? components[p] : 3u) << (16 + 2 * p);

      unsigned int from (p);

      for (unsigned int i (0); i != 3; ++i)
        if (components[i] == p)
          from = i;

      scatter |= from << (16 + 2 * p);
    }

    auto constant ([] (unsigned int r) {return parameter | type_const | r;});

    // IW5 writes each row's result back into the color before computing
    // the next row, so the green row sees the desaturated red and the blue
    // row both. We reproduce this on a copy and move the result back.
    //
    const unsigned int definition[] = {
      instruction (def_opcode, 5), constant (one) | write_xyzw,
      std::bit_cast<unsigned int> (1.0f), 0, 0, 0};

    const unsigned int block[] = {
      instruction (mov_opcode, 2), written | write_xyz, parameter | target | gather,
      instruction (mov_opcode, 2), written | write_w, constant (one),
      instruction (dp4_opcode, 3), written | write_x, temp | xyzw, constant (red) | xyzw,
      instruction (dp4_opcode, 3), written | write_y, temp | xyzw, constant (green) | xyzw,
      instruction (dp4_opcode, 3), written | write_z, temp | xyzw, constant (blue) | xyzw,
      instruction (mov_opcode, 2), parameter | partial_precision | target | mask, temp | scatter};

    std::vector<unsigned int> r (program, program + size);
    r.insert (r.begin () + static_cast<std::ptrdiff_t> (square + 4), std::begin (block), std::end (block));
    r.insert (r.begin () + static_cast<std::ptrdiff_t> (*header), std::begin (definition), std::end (definition));
    return r;
  }

  std::optional<std::vector<unsigned int>> Saturation::
  ScaleBinormal (const unsigned int* program, std::size_t size)
  {
    std::optional<unsigned int> normal_output;
    std::optional<unsigned int> binormal_output;

    unsigned int temps;
    std::set<unsigned int> constants;
    std::vector<op> ops (instructions (program, size, temps, constants));

    for (const op& o: ops)
    {
      if (o.opcode != dcl_opcode || o.length != 2 || (program[o.position + 2] & type_mask) != type_output)
        continue;

      unsigned int usage (program[o.position + 1] & 0x1F);
      unsigned int index ((program[o.position + 1] >> 16) & 0xF);

      if (usage == usage_texcoord && index == 1)
        normal_output = program[o.position + 2] & number_mask;

      if (usage == usage_texcoord && index == 2)
        binormal_output = program[o.position + 2] & number_mask;
    }

    if (!normal_output || !binormal_output)
      return std::nullopt;

    unsigned int binormal (type_output | *binormal_output);
    unsigned int normal (type_output | *normal_output);

    auto writes ([program] (const op& o, unsigned int reg)
    {
      return !declaration (o.opcode) && o.length != 0 &&
             type_and_number (program[o.position + 1]) == reg &&
             (program[o.position + 1] & write_xyz) != 0;
    });

    std::optional<std::size_t> scale;
    std::optional<std::size_t> copy;

    for (std::size_t i (0); i != ops.size (); ++i)
    {
      if (writes (ops[i], binormal))
      {
        if (scale)
          throw std::runtime_error ("program writes the binormal more than once");

        scale = i;
      }

      if (writes (ops[i], normal))
      {
        if (copy)
          throw std::runtime_error ("program writes the normal more than once");

        copy = i;
      }
    }

    if (!scale || !copy)
      throw std::runtime_error ("program declares a tangent frame but doesn't write both its normal and binormal");

    const op& m (ops[*scale]);

    if (m.opcode != mul_opcode || m.length != 3 ||
        !plain_destination (program[m.position + 1], binormal, write_xyz))
      throw std::runtime_error ("program doesn't write the binormal with a single multiplication");

    auto replicated ([] (unsigned int t)
    {
      unsigned int s ((t >> 16) & 0xFF);
      return (t & (modifier_mask | relative)) == 0 && s == (s & 3) * 0x55;
    });

    unsigned int first (program[m.position + 2]);
    unsigned int second (program[m.position + 3]);

    if (replicated (first) == replicated (second))
      throw std::runtime_error ("program doesn't scale the binormal by a single sign component");

    unsigned int sign (replicated (first) ? first : second);
    unsigned int cross (replicated (first) ? second : first);

    const op& c (ops[*copy]);

    if (c.opcode != mov_opcode || c.length != 2 ||
        !plain_destination (program[c.position + 1], normal, write_xyz) ||
        (program[c.position + 2] & type_mask) != type_temp ||
        (program[c.position + 2] & (swizzle_mask | modifier_mask | relative)) != xyzw)
      throw std::runtime_error ("program doesn't copy the normal from a temporary register");

    unsigned int source (type_and_number (program[c.position + 2]));

    for (std::size_t i (std::min (*scale, *copy) + 1); i < std::max (*scale, *copy); ++i)
      if (writes (ops[i], source))
        throw std::runtime_error ("program changes the normal between copying it and writing the binormal");

    if (temps >= temp_registers)
      throw std::runtime_error ("program uses every temporary register");

    unsigned int temp (parameter | type_temp | temps);
    unsigned int n (parameter | source | xyzw);

    // IW5 computes rsq (dot (n, n)) * sign first and then scales the cross
    // product by it.
    //
    const unsigned int block[] = {
      instruction (dp3_opcode, 3), temp | write_w, n, n,
      instruction (rsq_opcode, 2), temp | write_w, temp | wwww,
      instruction (mul_opcode, 3), temp | write_w, temp | wwww, sign};

    std::vector<unsigned int> r (program, program + size);
    r[m.position + 2] = temp | wwww;
    r[m.position + 3] = cross;
    r.insert (r.begin () + static_cast<std::ptrdiff_t> (m.position), std::begin (block), std::end (block));
    return r;
  }

  void Saturation::
  Build (const Game::MaterialTechniqueSet& base)
  {
    auto add ([] (Game::XAssetType type, Game::XAssetHeader header) -> Game::XAssetEntry*
    {
      using DB_AddXAsset_t = Game::XAssetEntry* (Game::XAssetType, Game::XAssetHeader*);
      return Utils::Hook::Call<DB_AddXAsset_t> (0x14012E6E0) (type, &header);
    });

    std::string name (std::string (base.name) + suffix);

    auto* set (allocator.allocate<Game::MaterialTechniqueSet> ());

    *set = base;
    set->name = allocator.duplicateString (name);
    set->hasBeenUploaded = false;

    if (base.remappedTechniqueSet == &base)
      set->remappedTechniqueSet = set;

    auto variant_name ([] (const char* n)
    {
      return std::string (n != nullptr && n[0] == ',' ? n + 1 : n) + program_suffix;
    });

    std::unordered_map<const Game::MaterialTechnique*, Game::MaterialTechnique*> techniques;
    std::unordered_map<const Game::MaterialPixelShader*, Game::MaterialPixelShader*> pixel;
    std::unordered_map<const Game::MaterialVertexShader*, Game::MaterialVertexShader*> vertex;

    bool saturated (false);

    for (int t (0); t != Game::TECHNIQUE_COUNT; ++t)
    {
      Game::MaterialTechnique*& slot (set->techniques[t]);

      if (slot == nullptr)
        continue;

      if (auto i (techniques.find (slot)); i != techniques.end ())
      {
        slot = i->second;
        continue;
      }

      bool lit (t >= Game::TECHNIQUE_LIT_BEGIN && t < Game::TECHNIQUE_LIT_END);
      const Game::MaterialTechnique& technique (*slot);

      std::size_t size (sizeof (Game::MaterialTechnique) +
                        sizeof (Game::MaterialPass) * (technique.passCount > 0 ? technique.passCount - 1 : 0));

      auto* copy (static_cast<Game::MaterialTechnique*> (allocator.allocate (size)));
      std::memcpy (copy, &technique, size);

      bool changed (false);

      for (unsigned short p (0); p != copy->passCount; ++p)
      {
        Game::MaterialPass& pass (copy->passArray[p]);

        // The vertex shader first: the normal-mapped set scales its
        // binormal like IW5 in every technique that writes one.
        //
        if (const Game::MaterialVertexShader* s = pass.vertexShader)
        {
          if (s->prog.loadDef.program == nullptr)
            throw std::runtime_error ("technique " + std::string (technique.name) + " has a vertex shader without a program");

          if (auto i (vertex.find (s)); i != vertex.end ())
          {
            if (i->second != nullptr)
            {
              pass.vertexShader = i->second;
              changed = true;
            }
          }
          else if (auto program = ScaleBinormal (s->prog.loadDef.program, s->prog.loadDef.programSize))
          {
            auto* data (allocator.allocateArray<unsigned int> (program->size ()));
            std::memcpy (data, program->data (), program->size () * sizeof (unsigned int));

            Game::MaterialVertexShader shader {};
            shader.name = allocator.duplicateString (variant_name (s->name));
            shader.prog.loadDef.program = data;
            shader.prog.loadDef.programSize = static_cast<unsigned short> (program->size ());
            shader.prog.loadDef.loadForRenderer = s->prog.loadDef.loadForRenderer;

            // As for the pixel shaders below, the game's own function
            // creates the Direct3D shader only when there is a renderer
            // that the program was compiled for.
            //
            Utils::Hook::Call<void (Game::MaterialVertexShader*)> (0x14001A3C0) (&shader);

            if (s->prog.vs != nullptr && shader.prog.vs == nullptr)
              throw std::runtime_error ("vertex shader " + std::string (shader.name) + " could not be created");

            Game::XAssetEntry* e (add (Game::ASSET_TYPE_VERTEXSHADER, {.vertexShader = &shader}));

            if (e == nullptr)
              throw std::runtime_error ("vertex shader " + std::string (shader.name) + " could not be added");

            vertex.emplace (s, e->asset.header.vertexShader);
            pass.vertexShader = e->asset.header.vertexShader;
            changed = true;
          }
          else
            vertex.emplace (s, nullptr);
        }

        if (!lit)
          continue;

        const Game::MaterialPixelShader* s (pass.pixelShader);

        if (s == nullptr || s->prog.loadDef.program == nullptr)
          throw std::runtime_error ("technique " + std::string (technique.name) + " has a pass without a pixel shader program");

        if (auto i (pixel.find (s)); i != pixel.end ())
        {
          if (i->second != nullptr)
          {
            pass.pixelShader = i->second;
            changed = true;
          }
          continue;
        }

        auto program (Saturate (s->prog.loadDef.program, s->prog.loadDef.programSize));

        if (program)
          saturated = true;

        // Then the IW5 reflection probe level, in the specular sets.
        //
        {
          const unsigned int* code (program ? program->data () : s->prog.loadDef.program);
          std::size_t length (program ? program->size () : s->prog.loadDef.programSize);

          Common::Shader::Result level (SelectProbeLevel (code, length));

          if (!level.error.empty ())
            throw std::runtime_error ("pixel shader " + std::string (s->name) + " " + level.error);

          if (level.program)
            program = std::move (level.program);
        }

        if (!program)
        {
          pixel.emplace (s, nullptr);
          continue;
        }

        auto* data (allocator.allocateArray<unsigned int> (program->size ()));
        std::memcpy (data, program->data (), program->size () * sizeof (unsigned int));

        Game::MaterialPixelShader shader {};
        shader.name = allocator.duplicateString (variant_name (s->name));
        shader.prog.loadDef.program = data;
        shader.prog.loadDef.programSize = static_cast<unsigned short> (program->size ());
        shader.prog.loadDef.loadForRenderer = s->prog.loadDef.loadForRenderer;

        Utils::Hook::Call<void (Game::MaterialPixelShader*)> (0x14001A4C0) (&shader);

        if (s->prog.ps != nullptr && shader.prog.ps == nullptr)
          throw std::runtime_error ("pixel shader " + std::string (shader.name) + " could not be created");

        // The pass has to refer to the database's copy of the shader, which
        // is the one the game recreates after a device reset.
        //
        Game::XAssetEntry* e (add (Game::ASSET_TYPE_PIXELSHADER, {.pixelShader = &shader}));

        if (e == nullptr)
          throw std::runtime_error ("pixel shader " + std::string (shader.name) + " could not be added");

        pixel.emplace (s, e->asset.header.pixelShader);
        pass.pixelShader = e->asset.header.pixelShader;
        changed = true;
      }

      if (changed)
      {
        copy->name = allocator.duplicateString (variant_name (technique.name));
        techniques.emplace (slot, copy);
        slot = copy;
      }
      else
        techniques.emplace (slot, slot);
    }

    if (!saturated)
      throw std::runtime_error ("no lit technique of the base samples the color map");

    if (add (Game::ASSET_TYPE_TECHNIQUE_SET, {.techniqueSet = set}) == nullptr)
      throw std::runtime_error ("technique set could not be added");
  }

  void Saturation::
  SetupPass (Game::GfxCmdBufContext context, unsigned int passIndex)
  {
    setup_pass_original (&context, passIndex);

    Game::GfxCmdBufState* state (context.state);
    const Game::MaterialPass& pass (state->technique->passArray[passIndex]);

    // We recognize our pixel shaders by name rather than keep a record of
    // them: the database thread adds them while the render thread may be
    // drawing the loading screen.
    //
    if (pass.pixelShader == nullptr || pass.pixelShader->name == nullptr)
      return;

    std::string_view n (pass.pixelShader->name);

    // The thermal technique's pass draws through this detour too (see
    // Thermal.hpp).
    //
    if (n == Thermal::program)
    {
      Thermal::SetupPass (context, passIndex);
      return;
    }

    if (!n.ends_with (program_suffix))
      return;

    // The lit techniques draw with the view's parameters, which are the
    // first member of the view the frontend set up. The film block there
    // holds the hero saturation the scene carried, if any.
    //
    float s (1.0f);

    if (const auto* view = reinterpret_cast<const unsigned char*> (context.source->viewParms3D))
    {
      const unsigned char* film (view + view_film_offset);
      const auto* tweaks (*reinterpret_cast<Game::dvar_t* const*> (film_use_tweaks));

      if (film[0] != 0 && (tweaks == nullptr || !tweaks->current.enabled))
        s = Read (film);
    }

    float r[3][4];
    rows (s, r);

    state->prim.device->SetPixelShaderConstantF (red, &r[0][0], 3);

    // Let the renderer know these registers no longer hold whatever it last
    // put there. Note that we don't go through GfxCmdBufState: its x64
    // layout in our headers is off by 16 bytes before this array, which
    // starts at 0x350 (see the cache test before SetPixelShaderConstantF at
    // 0x14006B41A).
    //
    auto* cache (reinterpret_cast<std::uint64_t*> (
                   reinterpret_cast<unsigned char*> (state) + pixel_shader_const_state));

    for (unsigned int i (red); i <= blue; ++i)
      cache[i] = ~0ull;
  }

  void Saturation::
  LerpVisionSet (const Game::visionSetVars_t* from,
                 const Game::visionSetVars_t* to,
                 Game::visionSetVars_t* current,
                 int style,
                 float fraction)
  {
    lerp_vision_set_original (from, to, current, style, fraction);

    // At either end the game copies the whole settings, padding included.
    // In between it interpolates field by field, and we do the same for the
    // hero saturation with the game's own curve.
    //
    if (fraction == 0.0f || fraction == 1.0f)
      return;

    const auto* a (reinterpret_cast<const unsigned char*> (from) + vision_film_offset);
    const auto* b (reinterpret_cast<const unsigned char*> (to) + vision_film_offset);
    auto* c (reinterpret_cast<unsigned char*> (current) + vision_film_offset);

    Write (c, lerp (Read (a), Read (b), fraction, style));
  }

  Saturation::
  Saturation ()
  {
    AssetHandler::OnAdd ([] (Game::XAssetType type, Game::XAssetHeader, Game::XAssetHeader added)
    {
      if (type != Game::ASSET_TYPE_TECHNIQUE_SET || added.techniqueSet == nullptr)
        return;

      for (const char* base: bases)
      {
        if (std::strcmp (added.techniqueSet->name, base) != 0)
          continue;

        // As for the IW3 skin set: a default entry for the base doesn't
        // carry its techniques, and a derived set that a zone already
        // supplied is not ours to replace. A default entry for the derived
        // set, created by a converted material loaded earlier, is.
        //
        if (const auto* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, base);
            e == nullptr || e->zoneIndex == 0)
          return;

        std::string name (std::string (base) + suffix);

        if (const auto* e = Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, name.c_str ());
            e != nullptr && e->zoneIndex != 0)
          return;

        try
        {
          Build (*added.techniqueSet);
          Logger::Print ("Built technique set {} from {} of zone {}\n", name, base, FastFiles::Current ());
        }
        catch (const std::runtime_error& e)
        {
          Logger::PrintError (Game::CON_CHANNEL_ERROR, "Unable to build technique set {}: {}\n", name, e.what ());
        }

        return;
      }
    });

    // Everything else concerns drawing.
    //
    if (Dedicated::IsEnabled ())
      return;

    Command::Add ("iw5ProbeSelfTest", [] () {Renderer::OnNextBackendFrame (TestReflectionProbe);});

    hero_saturation = Dvar::Register<float> ("r_iw5HeroSaturation", -1.0f, -1.0f, 16.0f, Game::DVAR_CHEAT,
      "Hero saturation for IW5 lit materials, overriding the vision's when not negative");

    setup_pass_original = Utils::Hook::Detour (setup_pass, 5, +[] (Game::GfxCmdBufContext* context, unsigned int passIndex)
    {
      SetupPass (*context, passIndex);
    });

    lerp_vision_set_original = Utils::Hook::Detour (lerp_vision_set, 5, &LerpVisionSet);

    Utils::Hook (apply_vision, Saturation_CaptureVision_Stub, HOOK_JUMP).install ()->quick ();
    Utils::Hook::Nop (apply_vision + 5, 7);
  }
}

extern "C"
{
  // The client game is about to copy the active vision into the scene's
  // film settings. The hero saturation goes along, or the explicit value if
  // one was set.
  //
  void Saturation_CaptureVision (const Game::visionSetVars_t* vision)
  {
    using namespace Components::IW5;

    float s (Saturation::Read (reinterpret_cast<const unsigned char*> (vision) + 0x24));

    if (float o = hero_saturation.get<float> (); o >= 0.0f)
      s = o;

    Saturation::Write (reinterpret_cast<void*> (0x1404DF040), s);
  }
}
