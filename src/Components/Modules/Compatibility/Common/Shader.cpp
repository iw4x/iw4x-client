#include "Shader.hpp"

#include <cstring>

namespace Components::Common::Shader
{
  namespace
  {
    constexpr std::size_t ctab_header_size = 20;
    constexpr std::size_t ctab_constant_size = 20;

    template <typename T>
      requires std::is_trivially_copyable_v<T>
    T
    read (const char* base, std::size_t offset)
    {
      T r;
      std::memcpy (&r, base + offset, sizeof (T));
      return r;
    }
  }

  std::optional<std::string>
  Parse (const unsigned int* program, std::size_t size, Program& r)
  {
    r = Program ();

    if (!PixelShader30 (program, size))
      return "is not a ps_3_0 program";

    std::size_t i (1);

    while (i < size && program[i] != end_token)
    {
      unsigned int token (program[i]);

      if (Opcode (token) == comment_opcode)
      {
        std::size_t n (CommentLength (token));

        if (i + 1 + n > size)
          return "has a comment running past the program";

        i += 1 + n;
        continue;
      }

      std::size_t n (InstructionLength (token));

      if (i + n >= size)
        return "has an instruction running past the program";

      if (r.first == 0)
        r.first = i;

      r.instructions.push_back (Instruction {i, Opcode (token), n});
      i += 1 + n;
    }

    if (i >= size)
      return "has no end token";

    r.end = i;
    return std::nullopt;
  }

  std::optional<std::vector<Constant>>
  Constants (const unsigned int* program, std::size_t size)
  {
    for (std::size_t i (1); i < size && Opcode (program[i]) == comment_opcode; )
    {
      std::size_t n (CommentLength (program[i]));

      if (i + 1 + n > size)
        return std::nullopt;

      if (n == 0 || program[i + 1] != ctab)
      {
        i += 1 + n;
        continue;
      }

      const char* base (reinterpret_cast<const char*> (program + i + 2));
      std::size_t bytes ((n - 1) * sizeof (unsigned int));

      if (bytes < ctab_header_size)
        return std::nullopt;

      unsigned int count (read<unsigned int> (base, 12));
      std::size_t info (read<unsigned int> (base, 16));

      std::vector<Constant> r;

      for (unsigned int c (0); c != count; ++c)
      {
        std::size_t e (info + static_cast<std::size_t> (c) * ctab_constant_size);

        if (e + ctab_constant_size > bytes)
          return std::nullopt;

        std::size_t name (read<unsigned int> (base, e));

        r.push_back (Constant {name < bytes
                               ? std::string_view (base + name, strnlen (base + name, bytes - name))
                               : std::string_view (),
                               read<unsigned short> (base, e + 4),
                               read<unsigned short> (base, e + 6),
                               read<unsigned short> (base, e + 8)});
      }

      return r;
    }

    return std::vector<Constant> ();
  }

  std::optional<unsigned int>
  FindConstant (const unsigned int* program, std::size_t size, std::string_view name, unsigned int set)
  {
    std::optional<std::vector<Constant>> cs (Constants (program, size));

    if (!cs)
      return std::nullopt;

    for (const Constant& c: *cs)
    {
      if (c.set == set && c.name == name)
        return c.index;
    }

    return std::nullopt;
  }
}
