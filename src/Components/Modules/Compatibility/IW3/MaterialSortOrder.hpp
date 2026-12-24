#pragma once

namespace Components
{
  // The ordering of materials used in the construction of the renderer's
  // sorted material table, with an additional distinction between materials
  // with and without a lit technique.
  //
  // There is a somewhat subtle assumption made by the game's material
  // comparator (iw4x.exe 0x140051930) concerning the relationship between
  // a material's sort key and the techniques available in its technique
  // set.
  //
  // Once the comparator has established that two materials have the same
  // sort key, it proceeds to compare a property whose interpretation
  // depends on the presence of a lit technique. If the first material
  // has such a technique, the property in question is game flag 2. If
  // it doesn't, the property is whether the material has an emissive
  // technique.
  //
  // Note that the choice of which property to compare is made based on
  // the first material alone. Reversing the order of the arguments can
  // thus result in the comparator applying a different criterion to the
  // same pair of materials. Further down, when comparing the corresponding
  // techniques, it assumes that if the first material has a lit (or
  // emissive) technique, the second material has one as well.
  //
  // As it happens, the stock IW4 materials satisfy this assumption by
  // construction. Every stock material with a sort key of 33 or less
  // has a lit technique and every material with a sort key of 34 or
  // greater lacks one. As a result, once the comparator has established
  // that the sort keys are equal, the presence of a lit technique in
  // the first material is sufficient to establish its presence in the
  // second.
  //
  // We can no longer rely on this relationship once we introduce
  // materials converted from IW3 into the same material table. A sort
  // key that identifies exclusively lit materials in stock IW4 may now
  // be shared by materials with and without a lit technique.
  //
  // This presents two problems. The first is that the comparison may
  // cease to satisfy the ordering requirements of the sorting algorithm
  // since the criterion used to compare two materials can depend on
  // which one happens to be supplied as the first argument. The second
  // is that, upon reaching the technique comparison, the game may
  // dereference a null technique pointer in the second material.
  //
  // Consider what happens if we introduce the presence of a lit
  // technique as an additional ordering criterion immediately after
  // the sort key. For materials sharing a sort key, we establish
  // separate groups for those with a lit technique and those without
  // one. We only need to involve the game's comparator if both
  // materials belong to the same group, thereby satisfying the
  // assumption it makes about their technique sets.
  //
  // For any pair of stock IW4 materials sharing a sort key, the
  // additional comparison will always establish that they belong to
  // the same group. Their relative order will thus continue to be
  // determined by the game's comparator exactly as before.
  //
  // As for the relative order of the two groups, IW3 itself places
  // materials with a lit technique ahead of those without one (see
  // iw3mp 0x600B30). Curiously, it makes this distinction even before
  // comparing the sort keys. We retain the primacy of the sort key
  // in IW4 and apply the IW3 convention within each individual key.
  //
  // SortKey and Lit provide access to the two properties on which this
  // additional ordering depends. Stock is the original IW4 comparator,
  // which remains responsible for establishing the order of materials
  // that agree on both properties.
  //
  template <typename M, typename SortKey, typename Lit, typename Stock>
  bool
  MaterialSortLess (const M& a, const M& b,
                    const SortKey& sort_key, const Lit& lit, const Stock& stock)
  {
    const auto ka (sort_key (a));
    const auto kb (sort_key (b));

    if (ka != kb)
      return ka < kb;

    const bool la (lit (a));
    const bool lb (lit (b));

    if (la != lb)
      return la;

    return stock (a, b);
  }
}
