#pragma once

#include <concepts>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace Components::Common
{
  struct RecordLine
  {
    std::size_t number;
    std::string_view text;
    std::string_view side;
    std::string_view capability;
    std::vector<std::string_view> arguments;

    bool
    Names (std::string_view side, std::string_view capability) const;

    std::string
    Error (std::string_view what) const;

    std::optional<std::string>
    Set (bool& flag) const;
  };

  std::optional<std::string>
  ReadRecord (std::string_view text,
              std::string_view header,
              std::initializer_list<std::string_view> sides,
              std::vector<RecordLine>& lines);

  void
  KeepUnsupported (const RecordLine& line,
                   std::vector<std::string>& gameplay,
                   std::vector<std::string>& renderer);

  std::optional<std::string>
  FindRawFile (const std::string& name);

  std::string
  ReadRawFile (const Game::RawFile& rawfile);

  template <typename K>
  concept record_key = std::equality_comparable<K> && requires (const K& k)
  {
    {std::hash<K> {} (k)} -> std::convertible_to<std::size_t>;
  };

  template <record_key K, std::copyable V>
  class RecordCache
  {
  public:
    template <std::invocable F>
      requires std::convertible_to<std::invoke_result_t<F>, V>
    V
    Find (const K& key, F&& load)
    {
      std::lock_guard l (mutex_);

      if (auto i (values_.find (key)); i != values_.end ())
        return i->second;

      return values_.emplace (key, std::forward<F> (load) ()).first->second;
    }

    void
    Clear ()
    {
      std::lock_guard l (mutex_);
      values_.clear ();
    }

  private:
    std::mutex mutex_;
    std::unordered_map<K, V> values_;
  };
}
