#include "ReflectionProbe.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <memory>

namespace Components::IW5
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

    struct vertex
    {
      float position[4];
      float probe[4];
    };

    constexpr unsigned int cube_size = 64;
    constexpr unsigned int cube_levels = 7;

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

    // A pixel shader that samples the probe in the direction the vertex
    // gives and at a level it computes from the gloss in the vertex's w,
    // then squares the sample, as the lit shaders do. IW5's computes the
    // level its way and scales the sample; IW4's writes its curve with a
    // negated constant, as IW4's specular shaders do.
    //
    std::vector<unsigned int>
    pixel_shader (bool iw5)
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

      if (iw5)
        p.insert (p.end (),
                  {
                    0x05000051, 0xA00F0000, f32 (-5.0f), f32 (4.5f), 0, f32 (1.0f),
                    0x05000051, 0xA00F0001, iw5_probe_scale, 0, 0, 0,
                    0x0200001F, 0x80000005, 0x900F0000,
                    0x0200001F, 0x98000000, 0xA00F0800,
                    0x02000001, 0x80070000, 0x90E40000,
                    0x04000004, 0x80080000, 0x90FF0000, 0xA0000000, 0xA0550000,
                    0x0300005F, 0x802F0001, 0x80E40000, 0xA0E40800,
                    0x03000005, 0x80270001, 0x80E40001, 0xA0000001
                  });
      else
        p.insert (p.end (),
                  {
                    0x05000051, 0xA00F0000, f32 (1.0f), f32 (8.0f), f32 (6.0f), 0,
                    0x0200001F, 0x80000005, 0x900F0000,
                    0x0200001F, 0x98000000, 0xA00F0800,
                    0x02000001, 0x80070000, 0x90E40000,
                    0x04000004, 0x80080000, 0x90FF0000, 0xA1550000, 0xA0AA0000,
                    0x0300005F, 0x802F0001, 0x80E40000, 0xA0E40800
                  });

      p.insert (p.end (),
                {
                  0x03000005, 0x80070001, 0x80E40001, 0x80E40001,
                  0x02000001, 0x800F0800, 0x80E40001,
                  Common::Shader::end_token
                });

      return p;
    }

    // The red channel names the level and the green one the face, so that
    // the level the device sampled can be read back from the result.
    //
    std::array<std::uint8_t, 4>
    texel (unsigned int face, unsigned int level, unsigned int x, unsigned int y)
    {
      unsigned int s (std::max (1u, cube_size >> level));
      return {static_cast<std::uint8_t> ((level + 1) * 32),
              static_cast<std::uint8_t> ((face + 1) * 32 + (x * 16) / s),
              static_cast<std::uint8_t> ((y * 64) / s),
              255};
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

    std::vector<float>
    glosses ()
    {
      std::vector<float> r;

      for (unsigned int i (0); i <= 40; ++i)
        r.push_back (i / 40.0f);

      for (float g: {0.7499f, 0.7501f, 0.8999f, 0.9001f, 0.05f, 0.15f, 0.35f, 0.55f})
        r.push_back (g);

      return r;
    }

    std::vector<vertex>
    probe_points ()
    {
      std::vector<vertex> r;

      for (unsigned int f (0); f != 6; ++f)
        for (float g: glosses ())
          for (unsigned int k (0); k != 5; ++k)
          {
            std::array<float, 3> d (face_direction (f, -0.8f + k * 0.4f, 0.6f - k * 0.3f));
            r.push_back ({{0, 0, 0.5f, 1}, {d[0], d[1], d[2], g}});
          }

      const std::size_t n (r.size ());

      for (std::size_t i (0); i != n; ++i)
        r[i].position[0] = (i + 0.5f) / n * 2.0f - 1.0f;

      return r;
    }

    unsigned int
    face_of (const float* d)
    {
      float ax (std::fabs (d[0])), ay (std::fabs (d[1])), az (std::fabs (d[2]));

      if (ax >= ay && ax >= az)
        return d[0] >= 0 ? 0 : 1;

      if (ay >= az)
        return d[1] >= 0 ? 2 : 3;

      return d[2] >= 0 ? 4 : 5;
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

        com_ptr<IDirect3DCubeTexture9> probe (cube ());

        if (probe == nullptr)
          return std::nullopt;

        std::vector<unsigned int> iw4 (pixel_shader (false));
        Common::Shader::Result level (SelectProbeLevel (iw4.data (), iw4.size ()));
        Common::Shader::Result decoded (level.program
                                     ? DecodeReflectionProbe (level.program->data (), level.program->size ())
                                     : Common::Shader::Result {});

        if (!decoded.program)
        {
          Logger::PrintError (Game::CON_CHANNEL_ERROR, "iw5ProbeSelfTest: the patch failed: {}{}\n", level.error, decoded.error);
          return std::nullopt;
        }

        std::optional<std::vector<float>> source (draw (pixel_shader (true), probe.get ()));
        std::optional<std::vector<float>> variant (source ? draw (*decoded.program, probe.get ()) : std::nullopt);
        std::optional<std::vector<float>> material (variant ? draw (*level.program, probe.get ()) : std::nullopt);
        std::optional<std::vector<float>> native (material ? draw (iw4, probe.get ()) : std::nullopt);

        if (!native)
          return std::nullopt;

        unsigned int equal (0);
        double level_error (0);
        double native_level_error (0);
        double face_error (0);
        double scale_error (0);

        for (unsigned int i (0); i != n_; ++i)
        {
          const float* a (&(*source)[i * 4]);
          const float* b (&(*variant)[i * 4]);
          const float* m (&(*material)[i * 4]);
          const float* w (&(*native)[i * 4]);
          float g (points_[i].probe[3]);

          for (unsigned int k (0); k != 3; ++k)
            if (std::memcmp (&a[k], &b[k], sizeof (float)) == 0)
              ++equal;

          // The sampled red is the level's red interpolated between the two
          // levels the device filtered, so it gives back the level.
          //
          double red (std::sqrt (static_cast<double> (m[0])) * 255.0 / 32.0 - 1.0);
          double expected (std::clamp (4.5 - 5.0 * g, 0.0, 6.0));
          level_error = std::max (level_error, std::fabs (red - expected));

          double native_red (std::sqrt (static_cast<double> (w[0])) * 255.0 / 32.0 - 1.0);
          double native_expected (std::clamp (6.0 - 8.0 * g, 0.0, 6.0));
          native_level_error = std::max (native_level_error, std::fabs (native_red - native_expected));

          double green (std::sqrt (static_cast<double> (m[1])) * 255.0 / 32.0 - 1.0);
          face_error = std::max (face_error, std::fabs (std::floor (green) - face_of (points_[i].probe)));

          for (unsigned int k (0); k != 3; ++k)
            if (m[k] > 0)
              scale_error = std::max (scale_error, std::fabs (static_cast<double> (a[k]) / m[k] - 2.0));
        }

        bool ok (equal == n_ * 3 && level_error <= 1.0 / 16 && native_level_error <= 1.0 / 16 && face_error == 0 && scale_error <= 1e-6);

        Logger::Print ("iw5ProbeSelfTest: {} samples; IW5 against the variant on an IW5 world: {} of {} channels equal; "
                       "level sampled against 4.5 - 5g: {:.6f}; IW4's against 6 - 8g: {:.6f}; face errors {}; "
                       "IW5 world decode against the IW4 world: 2 within {:.9f}: {}\n",
                       n_,
                       equal,
                       n_ * 3,
                       level_error,
                       native_level_error,
                       face_error,
                       scale_error,
                       ok ? "ok" : "FAILED");

        return ok;
      }

    private:
      bool
      fail (const char* what, HRESULT hr)
      {
        Logger::PrintError (Game::CON_CHANNEL_ERROR, "iw5ProbeSelfTest: {} failed ({:#x})\n", what, static_cast<unsigned int> (hr));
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
      cube ()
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
          for (unsigned int level (0); level != cube_levels; ++level)
          {
            D3DLOCKED_RECT l;
            auto f (static_cast<D3DCUBEMAP_FACES> (face));

            if (FAILED (staging->LockRect (f, level, &l, nullptr, 0)))
              continue;

            unsigned int size (std::max (1u, cube_size >> level));

            for (unsigned int y (0); y != size; ++y)
              for (unsigned int x (0); x != size; ++x)
              {
                std::array<std::uint8_t, 4> v (texel (face, level, x, y));
                auto* p (static_cast<std::uint8_t*> (l.pBits) + y * l.Pitch + x * 4);
                p[0] = v[2];
                p[1] = v[1];
                p[2] = v[0];
                p[3] = v[3];
              }

            staging->UnlockRect (f, level);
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

        // The state the renderer binds probes with (0x72): linear filtering
        // within and between levels, coordinates clamped.
        //
        device_->SetTexture (0, cube);
        device_->SetSamplerState (0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        device_->SetSamplerState (0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        device_->SetSamplerState (0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
        device_->SetSamplerState (0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        device_->SetSamplerState (0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        device_->SetSamplerState (0, D3DSAMP_ADDRESSW, D3DTADDRESS_WRAP);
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

      IDirect3DDevice9* device_;
      std::vector<vertex> points_;
      unsigned int n_;

      com_ptr<IDirect3DSurface9> target_;
      com_ptr<IDirect3DSurface9> readback_;
      com_ptr<IDirect3DVertexShader9> vertex_shader_;
      com_ptr<IDirect3DVertexDeclaration9> declaration_;
    };

    class device_state
    {
    public:
      explicit
      device_state (IDirect3DDevice9* device)
        : device_ (device)
      {
        IDirect3DStateBlock9* b (nullptr);
        IDirect3DSurface9* t (nullptr);

        result_ = device_->CreateStateBlock (D3DSBT_ALL, &b);
        block_.reset (b);

        device_->GetRenderTarget (0, &t);
        target_.reset (t);

        IDirect3DSurface9* d (nullptr);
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
  }

  void
  TestReflectionProbe (IDirect3DDevice9* device)
  {
    device_state saved (device);

    if (FAILED (saved.result ()))
    {
      Logger::PrintError (Game::CON_CHANNEL_ERROR, "iw5ProbeSelfTest: CreateStateBlock failed ({:#x})\n", static_cast<unsigned int> (saved.result ()));
      return;
    }

    std::optional<bool> passed (self_test (device).run ());

    if (passed)
      Logger::Print ("iw5ProbeSelfTest: {}\n", *passed ? "passed" : "FAILED");
  }
}
