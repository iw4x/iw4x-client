#pragma once

namespace Components
{
  // Draw the brushes that stop players in their real shape
  // (r_drawClipBrushes), in the 3D scene so that the map hides what's
  // behind it.
  //
  // Note that this leaves out what isn't a brush of the world: terrain (see
  // r_drawClipmap) and the brushes of entities, since where those are, if
  // anywhere, is up to the scripts.
  //
  class ClipBrushes : public Component
  {
  public:
    ClipBrushes();

  private:
    static Dvar::Var RDrawClipBrushes;

    static void Update();
    static void DrawSceneEnd(Game::GfxViewInfo* viewInfo);
    static void ReleaseState();
  };
}
