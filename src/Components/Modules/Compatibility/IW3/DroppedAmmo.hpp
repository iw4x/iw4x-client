#pragma once

namespace Components
{
  // Account for the difference between the IW3 and IW4 rules for
  // determining the amount of ammunition in the clip of a weapon dropped
  // on death or as a result of switching weapons.
  //
  // In IW4 the weapon definition specifies a range of percentages
  // (ammoDropClipPercentMin and ammoDropClipPercentMax) from which the
  // game draws a random value. The amount of ammunition in the dropped
  // clip is then obtained by applying this percentage to the weapon's
  // clip size and rounding the result.
  //
  // IW3 expresses this operation directly in terms of the number of
  // rounds in the clip, drawing a uniformly distributed integer between
  // zero and the weapon's clip size, inclusive.
  //
  // There is a subtle difference between the distributions produced by
  // these two arrangements. In particular, setting the IW4 percentage
  // range to cover the entire clip doesn't necessarily give every
  // possible ammunition count the same probability of being selected.
  // The conversion from percentages to integer ammunition counts
  // introduces rounding, the effect of which depends on the clip size.
  //
  // For most clip sizes there is no combination of the two percentage
  // fields that reproduces the distribution obtained in IW3. This is
  // one of the cases where the converter needs some assistance from
  // the runtime to preserve the behaviour of the original weapon.
  //
  // We provide for this by means of the iw3_dropped_clip capability in
  // the weapon's compatibility record (see WeaponCompat). For weapons
  // requesting this capability, we arrange for the server to determine
  // the dropped clip amount according to the IW3 rule. The remaining
  // weapons continue to use the original IW4 function.
  //
  // Note that the converter still needs to supply values for the two
  // percentage fields when constructing the IW4 weapon definition. It
  // uses the range from 0 to 100, which gives a reasonably close
  // approximation of the IW3 behaviour if the weapon ends up being
  // used by a server without this compatibility mechanism. We make no
  // claim about the equivalence of the resulting distributions in that
  // case.
  //
  class DroppedAmmo : public Component
  {
  public:
    DroppedAmmo();

    // Establish whether the converter has requested the IW3 dropped
    // clip behaviour for this weapon.
    //
    // Note that we determine this from the weapon's compatibility record.
    // There is nothing particularly IW3-specific about a weapon with
    // drop percentages ranging from 0 to 100, so the values in the
    // weapon definition alone are insufficient to make this distinction.
    //
    static bool
    IW3Clip(const Game::WeaponDef& def);

    // Determine the number of rounds IW3 would place in the dropped
    // clip, using next to obtain the random value required by the
    // calculation.
    //
    // One peculiarity of the IW3 implementation is its treatment of a
    // weapon whose clip can hold a single round. Such a weapon always
    // drops with one round in the clip and the game doesn't obtain a
    // random value in this case.
    //
    // The absence of the random draw matters as well since obtaining an
    // otherwise unnecessary random value would advance the state of the
    // generator used by the caller. We preserve this aspect of the
    // original behaviour as part of reproducing the ammunition selection
    // rule.
    //
    // We take the function that supplies the random value as an argument
    // so that the calculation doesn't have to concern itself with the
    // particulars of the game's random number generator.
    //
    static int
    IW3ClipAmount(int clipSize, const std::function<int()>& next);

  private:
    static int
    Drop(char* item, int weapon);

    static int
    DropIW3(char* item, int weapon);
  };
}
