#include "Record.hpp"
#include "ScriptRecord.hpp"
#include "SoundRecord.hpp"
#include "WeaponRecord.hpp"
#include "WorldRecord.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>

namespace Components::IW3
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

    void
    keep_unsupported (const RecordLine& l,
                      std::vector<std::string>& gameplay,
                      std::vector<std::string>& renderer)
    {
      (l.side == "gameplay" ? gameplay : renderer).emplace_back (l.text);
    }

    bool
    parse_chance (std::string_view s, float& r)
    {
      const char* e (s.data () + s.size ());
      auto [p, ec] (std::from_chars (s.data (), e, r));
      return ec == std::errc () && p == e && r >= 0.0f && r <= 1.0f;
    }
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

  std::optional<std::string> SoundRecord::
  Parse (std::string_view text, SoundRecord& record)
  {
    std::vector<RecordLine> lines;

    if (auto e = ReadRecord (text, header, {"playback"}, lines))
      return e;

    SoundRecord r;

    for (const RecordLine& l: lines)
    {
      if (l.Names ("playback", "iw3_pitch"))
      {
        if (auto e = l.Set (r.pitch))
          return e;
      }
      else
        r.unsupported_playback.emplace_back (l.text);
    }

    record = std::move (r);
    return std::nullopt;
  }

  std::optional<std::string> ScriptRecord::
  Parse (std::string_view text, ScriptRecord& record)
  {
    std::vector<RecordLine> lines;

    if (auto e = ReadRecord (text, header, {"gameplay", "renderer"}, lines))
      return e;

    ScriptRecord r;

    for (const RecordLine& l: lines)
    {
      bool* flag (l.Names ("gameplay", "iw3_character_sets")    ? &r.character_sets    :
                  l.Names ("gameplay", "iw3_destructibles")     ? &r.destructibles     :
                  l.Names ("gameplay", "iw3_oldschool_pickups") ? &r.oldschool_pickups :
                  l.Names ("gameplay", "iw3_global_effects")    ? &r.global_effects    :
                                                                  nullptr);

      if (flag == nullptr)
        keep_unsupported (l, r.unsupported_gameplay, r.unsupported_renderer);
      else if (auto e = l.Set (*flag))
        return e;
    }

    record = std::move (r);
    return std::nullopt;
  }

  std::optional<std::string> WorldRecord::
  Parse (std::string_view text, WorldRecord& record)
  {
    std::vector<RecordLine> lines;

    if (auto e = ReadRecord (text, header, {"gameplay", "renderer"}, lines))
      return e;

    WorldRecord r;

    for (const RecordLine& l: lines)
    {
      if (l.Names ("renderer", "iw3_gamma_blend"))
      {
        if (l.arguments.size () != 1)
          return l.Error ("doesn't name one material");

        std::string m (l.arguments.front ());

        if (std::ranges::find (r.gamma_blend, m) != r.gamma_blend.end ())
          return l.Error ("repeats a material");

        r.gamma_blend.push_back (std::move (m));
        continue;
      }

      bool* flag (l.Names ("renderer", "iw3_reflection_probes") ? &r.reflection_probes :
                  l.Names ("renderer", "iw3_fog_blend")         ? &r.fog_blend         :
                  l.Names ("renderer", "iw3_glow")              ? &r.glow              :
                                                                  nullptr);

      if (flag == nullptr)
        keep_unsupported (l, r.unsupported_gameplay, r.unsupported_renderer);
      else if (auto e = l.Set (*flag))
        return e;
    }

    record = std::move (r);
    return std::nullopt;
  }

  std::optional<std::string> WeaponRecord::
  Parse (std::string_view text, WeaponRecord& record)
  {
    std::vector<RecordLine> lines;

    if (auto e = ReadRecord (text, header, {"gameplay", "renderer"}, lines))
      return e;

    WeaponRecord r;

    for (const RecordLine& l: lines)
    {
      if (l.Names ("renderer", "iw3_tracer"))
      {
        Tracer t;

        if (l.arguments.size () != 2                         ||
            !parse_chance (l.arguments[0], t.chance)         ||
            !parse_chance (l.arguments[1], t.first_person_chance))
          return l.Error ("doesn't give two chances between 0 and 1");

        if (r.tracer)
          return l.Error ("repeats a capability");

        r.tracer = t;
        continue;
      }

      bool* flag (l.Names ("gameplay", "iw3_dropped_clip")  ? &r.dropped_clip  :
                  l.Names ("gameplay", "iw3_missile_fire")  ? &r.missile_fire  :
                  l.Names ("gameplay", "iw3_stickiness")    ? &r.stickiness    :
                  l.Names ("gameplay", "iw3_turret_use")    ? &r.turret_use    :
                  l.Names ("renderer", "iw3_ads_crosshair") ? &r.ads_crosshair :
                  l.Names ("renderer", "iw3_hide_tags")     ? &r.hide_tags     :
                                                              nullptr);

      if (flag == nullptr)
        keep_unsupported (l, r.unsupported_gameplay, r.unsupported_renderer);
      else if (auto e = l.Set (*flag))
        return e;
    }

    record = std::move (r);
    return std::nullopt;
  }
}
