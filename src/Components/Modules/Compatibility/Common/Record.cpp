#include "Record.hpp"

#include <algorithm>
#include <cstring>

namespace Components::Common
{
  namespace
  {
    std::vector<std::string_view>
    split (std::string_view text, char separator)
    {
      std::vector<std::string_view> r;

      while (!text.empty ())
      {
        std::size_t n (text.find (separator));
        std::string_view s (text.substr (0, n));

        if (separator == '\n' && !s.empty () && s.back () == '\r')
          s.remove_suffix (1);

        if (!s.empty ())
          r.push_back (s);

        text = n == std::string_view::npos ? std::string_view () : text.substr (n + 1);
      }

      return r;
    }

  }

  void
  KeepUnsupported (const RecordLine& l,
                   std::vector<std::string>& gameplay,
                   std::vector<std::string>& renderer)
  {
    (l.side == "gameplay" ? gameplay : renderer).emplace_back (l.text);
  }

  bool RecordLine::
  Names (std::string_view s, std::string_view c) const
  {
    return side == s && capability == c;
  }

  std::string RecordLine::
  Error (std::string_view what) const
  {
    return std::format ("line {} (\"{}\") {}", number, text, what);
  }

  std::optional<std::string> RecordLine::
  Set (bool& flag) const
  {
    if (!arguments.empty ())
      return Error ("has arguments");

    if (flag)
      return Error ("repeats a capability");

    flag = true;
    return std::nullopt;
  }

  std::optional<std::string>
  ReadRecord (std::string_view text,
              std::string_view header,
              std::initializer_list<std::string_view> sides,
              std::vector<RecordLine>& lines)
  {
    lines.clear ();

    std::vector<std::string_view> ls (split (text, '\n'));

    if (ls.empty () || ls.front () != header)
      return std::format ("it doesn't start with \"{}\"", header);

    for (std::size_t i (1); i != ls.size (); ++i)
    {
      std::vector<std::string_view> words (split (ls[i], ' '));

      RecordLine l {i + 1, ls[i], {}, {}, {}};

      if (words.size () < 2 || std::ranges::find (sides, words[0]) == sides.end ())
        return l.Error ("doesn't name a side and a capability");

      l.side = words[0];
      l.capability = words[1];
      l.arguments.assign (words.begin () + 2, words.end ());

      lines.push_back (std::move (l));
    }

    return std::nullopt;
  }

  std::optional<std::string>
  FindRawFile (const std::string& name)
  {
    const Game::XAssetEntry* e (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_RAWFILE, name.c_str ()));

    if (e == nullptr || e->asset.header.rawfile == nullptr)
      return std::nullopt;

    return ReadRawFile (*e->asset.header.rawfile);
  }

  std::string
  ReadRawFile (const Game::RawFile& rawfile)
  {
    auto* f (const_cast<Game::RawFile*> (&rawfile));
    int n (Game::DB_GetRawFileLen (f));

    if (n <= 0)
      return {};

    std::string r (static_cast<std::size_t> (n), '\0');
    Game::DB_GetRawBuffer (f, r.data (), n);
    r.resize (std::strlen (r.c_str ()));

    return r;
  }
}
