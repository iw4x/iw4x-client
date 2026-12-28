#include "Gamma.hpp"
#include "Renderer.hpp"
#include "Window.hpp"

#include <d3dx9shader.h>
#include <dxgi1_6.h>
#include <setupapi.h>

namespace Components
{
  namespace
  {
    Game::dvar_t** const r_gamma (reinterpret_cast<Game::dvar_t**> (0x148CC4948));
    Game::dvar_t** const r_ignorehwgamma (reinterpret_cast<Game::dvar_t**> (0x148CC49C8));
    Game::dvar_t** const r_blacklevel (reinterpret_cast<Game::dvar_t**> (0x148CC4A20));

    Dvar::Var r_gammaAuto;

    // The ramp IW4 builds (see 0x140030A80) maps each value v to
    //
    // pow (saturate ((v - black) / (1 - black)), 1 / gamma)
    //
    // which we compute per pixel instead, with the exponent also adjusted for
    // the monitor's gamma (c.x). If the display is in HDR mode (d.x), we then
    // re-encode the result so that the piecewise sRGB curve Windows decodes
    // it with gives the same light as the 2.2 power curve would.
    //
    const char* const shader_source (
      "sampler s : register (s0);\n"
      "float4 c : register (c0);\n"
      "float4 d : register (c1);\n"
      "float4 main (float2 t : TEXCOORD0) : COLOR\n"
      "{\n"
      "  float3 v = pow (saturate ((tex2D (s, t).rgb - c.y) * c.z), c.x);\n"
      "  float3 l = pow (v, 2.2);\n"
      "  float3 e = l <= 0.0031308 ? l * 12.92 : 1.055 * pow (l, 1.0 / 2.4) - 0.055;\n"
      "  return float4 (lerp (v, e, d.x), 1);\n"
      "}\n");

    IDirect3DPixelShader9* shader (nullptr);
    IDirect3DStateBlock9* state (nullptr);
    IDirect3DTexture9* copy (nullptr);
    D3DSURFACE_DESC copy_desc {};
    bool failed (false);

    // What we found out about the display, written by Detect() on the main
    // thread and read by Frame() on the backend thread.
    //
    std::atomic<bool> display_hdr (false);
    std::atomic<float> display_gamma (2.2f);

    template <std::derived_from<IUnknown> T>
    void
    release (T*& p)
    {
      if (p != nullptr)
      {
        p->Release ();
        p = nullptr;
      }
    }

    bool
    create_shader (IDirect3DDevice9* d)
    {
      ID3DXBuffer* code (nullptr);
      ID3DXBuffer* errors (nullptr);

      HRESULT r (D3DXCompileShader (shader_source,
                                    static_cast<UINT> (std::strlen (shader_source)),
                                    nullptr,
                                    nullptr,
                                    "main",
                                    "ps_2_0",
                                    0,
                                    &code,
                                    &errors,
                                    nullptr));
      if (SUCCEEDED (r))
        r = d->CreatePixelShader (static_cast<const DWORD*> (code->GetBufferPointer ()), &shader);

      if (FAILED (r))
        Logger::PrintError (Game::CON_CHANNEL_ERROR,
                            "unable to create brightness shader: {:#x} {}\n",
                            static_cast<unsigned int> (r),
                            errors != nullptr ? static_cast<const char*> (errors->GetBufferPointer ()) : "");

      release (code);
      release (errors);
      return SUCCEEDED (r);
    }

    // Return true if the monitor is in HDR mode, that is, if Windows drives
    // it with the ST 2084 (PQ) color space. Note that this needs DXGI 1.6
    // (Windows 10 1703), and before that there was no HDR desktop anyway.
    //
    bool
    detect_hdr (HMONITOR m)
    {
      static IDXGIFactory1* factory (nullptr);

      // A factory only sees the outputs as they were when it was created, so
      // we make a new one whenever they change (for example, when HDR is
      // switched on).
      //
      if (factory != nullptr && !factory->IsCurrent ())
        release (factory);

      if (factory == nullptr)
      {
        using create_t = HRESULT (WINAPI*) (REFIID, void**);

        static HMODULE dxgi (LoadLibraryA ("dxgi.dll"));
        if (dxgi == nullptr)
          return false;

        auto* create (reinterpret_cast<create_t> (reinterpret_cast<void (*) ()> (GetProcAddress (dxgi, "CreateDXGIFactory1"))));
        if (create == nullptr || FAILED (create (__uuidof (IDXGIFactory1), reinterpret_cast<void**> (&factory))))
          return false;
      }

      bool r (false);

      IDXGIAdapter1* a (nullptr);
      for (UINT i (0); !r && factory->EnumAdapters1 (i, &a) != DXGI_ERROR_NOT_FOUND; ++i)
      {
        IDXGIOutput* o (nullptr);
        for (UINT j (0); !r && a->EnumOutputs (j, &o) != DXGI_ERROR_NOT_FOUND; ++j)
        {
          IDXGIOutput6* o6 (nullptr);
          DXGI_OUTPUT_DESC1 desc;

          if (SUCCEEDED (o->QueryInterface (__uuidof (IDXGIOutput6), reinterpret_cast<void**> (&o6))) &&
              SUCCEEDED (o6->GetDesc1 (&desc)) &&
              desc.Monitor == m)
            r = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;

          release (o6);
          release (o);
        }

        release (a);
      }

      return r;
    }

    // Return the gamma the monitor reports in its EDID or 2.2 if it doesn't
    // say. Most monitors report 2.2 anyway, but some report what they were
    // actually tuned for.
    //
    float
    detect_gamma (HMONITOR m)
    {
      static const GUID monitor_interface {0xe6f07b5f, 0xee97, 0x4a90, {0xb0, 0x76, 0x33, 0xf5, 0x7b, 0xf4, 0xea, 0xa7}};

      MONITORINFOEXA mi {};
      mi.cbSize = sizeof (mi);
      if (!GetMonitorInfoA (m, &mi))
        return 2.2f;

      DISPLAY_DEVICEA dd {};
      dd.cb = sizeof (dd);
      if (!EnumDisplayDevicesA (mi.szDevice, 0, &dd, EDD_GET_DEVICE_INTERFACE_NAME))
        return 2.2f;

      HDEVINFO set (SetupDiGetClassDevsA (&monitor_interface, nullptr, nullptr, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT));
      if (set == INVALID_HANDLE_VALUE)
        return 2.2f;

      float r (2.2f);

      SP_DEVICE_INTERFACE_DATA id {};
      id.cbSize = sizeof (id);

      SP_DEVINFO_DATA di {};
      di.cbSize = sizeof (di);

      // We only want the device the interface belongs to, so the detail call
      // fails for the lack of a buffer, which is fine.
      //
      if (SetupDiOpenDeviceInterfaceA (set, dd.DeviceID, 0, &id))
      {
        SetupDiGetDeviceInterfaceDetailA (set, &id, nullptr, 0, nullptr, &di);

        if (HKEY k = SetupDiOpenDevRegKey (set, &di, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ); k != INVALID_HANDLE_VALUE)
        {
          BYTE edid[256];
          DWORD n (sizeof (edid));

          // The gamma is byte 23 of the base block, stored as gamma * 100 -
          // 100, with 0xFF meaning it's given elsewhere.
          //
          static const BYTE header[8] {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

          if (RegQueryValueExA (k, "EDID", nullptr, nullptr, edid, &n) == ERROR_SUCCESS &&
              n >= 128 &&
              std::memcmp (edid, header, sizeof (header)) == 0 &&
              edid[23] != 0xFF)
          {
            const float g ((edid[23] + 100) / 100.0f);

            // Anything far from 2.2 is more likely a broken EDID than a
            // monitor, so we don't trust it.
            //
            if (g >= 1.8f && g <= 2.6f)
              r = g;
          }

          RegCloseKey (k);
        }
      }

      SetupDiDestroyDeviceInfoList (set);
      return r;
    }
  }

  Game::dvar_t* Gamma::
  RegisterGamma (const char* name, float, float min, float max, std::uint16_t flags, const char* description)
  {
    return Game::Dvar_RegisterFloat (name, 1.0f, min, max, flags, description);
  }

  void Gamma::
  Detect ()
  {
    static HMONITOR monitor (nullptr);

    HWND w (Window::GetWindow ());
    if (w == nullptr)
      return;

    HMONITOR m (MonitorFromWindow (w, MONITOR_DEFAULTTONEAREST));

    const bool hdr (detect_hdr (m));
    const float gamma (m != monitor ? detect_gamma (m) : display_gamma.load ());

    if (m != monitor || hdr != display_hdr || gamma != display_gamma)
    {
      Logger::Print ("Display: {}, gamma {}\n", hdr ? "HDR" : "SDR", gamma);

      monitor = m;
      display_hdr = hdr;
      display_gamma = gamma;
    }
  }

  void Gamma::
  Release ()
  {
    release (shader);
    release (state);
    release (copy);
    failed = false;
  }

  void Gamma::
  Frame (IDirect3DDevice9* d)
  {
    const float gamma ((*r_gamma)->current.value);
    const float black ((*r_blacklevel)->current.value);

    const bool automatic (r_gammaAuto.get<bool> ());
    const bool hdr (automatic && display_hdr);
    const float exponent (automatic ? 2.2f / display_gamma : 1.0f);

    if ((*r_ignorehwgamma)->current.enabled || failed ||
        (gamma == 1.0f && black == 0.0f && !hdr && exponent == 1.0f))
      return;

    // Create what we need on first use and after the device was reset. If
    // anything fails, then we give up until the next reset rather than try
    // on every frame.
    //
    failed = true;

    if (shader == nullptr && !create_shader (d))
      return;

    if (state == nullptr && FAILED (d->CreateStateBlock (D3DSBT_ALL, &state)))
      return;

    IDirect3DSurface9* back (nullptr);
    if (FAILED (d->GetBackBuffer (0, 0, D3DBACKBUFFER_TYPE_MONO, &back)))
      return;

    D3DSURFACE_DESC desc;
    back->GetDesc (&desc);

    if (copy != nullptr && (copy_desc.Width != desc.Width ||
                            copy_desc.Height != desc.Height ||
                            copy_desc.Format != desc.Format))
      release (copy);

    if (copy == nullptr)
    {
      if (FAILED (d->CreateTexture (desc.Width, desc.Height, 1,
                                    D3DUSAGE_RENDERTARGET, desc.Format,
                                    D3DPOOL_DEFAULT, &copy, nullptr)))
      {
        back->Release ();
        return;
      }

      copy_desc = desc;
    }

    failed = false;

    // Copy the back buffer and draw it back through the shader. Note that a
    // state block doesn't cover the render targets, so we restore those
    // ourselves.
    //
    IDirect3DSurface9* target (nullptr);
    copy->GetSurfaceLevel (0, &target);
    d->StretchRect (back, nullptr, target, nullptr, D3DTEXF_NONE);
    target->Release ();

    IDirect3DSurface9* old_target (nullptr);
    IDirect3DSurface9* old_depth (nullptr);
    d->GetRenderTarget (0, &old_target);
    d->GetDepthStencilSurface (&old_depth);

    state->Capture ();

    d->SetRenderTarget (0, back);
    d->SetDepthStencilSurface (nullptr);

    d->SetRenderState (D3DRS_ZENABLE, FALSE);
    d->SetRenderState (D3DRS_ZWRITEENABLE, FALSE);
    d->SetRenderState (D3DRS_STENCILENABLE, FALSE);
    d->SetRenderState (D3DRS_ALPHABLENDENABLE, FALSE);
    d->SetRenderState (D3DRS_ALPHATESTENABLE, FALSE);
    d->SetRenderState (D3DRS_SCISSORTESTENABLE, FALSE);
    d->SetRenderState (D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetRenderState (D3DRS_FILLMODE, D3DFILL_SOLID);
    d->SetRenderState (D3DRS_COLORWRITEENABLE, 0xF);
    d->SetRenderState (D3DRS_SRGBWRITEENABLE, FALSE);
    d->SetRenderState (D3DRS_FOGENABLE, FALSE);

    d->SetTexture (0, copy);
    d->SetSamplerState (0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    d->SetSamplerState (0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    d->SetSamplerState (0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    d->SetSamplerState (0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    d->SetSamplerState (0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    d->SetSamplerState (0, D3DSAMP_SRGBTEXTURE, FALSE);

    const float c[8]
    {
      exponent / gamma, black, 1.0f / std::max (1.0f - black, 1.0e-4f), 0.0f,
      hdr ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f
    };

    d->SetVertexShader (nullptr);
    d->SetPixelShader (shader);
    d->SetPixelShaderConstantF (0, c, 2);
    d->SetFVF (D3DFVF_XYZRHW | D3DFVF_TEX1);

    // A pretransformed quad over the whole buffer, offset by half a pixel
    // so that texels map to pixels.
    //
    struct vertex
    {
      float x, y, z, w;
      float u, v;
    };

    const float w (static_cast<float> (desc.Width) - 0.5f);
    const float h (static_cast<float> (desc.Height) - 0.5f);

    const vertex q[4]
    {
      {-0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f},
      {w,     -0.5f, 0.0f, 1.0f, 1.0f, 0.0f},
      {-0.5f, h,     0.0f, 1.0f, 0.0f, 1.0f},
      {w,     h,     0.0f, 1.0f, 1.0f, 1.0f}
    };

    d->DrawPrimitiveUP (D3DPT_TRIANGLESTRIP, 2, q, sizeof (vertex));

    state->Apply ();

    d->SetRenderTarget (0, old_target);
    d->SetDepthStencilSurface (old_depth);

    if (old_target != nullptr)
      old_target->Release ();

    if (old_depth != nullptr)
      old_depth->Release ();

    back->Release ();
  }

  Gamma::
  Gamma ()
  {
    if (Dedicated::IsEnabled ())
      return;

    r_gammaAuto = Dvar::Register<bool> ("r_gammaAuto", true, Game::DVAR_ARCHIVE, "Correct brightness for the display (Windows HDR mode, monitor gamma)");

    // Make 1.0 the default for r_gamma (see above). IW4 loads its default
    // with a rip-relative movss, so we register the dvar ourselves.
    //
    Utils::Hook (0x14002DFBD, RegisterGamma, HOOK_CALL).install ()->quick ();

    // Skip the gamma ramp in RB_SwapBuffers() (the jnz on r_ignorehwgamma),
    // since we apply brightness ourselves.
    //
    Utils::Hook (0x14004FE26, 0x14004FFA4, HOOK_JUMP).install ()->quick ();
    Utils::Hook::Nop (0x14004FE2B, 1);

    Renderer::OnBackendFrame (Frame);
    Renderer::OnDeviceRecoveryBegin (Release);

    Scheduler::Loop (Detect, Scheduler::Pipeline::MAIN, 1000ms);
  }
}
