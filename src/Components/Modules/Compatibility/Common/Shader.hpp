#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Components::Common::Shader
{
  constexpr unsigned int end_token = 0x0000FFFF;
  constexpr unsigned int ctab = 0x42415443;

  constexpr unsigned int mov_opcode = 1;
  constexpr unsigned int add_opcode = 2;
  constexpr unsigned int mad_opcode = 4;
  constexpr unsigned int mul_opcode = 5;
  constexpr unsigned int rcp_opcode = 6;
  constexpr unsigned int max_opcode = 11;
  constexpr unsigned int lrp_opcode = 18;
  constexpr unsigned int dcl_opcode = 31;
  constexpr unsigned int pow_opcode = 32;
  constexpr unsigned int defb_opcode = 47;
  constexpr unsigned int defi_opcode = 48;
  constexpr unsigned int tex_opcode = 66;
  constexpr unsigned int def_opcode = 81;
  constexpr unsigned int cmp_opcode = 88;
  constexpr unsigned int texldd_opcode = 93;
  constexpr unsigned int texldl_opcode = 95;
  constexpr unsigned int comment_opcode = 0xFFFE;

  constexpr unsigned int temp_register = 0;
  constexpr unsigned int input_register = 1;
  constexpr unsigned int const_register = 2;
  constexpr unsigned int color_out_register = 8;
  constexpr unsigned int sampler_register = 10;

  constexpr unsigned int bool_set = 1;
  constexpr unsigned int float4_set = 2;
  constexpr unsigned int sampler_set = 3;

  constexpr unsigned int parameter_bit = 0x80000000;
  constexpr unsigned int register_bits = 0x70001FFF;
  constexpr unsigned int register_number_mask = 0x7FF;
  constexpr unsigned int relative_bit = 1u << 13;
  constexpr unsigned int modifier_mask = 0x0F000000;
  constexpr unsigned int negate_modifier = 1u << 24;
  constexpr unsigned int saturate_bit = 1u << 20;
  constexpr unsigned int write_mask_shift = 16;
  constexpr unsigned int swizzle_shift = 16;
  constexpr unsigned int swizzle_xyzw = 0xE4;
  constexpr unsigned int swizzle_wwww = 0xFF;

  struct Instruction
  {
    std::size_t offset;
    unsigned int opcode;
    std::size_t length;
  };

  struct Program
  {
    std::vector<Instruction> instructions;
    std::size_t first = 0;
    std::size_t end = 0;
  };

  struct Constant
  {
    std::string_view name;
    unsigned int set;
    unsigned int index;
    unsigned int count;
  };

  struct Result
  {
    std::optional<std::vector<unsigned int>> program;
    std::string error;
  };

  constexpr unsigned int
  Opcode (unsigned int token)
  {
    return token & 0xFFFF;
  }

  constexpr std::size_t
  InstructionLength (unsigned int token)
  {
    return (token >> 24) & 0xF;
  }

  constexpr std::size_t
  CommentLength (unsigned int token)
  {
    return (token >> 16) & 0x7FFF;
  }

  constexpr unsigned int
  RegisterType (unsigned int token)
  {
    return ((token >> 28) & 0x7) | ((token >> 8) & 0x18);
  }

  constexpr unsigned int
  RegisterNumber (unsigned int token)
  {
    return token & register_number_mask;
  }

  constexpr unsigned int
  WriteMask (unsigned int token)
  {
    return (token >> write_mask_shift) & 0xF;
  }

  constexpr unsigned int
  Swizzle (unsigned int token)
  {
    return (token >> swizzle_shift) & 0xFF;
  }

  constexpr unsigned int
  Op (unsigned int opcode, unsigned int length)
  {
    return opcode | (length << 24);
  }

  constexpr bool
  PixelShader30 (const unsigned int* program, std::size_t size)
  {
    return size >= 2 && (program[0] & 0xFFFF0000) == 0xFFFF0000 && (program[0] & 0xFFFF) >= 0x0300;
  }

  std::optional<std::string>
  Parse (const unsigned int* program, std::size_t size, Program& result);

  std::optional<std::vector<Constant>>
  Constants (const unsigned int* program, std::size_t size);

  std::optional<unsigned int>
  FindConstant (const unsigned int* program, std::size_t size, std::string_view name, unsigned int set);
}
