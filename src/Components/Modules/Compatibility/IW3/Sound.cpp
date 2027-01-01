#include "Sound.hpp"

#include "Components/Modules/Events.hpp"

namespace Components::IW3
{
  namespace
  {
    constexpr std::uintptr_t set_loaded_rate = 0x1402C0830;
    constexpr std::uintptr_t set_stream_rate = 0x1402C0930;
    constexpr std::uintptr_t stream_start_ratio = 0x1402C2B26;
    constexpr std::uintptr_t loaded_start_ratio = 0x1402C3969;

    constexpr std::uintptr_t channels = 0x14651A688;
    constexpr std::size_t channel_size = 0xA8;
    constexpr std::size_t channel_state = 0x0;
    constexpr std::size_t channel_sample_rate = 0x8;
    constexpr std::size_t channel_alias = 0x68;
    constexpr int channel_stopped = 1;

    constexpr std::uintptr_t source_voices = 0x148BCC8E8;
    constexpr std::uintptr_t voice_rates = 0x148BCCA88;

    constexpr std::size_t set_frequency_ratio_slot = 26;

    constexpr float iw4_minimum_ratio = 0.5f;
    constexpr float xaudio2_minimum_ratio = 1.0f / 1024.0f;
    constexpr float maximum_ratio = 2.0f;

    Common::RecordCache<const Game::snd_alias_t*, bool> pitches;

    template <typename T>
      requires std::is_trivially_copyable_v<T>
    T
    channel_field (int voice, std::size_t offset)
    {
      T r;
      std::memcpy (&r, reinterpret_cast<const char*> (channels + channel_size * voice + offset), sizeof (T));
      return r;
    }

    void*
    source_voice (int voice)
    {
      return reinterpret_cast<void**> (source_voices)[voice];
    }

    int&
    voice_rate (int voice)
    {
      return reinterpret_cast<int*> (voice_rates)[voice];
    }

    bool
    load_pitch (const Game::snd_alias_t& alias)
    {
      std::string file (std::format ("{}{}", SoundRecord::prefix, alias.aliasName));
      std::optional<std::string> text (Common::FindRawFile (file));

      if (!text)
        return false;

      SoundRecord r;

      if (auto e = SoundRecord::Parse (*text, r))
      {
        Logger::Print (Game::CON_CHANNEL_ERROR,
                       "Sound {} keeps the stock pitch clamp: its compatibility record {}: {}\n",
                       alias.aliasName, file, *e);
        return false;
      }

      for (const std::string& c: r.unsupported_playback)
      {
        Logger::Print (Game::CON_CHANNEL_ERROR,
                       "Sound {} plays the stock way where its compatibility record {} asks for \"{}\", which this version of IW4x doesn't support\n",
                       alias.aliasName, file, c);
      }

      return r.pitch;
    }

    void
    set_ratio (void* source, float ratio, const Game::snd_alias_t* alias)
    {
      float r (std::max (std::min (ratio, maximum_ratio), Sound::MinimumRatio (alias)));

      using set_frequency_ratio = long (*) (void*, float, unsigned int);
      (*reinterpret_cast<set_frequency_ratio**> (source))[set_frequency_ratio_slot] (source, r, 0);
    }

    void
    set_voice_rate (int voice, int rate)
    {
      voice_rate (voice) = rate;

      float ratio (static_cast<float> (rate) / static_cast<float> (channel_field<int> (voice, channel_sample_rate)));
      set_ratio (source_voice (voice), ratio, channel_field<const Game::snd_alias_t*> (voice, channel_alias));
    }
  }

  float Sound::
  MinimumRatio (const Game::snd_alias_t* alias)
  {
    if (alias == nullptr || alias->aliasName == nullptr)
      return iw4_minimum_ratio;

    bool pitch (pitches.Find (alias, [alias] () {return load_pitch (*alias);}));
    return pitch ? xaudio2_minimum_ratio : iw4_minimum_ratio;
  }

  Sound::
  Sound ()
  {
    Events::AfterDatabaseLoaded ([] () {pitches.Clear ();});

    Utils::Hook (set_loaded_rate, IW3_Sound_SetLoadedRate, HOOK_JUMP).install ()->quick ();
    Utils::Hook (set_stream_rate, IW3_Sound_SetStreamRate, HOOK_JUMP).install ()->quick ();
    Utils::Hook (stream_start_ratio, IW3_Sound_StreamStartStub, HOOK_JUMP).install ()->quick ();
    Utils::Hook (loaded_start_ratio, IW3_Sound_LoadedStartStub, HOOK_JUMP).install ()->quick ();
  }
}

void
IW3_Sound_SetLoadedRate (int voice, int rate)
{
  Components::IW3::set_voice_rate (voice, rate);
}

void
IW3_Sound_SetStreamRate (int voice, int rate)
{
  using namespace Components::IW3;

  if (channel_field<int> (voice, channel_state) == channel_stopped)
  {
    voice_rate (voice) = rate;
    return;
  }

  set_voice_rate (voice, rate);
}

void
IW3_Sound_SetLoadedRatio (void* source, float sample_rate, const Game::snd_alias_t* alias, int voice)
{
  using namespace Components::IW3;

  set_ratio (source, static_cast<float> (voice_rate (voice)) / sample_rate, alias);
}
