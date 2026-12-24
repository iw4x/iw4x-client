#pragma once

#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Components::WeaponCompatRecord
{
  inline constexpr std::string_view prefix = "iw4x/compatibility/iw3/weapon/";
  inline constexpr std::string_view header = "iw4x weapon compatibility 2";

  struct Tracer
  {
    float chance;
    float first_person_chance;
  };

  struct Record
  {
    bool iw3_dropped_clip = false;
    std::optional<Tracer> iw3_tracer;
    bool iw3_missile_fire = false;
    bool iw3_stickiness = false;
    bool iw3_ads_crosshair = false;
    bool iw3_hide_tags = false;

    std::vector<std::string> unsupported_gameplay;
    std::vector<std::string> unsupported_renderer;
  };

  inline bool
  ParseChance(std::string_view s, float& r)
  {
    const auto* e (s.data () + s.size ());
    auto [p, ec] = std::from_chars (s.data (), e, r);
    return ec == std::errc () && p == e && r >= 0.0f && r <= 1.0f;
  }

  inline std::optional<std::string>
  Parse(std::string_view text, Record& record)
  {
    record = Record ();

    std::vector<std::string_view> lines;
    while (!text.empty ())
    {
      auto n (text.find ('\n'));
      auto l (text.substr (0, n));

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

      auto bad ([&lines, i] ()
      {
        return std::format ("line {} (\"{}\") is invalid", i + 1, lines[i]);
      });

      if (words.size () < 2)
        return bad ();

      bool gameplay (words[0] == "gameplay");
      if (!gameplay && words[0] != "renderer")
        return bad ();

      if (words[1] == "iw3_dropped_clip")
      {
        if (!gameplay || words.size () != 2 || r.iw3_dropped_clip)
          return bad ();

        r.iw3_dropped_clip = true;
        continue;
      }

      if (words[1] == "iw3_missile_fire")
      {
        if (!gameplay || words.size () != 2 || r.iw3_missile_fire)
          return bad ();

        r.iw3_missile_fire = true;
        continue;
      }

      if (words[1] == "iw3_stickiness")
      {
        if (!gameplay || words.size () != 2 || r.iw3_stickiness)
          return bad ();

        r.iw3_stickiness = true;
        continue;
      }

      if (words[1] == "iw3_ads_crosshair")
      {
        if (gameplay || words.size () != 2 || r.iw3_ads_crosshair)
          return bad ();

        r.iw3_ads_crosshair = true;
        continue;
      }

      if (words[1] == "iw3_hide_tags")
      {
        if (gameplay || words.size () != 2 || r.iw3_hide_tags)
          return bad ();

        r.iw3_hide_tags = true;
        continue;
      }

      if (words[1] == "iw3_tracer")
      {
        Tracer t;
        if (gameplay || words.size () != 4 || r.iw3_tracer ||
            !ParseChance (words[2], t.chance) ||
            !ParseChance (words[3], t.first_person_chance))
          return bad ();

        r.iw3_tracer = t;
        continue;
      }

      // Presumably this is a capability introduced by a newer version of
      // the converter than the one this implementation knows about. We
      // still know which side is supposed to implement it and this is
      // sufficient information for us to finish reading the record.
      //
      // The reason we keep the original line here is that whoever ends up
      // acting on the record may need to account for our inability to
      // reproduce this particular aspect of the weapon's behaviour (see
      // WeaponCompat). For example, the implications of an unsupported
      // capability may be quite different depending on whether it affects
      // gameplay or merely how the weapon is drawn.
      //
      // @@ Note that at this point we have no way of distinguishing a
      // capability we don't yet know about from a misspelled one.
      //
      (gameplay ? r.unsupported_gameplay : r.unsupported_renderer).emplace_back (lines[i]);
    }

    record = r;
    return std::nullopt;
  }

  // Determine whether we need to skip the part of the missile impact
  // handling that would ordinarily attach the projectile to the entity
  // it has hit.
  //
  // There is a somewhat peculiar difference in the way IW3 handles this
  // case for clients. For a projectile with non-zero stickiness, hitting
  // a client results in the projectile being left where the impact took
  // place (see the branch at iw3mp 0x4BEC85). IW4 goes through the same
  // attachment code for a client as it does for other entities, allowing
  // the projectile to subsequently move with the client (see iw4x.exe
  // 0x14016F7C6).
  //
  // Note that the entity number is sufficient for making this distinction
  // since the first clients entries in the entity array are reserved for
  // clients. We only need to interfere with the attachment of a projectile
  // that would otherwise stick to such an entity. The rest of the impact
  // handling can proceed as it normally would in IW4.
  //
  inline bool
  IW3SkipsStick(int stickiness, unsigned int entity, unsigned int clients)
  {
    return stickiness != 0 && entity < clients;
  }

  // Calculate how far along we are in the crosshair's ADS fade, with 0
  // corresponding to the beginning of the fade and 1 to the weapon being
  // fully in ADS.
  //
  // The somewhat non-obvious part here is that the ADS fraction describes
  // the progress of the entire weapon transition, of which the crosshair
  // fade occupies only a portion. IW3 starts fading the crosshair once
  // the ADS fraction reaches 1 - in_fraction when going into ADS (see
  // iw3mp 0x42F1B0). On the way out we have much the same arrangement
  // except that we have to use out_fraction to establish where, in terms
  // of the ADS fraction, the fade is supposed to end.
  //
  // So what we do here is establish the lower bound of the interval in
  // which the fade takes place and express the distance from that bound
  // as a fraction of the interval's length. For any part of the weapon
  // transition outside this interval the result is simply 0.
  //
  // Note that IW4 already does the equivalent calculation for the
  // crosshair's alpha (see iw4x.exe 0x1400A97B7). What we are interested
  // in here is obtaining that same fraction for use in reproducing the
  // position of the IW3 crosshair over the course of the transition.
  //
  // @@ We assume that the ADS fraction and the weapon's fade fractions
  //    are in the range [0, 1], as they are expected to be by the game's
  //    own calculation.
  //
  inline float
  IW3AdsCrosshairFraction(float ads, bool in, float in_fraction, float out_fraction)
  {
    float x (in ? in_fraction : out_fraction);
    float d (ads - (1.0f - x));
    return d > 0.0f ? d / x : 0.0f;
  }

  // Reproduce the downward displacement of the crosshair that IW3 applies
  // as part of the weapon's ADS transition. The displacement follows the
  // crosshair fade and is derived from the pitch of the view, which is
  // why we need the fraction calculated by IW3AdsCrosshairFraction()
  // above.
  //
  // The question here is how to express this displacement in terms of
  // IW4's cg_crosshairVerticalOffset. The latter is expressed as a fraction
  // of half the screen height, with positive values moving the crosshair
  // upwards. The displacement we get from the pitch, on the other hand,
  // is in view projection space.
  //
  // Taking the tangent of the pitch (after converting it from degrees to
  // radians) gives us the vertical displacement at unit depth. At that
  // same depth, half the vertical extent of the view is represented by
  // the tangent of half the vertical field of view. Dividing the former
  // by the latter gives us the displacement in the units expected by
  // cg_crosshairVerticalOffset.
  //
  // We subtract the resulting fraction from the existing offset to account
  // for its direction. Note that we retain whatever offset the caller
  // would have used in IW4 in the absence of this compatibility behaviour.
  // In particular, prior to the beginning of the crosshair fade there is
  // nothing for us to adjust.
  //
  inline float
  IW3AdsCrosshairOffset(float offset, float pitch, float f, float tan_half_fov_y)
  {
    if (f <= 0.0f)
      return offset;

    return offset - std::tan (pitch * 0.0174532925f) * f / tan_half_fov_y;
  }

  // Determine whether IW3 would have drawn a tracer for a shot with the
  // specified probability. IW3 obtains a random integer from the CRT
  // rand() implementation and compares it, as a floating-point value, to
  // the probability multiplied by 32768 (see the uses of cg_tracerchance
  // and cg_firstPersonTracerChance at iw3mp 0x455030 and 0x452F20).
  //
  // Note that the multiplier here is one greater than RAND_MAX in the
  // CRT used by IW3. There are 32768 possible outcomes of the call to
  // rand(), including zero, and the comparison is strictly less than.
  // As a result, a probability of 1 admits every possible outcome of
  // the random number generation and a probability of 0 admits none.
  //
  // We reproduce the floating-point comparison here since apparently
  // even the rounding behaviour for probabilities that fall between two
  // adjacent integer outcomes is part of the original tracer selection
  // mechanism.
  //
  // For our purposes there is no particular reason for this function to
  // concern itself with obtaining the random number. We take it as an
  // argument with the expectation that it has the same range as the
  // corresponding rand() result in IW3.
  //
  inline bool
  IW3TracerDrawn(float chance, int r)
  {
    if (chance <= 0.0f)
      return false;

    return static_cast<float> (r) < chance * 32768.0f;
  }

  // Determine whether we have sufficient information in the compatibility
  // record to take over the selection of a tracer for this shot and, if
  // so, whether a tracer should actually be drawn.
  //
  // Note that the absence of an IW3 tracer capability in the record
  // conveys no information about whether the weapon is supposed to draw
  // tracers. It simply means that we have no IW3-specific behaviour to
  // reproduce for this weapon. We communicate this to the caller by
  // returning nullopt, leaving the selection to the existing IW4 code.
  // A result containing false, in comparison, means that we have made
  // the selection on behalf of IW3 and that no tracer is to be drawn.
  //
  // IW3 makes the distinction between a shot originating from the local
  // player's predicted weapon fire and one originating elsewhere by
  // giving each a separate tracer probability. The probabilities aren't
  // related in any particular way (one could, for example, be zero),
  // so it is sufficient for us to establish which of the two cases we
  // are dealing with before passing the corresponding probability to
  // IW3TracerDrawn().
  //
  inline std::optional<bool>
  SelectTracer(const std::optional<Record>& record, bool predicted, int r)
  {
    if (!record || !record->iw3_tracer)
      return std::nullopt;

    const Tracer& t (*record->iw3_tracer);
    return IW3TracerDrawn (predicted ? t.first_person_chance : t.chance, r);
  }
}
