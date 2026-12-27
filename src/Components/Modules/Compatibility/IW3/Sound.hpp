#pragma once

#include "SoundRecord.hpp"

extern "C"
{
  void IW3_Sound_StreamStartStub ();
  void IW3_Sound_LoadedStartStub ();

  void IW3_Sound_SetLoadedRate (int voice, int rate);
  void IW3_Sound_SetStreamRate (int voice, int rate);
  void IW3_Sound_SetLoadedRatio (void* source, float sample_rate, const Game::snd_alias_t* alias, int voice);
}

namespace Components::IW3
{
  class Sound : public Component
  {
  public:
    Sound ();

    static float
    MinimumRatio (const Game::snd_alias_t* alias);
  };
}
