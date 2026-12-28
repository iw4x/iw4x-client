#pragma once

namespace Components
{
  // Brightness (r_gamma and r_blacklevel) for every display mode.
  //
  // IW4 applies brightness with the device's gamma ramp, which Direct3D 9
  // only honors in exclusive fullscreen. So in a window, including the
  // borderless one, the brightness slider does nothing. Instead, we skip
  // the ramp and apply the same curve to the back buffer with a pixel
  // shader right before IW4 presents it.
  //
  // Note that IW4 renders in linear light and writes sRGB (see
  // D3DRS_SRGBWRITEENABLE in its state code), so its frame is already right
  // for a display with the usual 2.2 gamma. This is why we make 1.0, that
  // is, the frame as rendered, the default rather than IW4's 0.8, which
  // darkens it.
  //
  // On top of that, if r_gammaAuto is set, we also correct for the display
  // the window is on. With Windows in HDR mode, the desktop shows SDR
  // content with the piecewise sRGB curve rather than the 2.2 power curve
  // the game was made for, which lifts the shadows. And if the monitor's
  // EDID reports a gamma other than 2.2, we adjust for that too.
  //
  // Note that IW4 still checks r_ignorehwgamma, so we do too: if it's set,
  // then we leave the frame alone.
  //
  class Gamma : public Component
  {
  public:
    Gamma ();

  private:
    static void Frame (IDirect3DDevice9*);
    static void Release ();
    static void Detect ();

    static Game::dvar_t* RegisterGamma (const char*, float, float, float, std::uint16_t, const char*);
  };
}
