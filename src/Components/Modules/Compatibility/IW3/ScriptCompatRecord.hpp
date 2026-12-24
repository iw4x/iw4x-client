#pragma once

#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Components::ScriptCompatRecord
{
  inline constexpr std::string_view prefix = "iw4x/compatibility/iw3/script/";
  inline constexpr std::string_view header = "iw4x script compatibility 1";

  struct Record
  {
    bool iw3_character_sets = false;
    bool iw3_destructibles = false;

    std::vector<std::string> unsupported_gameplay;
    std::vector<std::string> unsupported_renderer;
  };

  inline std::string
  Name (std::string_view map)
  {
    return std::string (prefix) + std::string (map);
  }

  inline std::optional<std::string>
  Parse (std::string_view text, Record& record)
  {
    record = Record ();

    std::vector<std::string_view> lines;
    while (!text.empty ())
    {
      auto n (text.find ('\n'));
      auto l (text.substr (0, n));

      if (!l.empty () && l.back () == '\r')
        l.remove_suffix (1);

      if (!l.empty ())
        lines.push_back (l);

      text = n == std::string_view::npos ? std::string_view () : text.substr (n + 1);
    }

    if (lines.empty () || lines[0] != header)
      return std::format ("it doesn't start with \"{}\"", header);

    Record r;
    for (std::size_t i (1); i != lines.size (); ++i)
    {
      std::vector<std::string_view> words;
      for (auto l (lines[i]); !l.empty (); )
      {
        auto n (l.find (' '));
        if (n != 0)
          words.push_back (l.substr (0, n));

        l = n == std::string_view::npos ? std::string_view () : l.substr (n + 1);
      }

      if (words.size () < 2 || (words[0] != "renderer" && words[0] != "gameplay"))
        return std::format ("line {} (\"{}\") doesn't name a side and a capability", i + 1, lines[i]);

      bool* known (nullptr);
      if (words[0] == "gameplay" && words[1] == "iw3_character_sets")
        known = &r.iw3_character_sets;
      else if (words[0] == "gameplay" && words[1] == "iw3_destructibles")
        known = &r.iw3_destructibles;

      if (known != nullptr)
      {
        if (words.size () != 2)
          return std::format ("line {} (\"{}\") has arguments", i + 1, lines[i]);

        if (*known)
          return std::format ("line {} (\"{}\") repeats a capability", i + 1, lines[i]);

        *known = true;
        continue;
      }

      (words[0] == "renderer" ? r.unsupported_renderer : r.unsupported_gameplay).emplace_back (lines[i]);
    }

    record = std::move (r);
    return std::nullopt;
  }
}
