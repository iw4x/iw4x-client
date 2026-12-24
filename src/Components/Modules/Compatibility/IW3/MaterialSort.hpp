#pragma once

namespace Components
{
  // The game's material ordering assumes a particular relationship between
  // a material's sort key and the presence of a lit technique in its
  // technique set. This assumption holds for the stock IW4 materials but
  // may no longer hold once the material table includes materials
  // converted from IW3.
  //
  // In particular, we may end up comparing two materials with the same
  // sort key where only one of them has a lit technique. Depending on
  // the order in which the sorting algorithm encounters such materials,
  // the game's comparator may attempt to compare techniques that aren't
  // present in both materials.
  //
  // We replace the comparator with one that establishes the ordering
  // between such materials before handing the comparison over to the
  // game's original implementation (see MaterialSortOrder.hpp for the
  // details).
  //
  // Note that for the stock materials this results in the same ordering
  // as the original implementation would have established.
  //
  class MaterialSort : public Component
  {
  public:
    MaterialSort ();

  private:
    static bool
    Less (unsigned int a, unsigned int b);
  };
}
