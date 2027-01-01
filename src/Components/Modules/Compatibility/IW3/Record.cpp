#include "ScriptRecord.hpp"
#include "SoundRecord.hpp"
#include "WeaponRecord.hpp"
#include "WorldRecord.hpp"

#include <charconv>

namespace Components::IW3
{
  namespace
  {
    bool
    parse_chance (std::string_view s, float& r)
    {
      const char* e (s.data () + s.size ());
      auto [p, ec] (std::from_chars (s.data (), e, r));
      return ec == std::errc () && p == e && r >= 0.0f && r <= 1.0f;
    }
  }

  std::optional<std::string> SoundRecord::
  Parse (std::string_view text, SoundRecord& record)
  {
    std::vector<Common::RecordLine> lines;

    if (auto e = Common::ReadRecord (text, header, {"playback"}, lines))
      return e;

    SoundRecord r;

    for (const Common::RecordLine& l: lines)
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
    std::vector<Common::RecordLine> lines;

    if (auto e = Common::ReadRecord (text, header, {"gameplay", "renderer"}, lines))
      return e;

    ScriptRecord r;

    for (const Common::RecordLine& l: lines)
    {
      bool* flag (l.Names ("gameplay", "iw3_character_sets")    ? &r.character_sets    :
                  l.Names ("gameplay", "iw3_destructibles")     ? &r.destructibles     :
                  l.Names ("gameplay", "iw3_oldschool_pickups") ? &r.oldschool_pickups :
                  l.Names ("gameplay", "iw3_global_effects")    ? &r.global_effects    :
                                                                  nullptr);

      if (flag == nullptr)
        Common::KeepUnsupported (l, r.unsupported_gameplay, r.unsupported_renderer);
      else if (auto e = l.Set (*flag))
        return e;
    }

    record = std::move (r);
    return std::nullopt;
  }

  std::optional<std::string> WorldRecord::
  Parse (std::string_view text, WorldRecord& record)
  {
    std::vector<Common::RecordLine> lines;

    if (auto e = Common::ReadRecord (text, header, {"gameplay", "renderer"}, lines))
      return e;

    WorldRecord r;

    for (const Common::RecordLine& l: lines)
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
        Common::KeepUnsupported (l, r.unsupported_gameplay, r.unsupported_renderer);
      else if (auto e = l.Set (*flag))
        return e;
    }

    record = std::move (r);
    return std::nullopt;
  }

  std::optional<std::string> WeaponRecord::
  Parse (std::string_view text, WeaponRecord& record)
  {
    std::vector<Common::RecordLine> lines;

    if (auto e = Common::ReadRecord (text, header, {"gameplay", "renderer"}, lines))
      return e;

    WeaponRecord r;

    for (const Common::RecordLine& l: lines)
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
        Common::KeepUnsupported (l, r.unsupported_gameplay, r.unsupported_renderer);
      else if (auto e = l.Set (*flag))
        return e;
    }

    record = std::move (r);
    return std::nullopt;
  }
}
