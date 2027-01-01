#include "ReflectionProbeShader.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <memory>

namespace Components::IW3
{
  namespace
  {
    template <typename T>
    concept com_object = requires (T* p) {p->Release ();};

    struct com_release
    {
      template <com_object T>
      void
      operator() (T* p) const noexcept
      {
        p->Release ();
      }
    };

    template <com_object T>
    using com_ptr = std::unique_ptr<T, com_release>;

    class device_state
    {
    public:
      explicit
      device_state (IDirect3DDevice9* device)
        : device_ (device)
      {
        IDirect3DStateBlock9* b (nullptr);
        IDirect3DSurface9* t (nullptr);
        IDirect3DSurface9* d (nullptr);

        result_ = device_->CreateStateBlock (D3DSBT_ALL, &b);
        block_.reset (b);

        device_->GetRenderTarget (0, &t);
        target_.reset (t);

        device_->GetDepthStencilSurface (&d);
        depth_.reset (d);
      }

      ~device_state ()
      {
        if (block_ != nullptr)
          block_->Apply ();

        if (target_ != nullptr)
          device_->SetRenderTarget (0, target_.get ());

        if (depth_ != nullptr)
          device_->SetDepthStencilSurface (depth_.get ());
      }

      device_state (const device_state&) = delete;
      device_state& operator= (const device_state&) = delete;

      HRESULT
      result () const noexcept {return result_;}

    private:
      IDirect3DDevice9* device_;
      HRESULT result_;
      com_ptr<IDirect3DStateBlock9> block_;
      com_ptr<IDirect3DSurface9> target_;
      com_ptr<IDirect3DSurface9> depth_;
    };

    struct vertex
    {
      float position[4];
      float probe[4];
    };

    constexpr unsigned int cube_size = 8;
    constexpr unsigned int cube_levels = 4;
    constexpr unsigned int fixtures = 4;

    constexpr unsigned int
    f32 (float f)
    {
      return std::bit_cast<unsigned int> (f);
    }

    const std::vector<unsigned int> vertex_shader
    {
      0xFFFE0300,
      0x0200001F, 0x80000000, 0x900F0000,
      0x0200001F, 0x80000005, 0x900F0001,
      0x0200001F, 0x80000000, 0xE00F0000,
      0x0200001F, 0x80000005, 0xE00F0001,
      0x02000001, 0xE00F0000, 0x90E40000,
      0x02000001, 0xE00F0001, 0x90E40001,
      0x0000FFFF
    };

    const std::vector<unsigned int> iw3_lit_decode
    {
      0x03000005, 0x80070000, 0x80FF0000, 0x80E40000
    };

    const std::vector<unsigned int> iw3_water_decode
    {
      0x03000005, 0x80070000, 0x80FF0000, 0x80E40000,
      0x03000005, 0x80170000, 0x80E40000, 0xA0000000
    };

    std::vector<unsigned int>
    pixel_shader (const std::vector<unsigned int>& decode)
    {
      std::vector<unsigned int> p {0xFFFF0300};
      std::vector<unsigned int> c {0x42415443, 28, 0, 0x300, 1, 28, 0, 0, 48, 3, 1, 0, 0};

      const char name[] = "reflectionProbeSampler\0\0";

      for (std::size_t i (0); i + 4 <= sizeof (name); i += 4)
      {
        unsigned int w;
        std::memcpy (&w, name + i, 4);
        c.push_back (w);
      }

      p.push_back (Common::Shader::comment_opcode | (static_cast<unsigned int> (c.size ()) << 16));
      p.insert (p.end (), c.begin (), c.end ());

      p.insert (p.end (),
                {
                  0x05000051, 0xA00F0000, f32 (4.0f), f32 (4.0f), f32 (4.0f), f32 (4.0f),
                  0x0200001F, 0x80000005, 0x900F0000,
                  0x0200001F, 0x98000000, 0xA00F0800,
                  0x0300005F, 0x800F0000, 0x90E40000, 0xA0E40800
                });

      p.insert (p.end (), decode.begin (), decode.end ());

      p.insert (p.end (),
                {
                  0x03000005, 0x80070000, 0x80E40000, 0x80E40000,
                  0x02000001, 0x800F0800, 0x80E40000,
                  Common::Shader::end_token
                });

      return p;
    }

    std::array<std::uint8_t, 4>
    texel (unsigned int fixture, unsigned int face, unsigned int level, unsigned int x, unsigned int y)
    {
      auto b ([] (unsigned int v) {return static_cast<std::uint8_t> (v);});

      switch (fixture)
      {
        case 0:
          return {b (255 - face * 40), b (level * 60), b (face * 50), b (40 + face * 30 + level * 5)};

        case 1:
        {
          bool on ((x + y + face) % 2 == 0);
          return {b (on ? 255 : 0), b (on ? 255 : 0), b (on ? 255 : 0), b (on ? 255 : 6)};
        }

        case 2:
          return {64, 200, b (x % 2 ? 255 : 30), b (x % 2 ? 255 : 20)};

        default:
        {
          unsigned int i ((face * 64 + level * 16 + y * 8 + x) * 37);
          return {b (255 - i), b (i >> 3), b (i), b (i * 7)};
        }
      }
    }

    std::array<float, 3>
    face_direction (unsigned int face, float s, float t)
    {
      switch (face)
      {
        case 0:  return {1, -t, -s};
        case 1:  return {-1, -t, s};
        case 2:  return {s, 1, t};
        case 3:  return {s, -1, -t};
        case 4:  return {s, -t, 1};
        default: return {-s, -t, -1};
      }
    }

    std::vector<vertex>
    probe_points ()
    {
      std::vector<vertex> r;

      for (unsigned int f (0); f != 6; ++f)
      {
        for (float lod: {0.0f, 0.5f, 1.0f, 1.5f, 2.25f, 3.0f})
        {
          for (unsigned int k (0); k != 33; ++k)
          {
            std::array<float, 3> d (face_direction (f, -1.0f + k / 16.0f, -1.0f + ((k * 7) % 33) / 16.0f));
            r.push_back ({{0, 0, 0.5f, 1}, {d[0], d[1], d[2], lod}});
          }
        }
      }

      const std::size_t n (r.size ());

      for (std::size_t i (0); i != n; ++i)
      {
        r[i].position[0] = (i + 0.5f) / n * 2.0f - 1.0f;
      }

      return r;
    }

    class self_test
    {
    public:
      explicit
      self_test (IDirect3DDevice9* device)
        : device_ (device), points_ (probe_points ()), n_ (static_cast<unsigned int> (points_.size ()))
      {
      }

      std::optional<bool>
      run ()
      {
        if (!setup ())
          return std::nullopt;

        bool passed (true);

        for (unsigned int fixture (0); fixture != fixtures; ++fixture)
        {
          for (ProbeDecode decode: {ProbeDecode::lit, ProbeDecode::water})
          {
            std::optional<bool> r (compare (fixture, decode));

            if (!r)
              return std::nullopt;

            passed = passed && *r;
          }
        }

        return passed;
      }

    private:
      bool
      fail (const char* what, HRESULT hr)
      {
        Logger::PrintError (Game::CON_CHANNEL_ERROR, "probeEncodingSelfTest: {} failed ({:#x})\n", what, static_cast<unsigned int> (hr));
        return false;
      }

      bool
      setup ()
      {
        HRESULT hr;
        IDirect3DSurface9* t (nullptr);
        IDirect3DSurface9* rb (nullptr);
        IDirect3DVertexShader9* vs (nullptr);
        IDirect3DVertexDeclaration9* decl (nullptr);

        if (FAILED (hr = device_->CreateRenderTarget (n_, 1, D3DFMT_A32B32G32R32F, D3DMULTISAMPLE_NONE, 0, FALSE, &t, nullptr)))
          return fail ("CreateRenderTarget", hr);

        target_.reset (t);

        if (FAILED (hr = device_->CreateOffscreenPlainSurface (n_, 1, D3DFMT_A32B32G32R32F, D3DPOOL_SYSTEMMEM, &rb, nullptr)))
          return fail ("CreateOffscreenPlainSurface", hr);

        readback_.reset (rb);

        if (FAILED (hr = device_->CreateVertexShader (reinterpret_cast<const DWORD*> (vertex_shader.data ()), &vs)))
          return fail ("CreateVertexShader", hr);

        vertex_shader_.reset (vs);

        const D3DVERTEXELEMENT9 elements[]
        {
          {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
          {0, 16, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
          D3DDECL_END ()
        };

        if (FAILED (hr = device_->CreateVertexDeclaration (elements, &decl)))
          return fail ("CreateVertexDeclaration", hr);

        declaration_.reset (decl);
        return true;
      }

      com_ptr<IDirect3DCubeTexture9>
      cube (unsigned int fixture, ProbeDecode decode, bool iw4)
      {
        HRESULT hr;
        IDirect3DCubeTexture9* s (nullptr);

        if (FAILED (hr = device_->CreateCubeTexture (cube_size, cube_levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &s, nullptr)))
        {
          fail ("CreateCubeTexture", hr);
          return nullptr;
        }

        com_ptr<IDirect3DCubeTexture9> staging (s);

        for (unsigned int face (0); face != 6; ++face)
        {
          for (unsigned int level (0); level != cube_levels; ++level)
          {
            fill (*staging, fixture, decode, iw4, face, level);
          }
        }

        IDirect3DCubeTexture9* c (nullptr);

        if (FAILED (hr = device_->CreateCubeTexture (cube_size, cube_levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &c, nullptr)))
        {
          fail ("CreateCubeTexture", hr);
          return nullptr;
        }

        com_ptr<IDirect3DCubeTexture9> r (c);

        if (FAILED (hr = device_->UpdateTexture (staging.get (), r.get ())))
        {
          fail ("UpdateTexture", hr);
          return nullptr;
        }

        return r;
      }

      void
      fill (IDirect3DCubeTexture9& t, unsigned int fixture, ProbeDecode decode, bool iw4, unsigned int face, unsigned int level)
      {
        D3DLOCKED_RECT l;
        auto f (static_cast<D3DCUBEMAP_FACES> (face));

        if (FAILED (t.LockRect (f, level, &l, nullptr, 0)))
          return;

        unsigned int s (cube_size >> level);
        unsigned int scale (decode == ProbeDecode::water ? 4 : 1);

        for (unsigned int y (0); y != s; ++y)
        {
          for (unsigned int x (0); x != s; ++x)
          {
            std::array<std::uint8_t, 4> v (texel (fixture, face, level, x, y));
            auto* p (static_cast<std::uint8_t*> (l.pBits) + y * l.Pitch + x * 4);

            if (iw4)
            {
              for (std::size_t k (0); k != 3; ++k)
              {
                v[k] = static_cast<std::uint8_t> (std::min (255u, (v[k] * static_cast<unsigned int> (v[3]) * scale + 127) / 255));
              }

              v[3] = 255;
            }

            p[0] = v[2];
            p[1] = v[1];
            p[2] = v[0];
            p[3] = v[3];
          }
        }

        t.UnlockRect (f, level);
      }

      std::optional<std::vector<float>>
      draw (const std::vector<unsigned int>& program, IDirect3DCubeTexture9* cube)
      {
        HRESULT hr;
        IDirect3DPixelShader9* p (nullptr);

        if (FAILED (hr = device_->CreatePixelShader (reinterpret_cast<const DWORD*> (program.data ()), &p)))
        {
          fail ("CreatePixelShader", hr);
          return std::nullopt;
        }

        com_ptr<IDirect3DPixelShader9> ps (p);

        device_->SetRenderTarget (0, target_.get ());
        device_->SetDepthStencilSurface (nullptr);

        D3DVIEWPORT9 viewport {0, 0, n_, 1, 0.0f, 1.0f};
        device_->SetViewport (&viewport);

        device_->SetRenderState (D3DRS_ZENABLE, FALSE);
        device_->SetRenderState (D3DRS_ALPHABLENDENABLE, FALSE);
        device_->SetRenderState (D3DRS_ALPHATESTENABLE, FALSE);
        device_->SetRenderState (D3DRS_CULLMODE, D3DCULL_NONE);
        device_->SetRenderState (D3DRS_COLORWRITEENABLE, 0xF);
        device_->SetRenderState (D3DRS_SRGBWRITEENABLE, FALSE);
        device_->SetRenderState (D3DRS_SCISSORTESTENABLE, FALSE);
        device_->SetRenderState (D3DRS_STENCILENABLE, FALSE);
        device_->SetRenderState (D3DRS_FOGENABLE, FALSE);
        device_->SetRenderState (D3DRS_POINTSIZE, f32 (1.0f));

        device_->SetTexture (0, cube);
        device_->SetSamplerState (0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        device_->SetSamplerState (0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        device_->SetSamplerState (0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
        device_->SetSamplerState (0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        device_->SetSamplerState (0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        device_->SetSamplerState (0, D3DSAMP_ADDRESSW, D3DTADDRESS_CLAMP);
        device_->SetSamplerState (0, D3DSAMP_SRGBTEXTURE, FALSE);
        device_->SetSamplerState (0, D3DSAMP_MAXMIPLEVEL, 0);

        device_->SetVertexDeclaration (declaration_.get ());
        device_->SetVertexShader (vertex_shader_.get ());
        device_->SetPixelShader (ps.get ());

        device_->Clear (0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
        device_->BeginScene ();
        device_->DrawPrimitiveUP (D3DPT_POINTLIST, n_, points_.data (), sizeof (vertex));
        device_->EndScene ();

        device_->SetPixelShader (nullptr);
        device_->SetTexture (0, nullptr);

        if (FAILED (hr = device_->GetRenderTargetData (target_.get (), readback_.get ())))
        {
          fail ("GetRenderTargetData", hr);
          return std::nullopt;
        }

        D3DLOCKED_RECT l;

        if (FAILED (hr = readback_->LockRect (&l, nullptr, D3DLOCK_READONLY)))
        {
          fail ("LockRect", hr);
          return std::nullopt;
        }

        const auto* f (static_cast<const float*> (l.pBits));
        std::vector<float> r (f, f + n_ * 4);

        readback_->UnlockRect ();
        return r;
      }

      std::optional<bool>
      compare (unsigned int fixture, ProbeDecode decode)
      {
        com_ptr<IDirect3DCubeTexture9> iw3 (cube (fixture, decode, false));
        com_ptr<IDirect3DCubeTexture9> iw4 (iw3 != nullptr ? cube (fixture, decode, true) : nullptr);

        if (iw4 == nullptr)
          return std::nullopt;

        std::vector<unsigned int> native (pixel_shader ({}));
        Common::Shader::Result patched (DecodeReflectionProbe (native.data (), native.size (), decode));

        if (!patched.program)
        {
          Logger::PrintError (Game::CON_CHANNEL_ERROR, "probeEncodingSelfTest: the patch failed: {}\n", patched.error);
          return std::nullopt;
        }

        std::optional<std::vector<float>> reference (draw (pixel_shader (decode == ProbeDecode::water ? iw3_water_decode : iw3_lit_decode), iw3.get ()));
        std::optional<std::vector<float>> variant (reference ? draw (*patched.program, iw3.get ()) : std::nullopt);
        std::optional<std::vector<float>> transform (variant ? draw (native, iw4.get ()) : std::nullopt);

        if (!transform)
          return std::nullopt;

        double variant_error (0);
        double transform_error (0);
        unsigned int equal (0);

        for (std::size_t i (0); i != n_ * 4; ++i)
        {
          if (i % 4 == 3)
            continue;

          float a ((*reference)[i]);
          float b ((*variant)[i]);
          float t ((*transform)[i]);

          variant_error = std::max (variant_error, std::fabs (std::sqrt (static_cast<double> (a)) - std::sqrt (static_cast<double> (b))));
          transform_error = std::max (transform_error, std::fabs (std::sqrt (static_cast<double> (a)) - std::sqrt (static_cast<double> (t))));

          if (std::memcmp (&a, &b, sizeof (float)) == 0)
            ++equal;
        }

        bool ok (variant_error <= 1e-6);

        Logger::Print ("probeEncodingSelfTest: fixture {} {}: IW3 against the variant {:.9f} ({} of {} channels equal), against the 11.3 transform {:.6f}: {}\n",
                       fixture,
                       decode == ProbeDecode::water ? "water" : "lit",
                       variant_error,
                       equal,
                       n_ * 3,
                       transform_error,
                       ok ? "ok" : "FAILED");

        return ok;
      }

      IDirect3DDevice9* device_;
      std::vector<vertex> points_;
      unsigned int n_;

      com_ptr<IDirect3DSurface9> target_;
      com_ptr<IDirect3DSurface9> readback_;
      com_ptr<IDirect3DVertexShader9> vertex_shader_;
      com_ptr<IDirect3DVertexDeclaration9> declaration_;
    };
  }

  void
  TestReflectionProbeDecode (IDirect3DDevice9* device)
  {
    device_state saved (device);

    if (FAILED (saved.result ()))
    {
      Logger::PrintError (Game::CON_CHANNEL_ERROR, "probeEncodingSelfTest: CreateStateBlock failed ({:#x})\n", static_cast<unsigned int> (saved.result ()));
      return;
    }

    std::optional<bool> passed (self_test (device).run ());

    if (passed)
      Logger::Print ("probeEncodingSelfTest: {}\n", *passed ? "passed" : "FAILED");
  }
}
