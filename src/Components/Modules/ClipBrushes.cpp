#include "ClipBrushes.hpp"
#include "Renderer.hpp"

namespace Components
{
  Dvar::Var ClipBrushes::RDrawClipBrushes;

  namespace
  {
    constexpr auto CONTENTS_SOLID = 0x1;
    constexpr auto CONTENTS_GLASS = 0x10;
    constexpr auto CONTENTS_NOSIGHT = 0x1000;
    constexpr auto CONTENTS_PLAYERCLIP = 0x10000;
    constexpr auto SURF_NODRAW = 0x80;

    struct Vec
    {
      float x, y, z;

      Vec operator+(const Vec& v) const { return {x + v.x, y + v.y, z + v.z}; }
      Vec operator-(const Vec& v) const { return {x - v.x, y - v.y, z - v.z}; }
      Vec operator*(const float f) const { return {x * f, y * f, z * f}; }
      [[nodiscard]] float Dot(const Vec& v) const { return x * v.x + y * v.y + z * v.z; }
      [[nodiscard]] Vec Cross(const Vec& v) const { return {y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x}; }
    };

    // The brush is behind all of its planes.
    //
    struct Plane
    {
      Vec normal;
      float dist;
    };

    enum class Kind
    {
      Player,  // hidden, and only stops players
      Hidden,  // hidden, but also stops bullets, such as a model's collision
      Visible,
    };

    struct Brush
    {
      const Game::cbrush_t* brush;
      Vec mins, maxs;
      Kind kind;

      // Three corners for each triangle and two for each edge. They stay empty
      // until the brush is first drawn, since a map has thousands of brushes.
      //
      std::vector<Vec> triangles;
      std::vector<Vec> edges;
    };

    struct Vertex
    {
      Vec position;
      D3DCOLOR color;
    };

    struct Shapes
    {
      std::vector<Vertex> triangles;
      std::vector<Vertex> lines;
    };

    std::vector<Brush> brushes;
    std::string brushesMap;

    // Set by the main thread and drawn by the backend thread.
    //
    std::mutex shapesMutex;
    std::shared_ptr<const Shapes> currentShapes;

    IDirect3DStateBlock9* state = nullptr;

    // Cut off the part of the polygon in front of the plane.
    //
    void ClipPolygon(std::vector<Vec>& polygon, const Plane& plane)
    {
      constexpr auto epsilon = 0.01f;
      std::vector<Vec> result;

      for (std::size_t i = 0; i < polygon.size(); ++i)
      {
        const auto& a = polygon[i];
        const auto& b = polygon[(i + 1) % polygon.size()];
        const auto da = a.Dot(plane.normal) - plane.dist;
        const auto db = b.Dot(plane.normal) - plane.dist;

        if (da <= epsilon)
        {
          result.push_back(a);
        }

        if ((da > epsilon && db < -epsilon) || (da < -epsilon && db > epsilon))
        {
          result.push_back(a + (b - a) * (da / (da - db)));
        }
      }

      polygon = std::move(result);
    }

    // Return a square on the plane, counterclockwise as seen from its front.
    //
    std::vector<Vec> MakeSquare(const Plane& plane, const Vec& center, const float size)
    {
      const auto& n = plane.normal;
      const auto side = n.Cross(std::abs(n.z) > 0.7f ? Vec{1.0f, 0.0f, 0.0f} : Vec{0.0f, 0.0f, 1.0f});
      const auto u = side * (size / std::sqrt(side.Dot(side)));
      const auto v = n.Cross(u);
      const auto o = center - n * (center.Dot(n) - plane.dist);

      return {o + u + v, o - u + v, o - u - v, o + u - v};
    }

    // Find the faces and edges of the brush. The sides of a cbrush_t are only
    // the ones that aren't axial: the other six are its bounds. So cut a big
    // square on each plane by all of the other planes.
    //
    void MakeShape(Brush& brush)
    {
      const auto& mins = brush.mins;
      const auto& maxs = brush.maxs;

      std::vector<Plane> planes
      {
        {{1.0f, 0.0f, 0.0f}, maxs.x}, {{-1.0f, 0.0f, 0.0f}, -mins.x},
        {{0.0f, 1.0f, 0.0f}, maxs.y}, {{0.0f, -1.0f, 0.0f}, -mins.y},
        {{0.0f, 0.0f, 1.0f}, maxs.z}, {{0.0f, 0.0f, -1.0f}, -mins.z},
      };

      for (std::size_t i = 0; i < brush.brush->numsides; ++i)
      {
        const auto* plane = brush.brush->sides[i].plane;
        planes.push_back({{plane->normal[0], plane->normal[1], plane->normal[2]}, plane->dist});
      }

      const auto extent = maxs - mins;
      const auto size = std::sqrt(extent.Dot(extent)) + 64.0f;

      for (std::size_t i = 0; i < planes.size(); ++i)
      {
        auto polygon = MakeSquare(planes[i], (mins + maxs) * 0.5f, size);
        for (std::size_t j = 0; j < planes.size(); ++j)
        {
          if (j != i)
          {
            ClipPolygon(polygon, planes[j]);
          }
        }

        for (std::size_t j = 2; j < polygon.size(); ++j)
        {
          brush.triangles.insert(brush.triangles.end(), {polygon[0], polygon[j - 1], polygon[j]});
        }

        for (std::size_t j = 0; polygon.size() > 2 && j < polygon.size(); ++j)
        {
          brush.edges.insert(brush.edges.end(), {polygon[j], polygon[(j + 1) % polygon.size()]});
        }
      }
    }

    // Mark the brushes below the node, the way the game walks them.
    //
    void MarkBrushes(const Game::clipMap_t& map, const unsigned int index, std::vector<bool>& marks)
    {
      const auto& node = map.leafbrushNodes[index];
      if (node.leafBrushCount > 0)
      {
        for (auto i = 0; i < node.leafBrushCount; ++i)
        {
          marks[node.data.leaf.brushes[i]] = true;
        }

        return;
      }

      // A negative count means that the next node has the brushes that are on
      // both sides of the split.
      //
      if (node.leafBrushCount < 0)
      {
        MarkBrushes(map, index + 1, marks);
      }

      for (const auto offset : node.data.children.childOffset)
      {
        if (offset)
        {
          MarkBrushes(map, index + offset, marks);
        }
      }
    }

    void LoadBrushes(const Game::clipMap_t& map)
    {
      brushes.clear();
      brushesMap = map.name;

      // The first model is the world and the others belong to entities.
      //
      std::vector<bool> entityBrushes(map.numBrushes);
      for (std::size_t i = 1; i < map.numSubModels; ++i)
      {
        if (const auto node = map.cmodels[i].leaf.leafBrushNode; node > 0)
        {
          MarkBrushes(map, node, entityBrushes);
        }
      }

      for (std::size_t i = 0; i < map.numBrushes; ++i)
      {
        const auto& brush = map.brushes[i];
        const auto contents = map.brushContents[i];
        if (entityBrushes[i] || !(contents & (CONTENTS_SOLID | CONTENTS_GLASS | CONTENTS_PLAYERCLIP)))
        {
          continue;
        }

        auto portal = false;
        auto hidden = true;
        const auto checkSide = [&map, &portal, &hidden](const std::size_t index)
        {
          const auto& material = map.materials[index];
          portal |= std::string_view(material.name).starts_with("portal");
          hidden &= (material.surfaceFlags & SURF_NODRAW) != 0;
        };

        for (const auto& sides : brush.axialMaterialNum)
        {
          std::ranges::for_each(sides, checkSide);
        }

        for (std::size_t j = 0; j < brush.numsides; ++j)
        {
          checkSide(brush.sides[j].materialNum);
        }

        // Visibility portals are solid too, but nothing collides with them.
        //
        if (portal)
        {
          continue;
        }

        auto kind = Kind::Visible;
        if (contents & CONTENTS_PLAYERCLIP)
        {
          kind = contents & CONTENTS_NOSIGHT ? Kind::Hidden : Kind::Player;
        }
        else if (!(contents & CONTENTS_GLASS) && hidden)
        {
          kind = Kind::Hidden;
        }

        const auto& bounds = map.brushBounds[i];
        const Vec middle {bounds.midPoint[0], bounds.midPoint[1], bounds.midPoint[2]};
        const Vec half {bounds.halfSize[0], bounds.halfSize[1], bounds.halfSize[2]};
        brushes.push_back({&brush, middle - half, middle + half, kind, {}, {}});
      }
    }

    std::shared_ptr<const Shapes> MakeShapes(const Vec& eye, const float range, const bool all)
    {
      auto shapes = std::make_shared<Shapes>();

      for (auto& brush : brushes)
      {
        if (!all && brush.kind == Kind::Visible)
        {
          continue;
        }

        const Vec nearest
        {
          std::clamp(eye.x, brush.mins.x, brush.maxs.x),
          std::clamp(eye.y, brush.mins.y, brush.maxs.y),
          std::clamp(eye.z, brush.mins.z, brush.maxs.z),
        };

        const auto delta = nearest - eye;
        if (delta.Dot(delta) > range * range)
        {
          continue;
        }

        if (brush.edges.empty())
        {
          MakeShape(brush);
        }

        constexpr D3DCOLOR colors[] {0xFFFF33E6, 0xFFFFA600, 0xFF4DCC66};
        const auto color = colors[static_cast<std::size_t>(brush.kind)];

        for (const auto& corner : brush.triangles)
        {
          shapes->triangles.push_back({corner, color});
        }

        for (const auto& corner : brush.edges)
        {
          shapes->lines.push_back({corner, color});
        }
      }

      return shapes;
    }

    // The game's matrices are for positions relative to the eye. Scaling those
    // keeps everything in the same place on the screen, but moves it in front
    // of a wall that it lies on.
    //
    void SetView(IDirect3DDevice9* device, const Game::GfxViewParms& view, const float scale)
    {
      const auto& m = view.viewProjectionMatrix.m;
      const auto* eye = view.camera.origin;

      D3DMATRIX result;
      for (auto column = 0; column < 4; ++column)
      {
        result.m[3][column] = m[3][column];
        for (auto row = 0; row < 3; ++row)
        {
          result.m[row][column] = m[row][column] * scale;
          result.m[3][column] -= eye[row] * result.m[row][column];
        }
      }

      device->SetTransform(D3DTS_PROJECTION, &result);
    }

    void DrawShapes(IDirect3DDevice9* device, const Game::GfxViewParms& view, const Shapes& shapes)
    {
      device->SetVertexShader(nullptr);
      device->SetPixelShader(nullptr);
      device->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);

      const D3DMATRIX identity {{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}};
      device->SetTransform(D3DTS_WORLD, &identity);
      device->SetTransform(D3DTS_VIEW, &identity);

      // The game keeps the very front of the depth for the player's weapon.
      //
      D3DVIEWPORT9 viewport;
      device->GetViewport(&viewport);
      viewport.MinZ = 1.0f / 64.0f;
      viewport.MaxZ = 1.0f;
      device->SetViewport(&viewport);

      device->SetTexture(0, nullptr);
      device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
      device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
      device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
      device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
      device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
      device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

      device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
      device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
      device->SetRenderState(D3DRS_DEPTHBIAS, 0);
      device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
      device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
      device->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
      device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
      device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
      device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
      device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
      device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
      device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
      device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
      device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
      device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
      device->SetRenderState(D3DRS_LIGHTING, FALSE);
      device->SetRenderState(D3DRS_FOGENABLE, FALSE);
      device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);

      const auto drawTriangles = [device, &shapes]
      {
        device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, static_cast<UINT>(shapes.triangles.size() / 3), shapes.triangles.data(), sizeof(Vertex));
      };

      // Fill only the nearest of the brushes behind each other, or they'd add
      // up to a solid color. So first draw them to the depth buffer alone.
      //
      DWORD colorWrite;
      device->GetRenderState(D3DRS_COLORWRITEENABLE, &colorWrite);

      SetView(device, view, 0.997f);
      device->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_ARGB(64, 255, 255, 255));
      device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
      device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
      drawTriangles();

      device->SetRenderState(D3DRS_COLORWRITEENABLE, colorWrite);
      device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
      device->SetRenderState(D3DRS_ZFUNC, D3DCMP_EQUAL);
      drawTriangles();

      SetView(device, view, 0.996f);
      device->SetRenderState(D3DRS_TEXTUREFACTOR, 0xFFFFFFFF);
      device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
      device->DrawPrimitiveUP(D3DPT_LINELIST, static_cast<UINT>(shapes.lines.size() / 2), shapes.lines.data(), sizeof(Vertex));
    }

    void SetShapes(std::shared_ptr<const Shapes> shapes)
    {
      std::lock_guard _(shapesMutex);
      currentShapes = std::move(shapes);
    }
  }

  void ClipBrushes::Update()
  {
    static Vec madeAt;
    static int madeRange;
    static int madeMode;
    static Dvar::Var drawDistance("r_drawDebugDistance");

    const auto mode = RDrawClipBrushes.get<int>();
    const auto inGame = Game::CL_IsCgameInitialized() && Game::cm->name;

    // Let go of the map's brushes before it's unloaded.
    //
    if (!inGame)
    {
      brushes.clear();
      brushesMap.clear();
    }

    if (!inGame || !mode)
    {
      if (madeMode)
      {
        SetShapes(nullptr);
        madeMode = 0;
      }

      return;
    }

    if (brushesMap != Game::cm->name)
    {
      LoadBrushes(*Game::cm);
      madeMode = 0;
    }

    const auto* org = Game::CL_GetLocalClientGlobals(0)->refdef.view.org;
    const Vec eye {org[0], org[1], org[2]};
    const auto range = drawDistance.get<int>();
    const auto moved = eye - madeAt;

    // Only pick the brushes anew once the camera has moved a bit.
    //
    if (madeMode != mode || madeRange != range || moved.Dot(moved) > 64.0f * 64.0f)
    {
      SetShapes(MakeShapes(eye, static_cast<float>(range), mode == 2));
      madeAt = eye;
      madeRange = range;
      madeMode = mode;
    }
  }

  void ClipBrushes::DrawSceneEnd(Game::GfxViewInfo* viewInfo)
  {
    Utils::Hook::Call<void(Game::GfxViewInfo*)>(0x14007A9A0)(viewInfo);

    std::shared_ptr<const Shapes> shapes;
    {
      std::lock_guard _(shapesMutex);
      shapes = currentShapes;
    }

    auto* device = *Game::dx_ptr;
    if (!shapes || shapes->lines.empty() || (!state && FAILED(device->CreateStateBlock(D3DSBT_ALL, &state))))
    {
      return;
    }

    // The game remembers what it has set, so put everything back.
    //
    state->Capture();
    DrawShapes(device, viewInfo->viewParms, *shapes);
    state->Apply();
  }

  void ClipBrushes::ReleaseState()
  {
    if (state)
    {
      state->Release();
      state = nullptr;
    }
  }

  ClipBrushes::ClipBrushes()
  {
    if (Dedicated::IsEnabled())
    {
      return;
    }

    RDrawClipBrushes = Dvar::Register<int>("r_drawClipBrushes", 0, 0, 2, Game::DVAR_CHEAT,
      "Draw the brushes that stop players: 1 hidden ones, 2 all (pink: stops only players, orange: also stops bullets, green: visible)");

    // Draw after the last of the scene, while its color and depth are still
    // set, and before the screen effects and the HUD.
    //
    Utils::Hook(0x1400738DF, DrawSceneEnd, HOOK_CALL).install()->quick();

    // The device can't be reset while we hold on to a state block.
    //
    Renderer::OnDeviceRecoveryBegin(ReleaseState);

    Scheduler::Loop(Update, Scheduler::Pipeline::RENDERER);
  }
}
