#pragma once

namespace Components
{
  // The game's text fonts, sharp at 4K.
  //
  // IW4's eight text fonts are bitmaps sized for the displays of their day,
  // so at 4K a menu label's glyphs are stretched four times over. Our
  // code_post_gfx_mp carries the same fonts redrawn at three times the
  // resolution (see the assets project) under names of their own,
  // fonts/iw4x/ followed by the retail name.
  //
  // We take them over by name rather than replace the retail assets: the
  // render thread reads a font while it draws, so we don't rewrite one
  // under it. Instead R_RegisterFont(), which the UI and cgame fonts go
  // through, answers a retail name with ours if a loaded zone has it. The
  // console and developer fonts keep their retail faces.
  //
  class Fonts : public Component
  {
  public:
    Fonts ();

  private:
    static Game::Font_s* R_RegisterFont_Hk (const char* name, int imageTrack);
  };
}
