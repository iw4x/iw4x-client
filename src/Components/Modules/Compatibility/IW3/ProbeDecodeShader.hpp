#pragma once

#include <cstddef>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Components::ProbeDecodeShader
{
  // The purpose of these shader variants is to allow the IW4 rendering
  // code to sample the original reflection probe images of a world
  // converted from IW3.
  //
  // In IW3 the RGB components of a reflection probe texel describe a
  // colour whose magnitude is modulated by the alpha component. The
  // interpretation of the sampled value depends somewhat on the kind
  // of material being drawn. For ordinary lit and model materials the
  // calculation is simply:
  //
  //   rgb = rgb * a
  //
  // For water materials there is an additional multiplication by four,
  // with the result constrained to the range representable by an
  // ordinary normalized colour component:
  //
  //   rgb = saturate (rgb * a * 4)
  //
  // The corresponding IW4 shaders expect the RGB components of the
  // sampled value to already represent the colour in the encoding used
  // by IW4. They subsequently perform whatever decoding and shading
  // calculations are appropriate to the particular material, such as
  // squaring the sampled value.
  //
  // We could conceivably produce images in the encoding expected by IW4
  // as part of converting the world. There is a fundamental difficulty
  // with this arrangement, namely that the decoding operations performed
  // by IW3 are non-linear with respect to the components that participate
  // in texture filtering.
  //
  // Consider the relatively simple case of interpolating equally between
  // two texels with colour and alpha values of (1, 1) and (0, 0).
  // Interpolating the stored components and then decoding the result
  // gives us 0.5 * 0.5, or 0.25. If we were to decode the texels first
  // and then interpolate between the resulting values, we would obtain
  // 0.5.
  //
  // This difference is inherent in the representation and would remain
  // even if we could store the result of converting each texel with
  // arbitrary precision. The additional saturation performed by the
  // water shaders introduces much the same problem.
  //
  // So what we do here is retain the original probe images and insert
  // the corresponding IW3 decoding instructions immediately after each
  // reflection probe sample in the IW4 shader program. By the time these
  // instructions execute, the texture sampling hardware has already
  // performed the filtering of the stored components.
  //
  // The resulting RGB value is then available to the remainder of the
  // IW4 program in the form it expects, allowing us to preserve the
  // subsequent shading calculations without having to concern ourselves
  // with their particulars.
  //
  // Since the operation amounts to a transformation of Direct3D shader
  // bytecode, there is no reason for this part of the implementation to
  // depend on the engine. We keep it separate from the creation and
  // management of the resulting renderer resources so that the
  // transformation can be exercised in isolation.
  //
  enum class Decode
  {
    lit,
    water
  };

  // Establish which of the IW3 reflection probe decoding conventions
  // applies to the material shader from which we are deriving a variant.
  //
  // The distinction we need to make here is between the water shader
  // family and the other shaders that sample the reflection probe. The
  // former applies the additional scaling and saturation described above,
  // which is evident from the corresponding shader naming convention.
  //
  // Note that we may encounter a shader name with the leading comma
  // used to identify a referenced asset. We disregard this part of the
  // name when establishing the shader family.
  //
  // @@ For now we assume that any non-water shader for which we find
  //    a reflection probe sample uses the ordinary lit/model decoding
  //    convention in IW3.
  //
  inline Decode
  DecodeFor (std::string_view name)
  {
    if (!name.empty () && name.front () == ',')
      name.remove_prefix (1);

    return name.starts_with ("water_") ? Decode::water : Decode::lit;
  }

  inline constexpr unsigned int end_token = 0x0000FFFF;
  inline constexpr unsigned int comment_opcode = 0xFFFE;
  inline constexpr unsigned int add_opcode = 2;
  inline constexpr unsigned int mul_opcode = 5;
  inline constexpr unsigned int tex_opcode = 66;
  inline constexpr unsigned int texldd_opcode = 93;
  inline constexpr unsigned int texldl_opcode = 95;
  inline constexpr unsigned int ctab = 0x42415443; // 'CTAB'

  inline constexpr unsigned int parameter_bit = 0x80000000;
  inline constexpr unsigned int register_bits = 0x70001FFF;
  inline constexpr unsigned int register_number_mask = 0x7FF;
  inline constexpr unsigned int write_mask_shift = 16;
  inline constexpr unsigned int saturate_bit = 1u << 20;
  inline constexpr unsigned int swizzle_shift = 16;
  inline constexpr unsigned int swizzle_xyzw = 0xE4;
  inline constexpr unsigned int swizzle_wwww = 0xFF;

  inline unsigned int
  Length (unsigned int token)
  {
    return (token >> 24) & 0xF;
  }

  inline unsigned int
  RegisterType (unsigned int token)
  {
    return ((token >> 28) & 0x7) | ((token >> 8) & 0x18);
  }

  // Obtain the register index assigned by the shader compiler to a
  // constant with the specified name.
  //
  // One difficulty with identifying the reflection probe sampling
  // instructions by examining the shader bytecode alone is that the
  // sampler register occupied by the reflection probe is a consequence
  // of compiling the particular shader program. There is no reason to
  // expect it to occupy the same register in every permutation of a
  // material shader.
  //
  // Fortunately, the shader compiler includes a constant table in the
  // program, which associates the names appearing in the shader source
  // with the registers assigned to them. We can obtain the information
  // we need directly from this table without having to involve the
  // material system or the Direct3D runtime.
  //
  // The constant table is stored as a comment identified by the
  // four-character code CTAB. The offsets contained in the table are
  // relative to the beginning of the data following this code. Of
  // interest to us are the number of constants and the offset of the
  // array of constant descriptors.
  //
  // Each descriptor occupies 20 bytes and contains the offset of the
  // corresponding constant name, followed by the register set and the
  // index of the first register occupied by the constant.
  //
  // Note that the register index alone doesn't uniquely identify a
  // register in a shader program. The floating-point constants and
  // samplers belong to independently numbered register sets, identified
  // by the values 2 and 3 respectively in the constant table.
  //
  // We require both the name and the register set to agree with what
  // the caller is looking for before returning the register index.
  //
  // @@ We assume the constant table appears among the comments preceding
  //    the first actual instruction, which is the arrangement used in
  //    the stock shader programs we are interested in.
  //
  inline std::optional<unsigned int>
  FindConstant (const unsigned int* program,
                std::size_t size,
                std::string_view name,
                unsigned short set)
  {
    for (std::size_t i (1); i < size && program[i] != end_token;)
    {
      unsigned int token (program[i]);

      if ((token & 0xFFFF) != comment_opcode)
        return std::nullopt;

      std::size_t n ((token >> 16) & 0x7FFF);

      if (n > 0 && i + 1 + n <= size && program[i + 1] == ctab)
      {
        const auto* base (reinterpret_cast<const char*> (program + i + 2));
        std::size_t bytes ((n - 1) * 4);

        auto u32 = [base] (std::size_t o)
        {
          unsigned int v;
          std::memcpy (&v, base + o, 4);
          return v;
        };

        if (bytes < 20)
          return std::nullopt;

        unsigned int count (u32 (12));
        unsigned int info (u32 (16));

        for (unsigned int c (0); c != count; ++c)
        {
          std::size_t e (info + std::size_t (c) * 20);

          if (e + 20 > bytes)
            return std::nullopt;

          unsigned int name_offset (u32 (e));

          unsigned short reg_set, reg_index;
          std::memcpy (&reg_set, base + e + 4, 2);
          std::memcpy (&reg_index, base + e + 6, 2);

          if (name_offset >= bytes || reg_set != set)
            continue;

          std::string_view s (base + name_offset,
                              strnlen (base + name_offset, bytes - name_offset));

          if (s == name)
            return reg_index;
        }

        return std::nullopt;
      }

      i += 1 + n;
    }

    return std::nullopt;
  }

  struct Result
  {
    // The modified program, if we have constructed one.
    //
    // An empty program together with an empty error string indicates
    // that we found no reflection probe sampler in the program and
    // consequently have no modification to make. This is a perfectly
    // valid result since many of the shaders encountered by the caller
    // will have nothing to do with reflection probe sampling.
    //
    // If the program is empty and there is an error, then we have been
    // unable to construct a variant of the supplied program. The caller
    // needs to distinguish this case from the absence of a reflection
    // probe since retaining the original shader may result in incorrect
    // shading.
    //
    std::optional<std::vector<unsigned int>> program;
    std::string error;
    std::size_t samples = 0;
  };

  // Construct a variant of the supplied pixel shader program that can
  // sample an IW3-encoded reflection probe.
  //
  // The scope of the transformation is quite small. Having established
  // the register occupied by the reflection probe sampler, we walk the
  // program one instruction at a time and look for texture sampling
  // instructions whose sampler operand refers to that register.
  //
  // For each such instruction we want to modify the value written to
  // its destination register before the next instruction in the original
  // program has an opportunity to use it. The rest of the program then
  // receives a value decoded according to the IW3 convention without
  // having to know anything about the original encoding of the image.
  //
  // Note that we perform the decode in place. The texture sample has
  // already been written to a register available to us and the decoding
  // calculation only needs the components of that register. There is
  // no need to introduce another temporary register or establish which
  // registers are live at this point in the program.
  //
  // To make this arrangement work, we need to establish that the sampling
  // instruction writes all four components of its result to a temporary
  // register and leaves the sampled values in a form suitable for the
  // decode. If the original instruction discards the alpha component,
  // for example, we have lost the multiplier required to interpret the
  // remaining components.
  //
  // We preserve the original program's comments and instructions,
  // including the constant table. The additional instructions depend
  // only on existing register contents and don't introduce any new
  // externally supplied constants. This leaves the material's existing
  // shader argument bindings applicable to the modified program.
  //
  // If we encounter a sampling arrangement for which we cannot establish
  // these properties, we abandon the transformation and describe the
  // problem to the caller. The partially constructed program is kept
  // local to this function so there is no possibility of the caller
  // inadvertently using it.
  //
  // @@ This is a transformation of the shader programs we know how to
  //    handle, with some checks on the particular assumptions we make
  //    about them. It isn't intended to serve as a general-purpose
  //    Direct3D shader bytecode validator.
  //
  inline Result
  Patch (const unsigned int* program, std::size_t size, Decode decode)
  {
    Result r;

    if (size < 2 || (program[0] & 0xFFFF0000) != 0xFFFF0000 || (program[0] & 0xFFFF) < 0x0300)
    {
      r.error = "is not a ps_3_0 program";
      return r;
    }

    auto probe (FindConstant (program, size, "reflectionProbeSampler", 3));

    if (!probe)
      return r;

    std::vector<unsigned int> out;

    out.reserve (size + 16);
    out.push_back (program[0]);

    std::size_t i (1);
    for (; i < size && program[i] != end_token;)
    {
      unsigned int token (program[i]);

      if ((token & 0xFFFF) == comment_opcode)
      {
        std::size_t n ((token >> 16) & 0x7FFF);

        if (i + 1 + n > size)
        {
          r.error = "has a comment running past the program";
          return r;
        }

        out.insert (out.end (), program + i, program + i + 1 + n);
        i += 1 + n;
        continue;
      }

      std::size_t n (Length (token));

      if (i + n >= size)
      {
        r.error = "has an instruction running past the program";
        return r;
      }

      out.insert (out.end (), program + i, program + i + 1 + n);

      unsigned int opcode (token & 0xFFFF);

      bool sample ((opcode == texldl_opcode || opcode == tex_opcode || opcode == texldd_opcode) &&
                   n >= 3 &&
                   RegisterType (program[i + 3]) == 10 &&
                   (program[i + 3] & register_number_mask) == *probe);

      if (sample)
      {
        unsigned int destination (program[i + 1]);

        if (RegisterType (destination) != 0)
        {
          r.error = "samples the reflection probe into a register that isn't temporary";
          return r;
        }

        if (((destination >> write_mask_shift) & 0xF) != 0xF)
        {
          r.error = "doesn't keep the alpha of the reflection probe sample";
          return r;
        }

        // There are several modifiers that can appear in the destination
        // parameter of the sampling instruction. We need to distinguish
        // those that provide the device with information about how the
        // calculation may be performed from those that explicitly alter
        // the value written to the register.
        //
        // The partial precision modifier (_pp) and centroid flag don't
        // describe arithmetic operations that we would need to account
        // for in our decoding calculation. A saturation modifier or a
        // destination shift, on the other hand, can change the components
        // on which the decode is subsequently going to operate.
        //
        // Since we insert the decoding instructions after the sampling
        // instruction has executed, such an operation would already have
        // taken place by the time we gained access to its result. In the
        // case of saturation we may have permanently lost some of the
        // information contained in the sampled value.
        //
        // The programs for which this transformation was written don't
        // require us to deal with such an arrangement, so for now we
        // refuse to construct a variant if we encounter one.
        //
        if ((destination & (saturate_bit | 0x0F000000)) != 0)
        {
          r.error = "modifies the reflection probe sample as it writes it";
          return r;
        }

        unsigned int reg (parameter_bit | (destination & register_bits));
        unsigned int rgb (reg | (0x7u << write_mask_shift));
        unsigned int xyzw (reg | (swizzle_xyzw << swizzle_shift));
        unsigned int wwww (reg | (swizzle_wwww << swizzle_shift));

        // The first part of the decode is common to both shader families:
        // multiply each RGB component of the sampled value by its alpha
        // component.
        //
        // Assuming the sample was written to temporary register rN, the
        // instruction we want to emit is:
        //
        //   mul rN.xyz, rN.xyzw, rN.wwww
        //
        // The second source operand refers to the same register as the
        // first, with its fourth component replicated across all four
        // components by means of the source swizzle. This gives us the
        // required multiplication using a single instruction.
        //
        // Note that the destination write mask only permits us to modify
        // the RGB components. The alpha component retains the value
        // produced by the texture sampling instruction. Apart from
        // accurately describing the operation performed by IW3, this
        // avoids needlessly changing a component that may still be used
        // by the remainder of the original program.
        //
        out.insert (out.end (), {mul_opcode | (3u << 24), rgb, xyzw, wwww});

        // For water materials we need to multiply the RGB value obtained
        // above by four and saturate the result.
        //
        // The obvious way to express this in shader assembly would be
        // something along the lines of:
        //
        //   mul_sat rN.xyz, rN, cM.x
        //
        // With the corresponding component of cM containing 4.0. To
        // emit this instruction we would need to find an existing
        // constant with the required value or arrange for another
        // constant register to be made available to the program.
        //
        // There is a simpler way to obtain the same result using only
        // the contents of the register we already have:
        //
        //   add     rN.xyz, rN, rN
        //   add_sat rN.xyz, rN, rN
        //
        // Multiplication by four amounts to two doublings. For the
        // finite, non-negative floating-point values obtained from
        // these probe samples, each doubling can be represented exactly
        // within the range we are dealing with.
        //
        // We apply the saturation modifier to the second addition so
        // that the constraint to the normalized colour range takes
        // place after the complete scaling operation, as it does in
        // the original water shader.
        //
        // This arrangement allows us to reproduce the calculation
        // without having to allocate another constant register or
        // modify the shader's constant table. As with the first part
        // of the decode, the alpha component remains untouched.
        //
        if (decode == Decode::water)
        {
          out.insert (out.end (), {add_opcode | (3u << 24), rgb, xyzw, xyzw});
          out.insert (out.end (), {add_opcode | (3u << 24), rgb | saturate_bit, xyzw, xyzw});
        }

        ++r.samples;
      }

      i += 1 + n;
    }

    if (i >= size)
    {
      r.error = "has no end token";
      return r;
    }

    if (r.samples == 0)
    {
      r.error = "declares the reflection probe sampler but never samples it";
      return r;
    }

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
