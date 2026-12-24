#include "MaterialSort.hpp"

namespace Components::IW3
{
  namespace
  {
    constexpr std::uintptr_t material_at = 0x14012DD10;
    constexpr std::uintptr_t stock_less = 0x140051930;
    constexpr std::uintptr_t sort_call = 0x14001D428;
    constexpr std::size_t sort_call_size = 7;

    const Game::Material&
    material (unsigned int handle)
    {
      return *Utils::Hook::Call<Game::Material* (unsigned int)> (material_at) (handle);
    }

    bool
    lit (const Game::Material& m)
    {
      const Game::MaterialTechniqueSet* s (m.techniqueSet);

      if (s->remappedTechniqueSet != nullptr)
        s = s->remappedTechniqueSet;

      return s->techniques[Game::TECHNIQUE_LIT] != nullptr;
    }
  }

  bool MaterialSort::
  Less (unsigned int a, unsigned int b)
  {
    const Game::Material& ma (material (a));
    const Game::Material& mb (material (b));

    if (ma.info.sortKey != mb.info.sortKey)
      return ma.info.sortKey < mb.info.sortKey;

    if (lit (ma) != lit (mb))
      return lit (ma);

    return Utils::Hook::Call<bool (unsigned int, unsigned int)> (stock_less) (a, b);
  }

  MaterialSort::
  MaterialSort ()
  {
    void* relay (Utils::Hook::Relay (sort_call + sort_call_size, reinterpret_cast<void*> (Less)));
    Utils::Hook::Displace (sort_call, sort_call_size, stock_less, reinterpret_cast<std::uintptr_t> (relay));
  }
}
