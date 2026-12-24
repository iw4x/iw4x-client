#include "MaterialSort.hpp"
#include "MaterialSortOrder.hpp"

namespace Components
{
  namespace
  {
    // The items being sorted by the renderer are material handles, which
    // in this context are indices into the material asset pool. The
    // comparator receives these indices and obtains the corresponding
    // material definitions in order to examine their properties.
    //
    // We use the same function as the game's comparator to resolve a
    // handle to its material. This way we can leave the representation
    // of the items being sorted entirely up to the game.
    //
    const Game::Material*
    MaterialAt (unsigned int handle)
    {
      return Utils::Hook::Call<Game::Material* (unsigned int)> (0x14012DD10) (handle);
    }

    // Establish which technique set the renderer is actually going to use
    // when drawing this material.
    //
    // There is a distinction here between the technique set referenced
    // directly by the material definition and the one obtained by following
    // its remappedTechniqueSet pointer. The latter, when present, contains
    // the techniques with which the material will be drawn and is the
    // one whose properties the game's material comparator examines.
    //
    // This is significant for our purposes since we use the presence of
    // a lit technique to establish whether two materials can subsequently
    // be compared by the original comparator. If we were to examine the
    // material's original technique set, we might conclude that the two
    // materials agree on the presence of a lit technique only for the
    // game's comparator to arrive at a different conclusion after
    // following the remapping.
    //
    // We thus need to make this decision based on precisely the same
    // technique set that the original comparator will examine.
    //
    const Game::MaterialTechniqueSet*
    DrawnTechniqueSet (const Game::Material& m)
    {
      const Game::MaterialTechniqueSet* s (m.techniqueSet);
      return s->remappedTechniqueSet != nullptr ? s->remappedTechniqueSet : s;
    }
  }

  bool MaterialSort::
  Less (unsigned int a, unsigned int b)
  {
    return MaterialSortLess (
      a, b,
      [] (unsigned int h)
      {
        return MaterialAt (h)->info.sortKey;
      },
      [] (unsigned int h)
      {
        return DrawnTechniqueSet (*MaterialAt (h))->techniques[Game::TECHNIQUE_LIT] != nullptr;
      },
      [] (unsigned int x, unsigned int y)
      {
        return Utils::Hook::Call<bool (unsigned int, unsigned int)> (0x140051930) (x, y);
      });
  }

  MaterialSort::
  MaterialSort ()
  {
    // The function responsible for sorting the material table
    // (iw4x.exe 0x14001D190) delegates the actual sorting operation to
    // another function at 0x140051CE0. It supplies the address of the
    // material comparator as the fourth argument to this function, which
    // according to the x64 calling convention is passed in r9.
    //
    // This gives us a convenient way of substituting the comparator
    // without modifying either the sorting routine or the original
    // material comparison function. The existing material sort continues
    // to operate on the same array of handles, calling our function
    // whenever it needs to establish the relative order of two materials.
    //
    // Note that we need to retain the original comparator since our
    // implementation delegates the comparison to it once we have
    // established that the materials agree on their sort key and on the
    // presence of a lit technique. Replacing the address supplied to the
    // sorting routine allows us to continue calling the original
    // implementation directly.
    //
    // The instruction at 0x14001D428 is a seven-byte RIP-relative load
    // of the comparator's address. We adjust its displacement to refer
    // to a relay for Less(), accounting for the fact that the displacement
    // is relative to the address immediately following the instruction.
    // The relay makes the destination reachable from the original
    // instruction regardless of where our implementation happens to
    // reside in the process address space.
    //
    Utils::Hook::Displace (
      0x14001D428, 7, 0x140051930,
      reinterpret_cast<std::uintptr_t> (Utils::Hook::Relay (0x14001D428 + 7, reinterpret_cast<void*> (Less))));
  }
}
