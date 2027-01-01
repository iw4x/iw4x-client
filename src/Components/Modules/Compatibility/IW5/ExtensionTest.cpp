#include "DynamicSpecular.hpp"
#include "Thermal.hpp"

#include <array>
#include <bit>
#include <map>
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

    using float4 = std::array<float, 4>;

    // A point: its clip space position and what the vertex shader passes
    // on as color0 and texcoord0 to texcoord5, which are the inputs the
    // light and thermal pixel shaders read.
    //
    struct vertex
    {
      float4 position;
      float4 color;
      float4 uv;
      float4 normal;
      float4 binormal;
      float4 tangent;
      float4 shadow;
      float4 eye;
    };

    const std::vector<unsigned int> vertex_shader
    {
      0xFFFE0300,
      0x0200001F, 0x80000000, 0x900F0000,
      0x0200001F, 0x80000005, 0x900F0001,
      0x0200001F, 0x80010005, 0x900F0002,
      0x0200001F, 0x80020005, 0x900F0003,
      0x0200001F, 0x80030005, 0x900F0004,
      0x0200001F, 0x80040005, 0x900F0005,
      0x0200001F, 0x80050005, 0x900F0006,
      0x0200001F, 0x80060005, 0x900F0007,
      0x0200001F, 0x80000000, 0xE00F0000,
      0x0200001F, 0x8000000A, 0xE00F0001,
      0x0200001F, 0x80000005, 0xE00F0002,
      0x0200001F, 0x80010005, 0xE00F0003,
      0x0200001F, 0x80020005, 0xE00F0004,
      0x0200001F, 0x80030005, 0xE00F0005,
      0x0200001F, 0x80040005, 0xE00F0006,
      0x0200001F, 0x80050005, 0xE00F0007,
      0x02000001, 0xE00F0000, 0x90E40000,
      0x02000001, 0xE00F0001, 0x90E40001,
      0x02000001, 0xE00F0002, 0x90E40002,
      0x02000001, 0xE00F0003, 0x90E40003,
      0x02000001, 0xE00F0004, 0x90E40004,
      0x02000001, 0xE00F0005, 0x90E40005,
      0x02000001, 0xE00F0006, 0x90E40006,
      0x02000001, 0xE00F0007, 0x90E40007,
      0x0000FFFF
    };

    // What a pass's arguments bind: a texture per sampler name or code
    // sampler, a value per constant. Textures are 1x1, so every coordinate
    // samples the same value.
    //
    struct bindings
    {
      std::map<unsigned int, float4> material_textures;
      std::map<unsigned int, float4> code_textures;
      std::map<unsigned int, float4> material_constants;
      std::map<unsigned int, float4> code_constants;
    };

    class harness
    {
    public:
      harness (IDirect3DDevice9* device, const char* name)
        : device_ (device), name_ (name)
      {
      }

      bool
      setup (unsigned int n)
      {
        n_ = n;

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

        std::vector<D3DVERTEXELEMENT9> elements {{0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}};

        for (BYTE i (0); i != 7; ++i)
          elements.push_back ({0, static_cast<WORD> (16 * (i + 1)), D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, i});

        elements.push_back (D3DDECL_END ());

        if (FAILED (hr = device_->CreateVertexDeclaration (elements.data (), &decl)))
          return fail ("CreateVertexDeclaration", hr);

        declaration_.reset (decl);
        return true;
      }

      // Draw the points with the pass's pixel shader and arguments and
      // return each point's output color.
      //
      std::optional<std::vector<float4>>
      draw (const Game::MaterialPass& pass, const bindings& b, std::vector<vertex> points)
      {
        HRESULT hr;

        const Game::MaterialPixelShader* shader (pass.pixelShader);

        if (shader == nullptr || shader->prog.loadDef.program == nullptr)
        {
          Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: the pass has no pixel shader program\n", name_);
          return std::nullopt;
        }

        IDirect3DPixelShader9* p (nullptr);

        if (FAILED (hr = device_->CreatePixelShader (reinterpret_cast<const DWORD*> (shader->prog.loadDef.program), &p)))
        {
          fail ("CreatePixelShader", hr);
          return std::nullopt;
        }

        com_ptr<IDirect3DPixelShader9> ps (p);
        std::vector<com_ptr<IDirect3DTexture9>> textures;

        int count (pass.perPrimArgCount + pass.perObjArgCount + pass.stableArgCount);

        for (int i (0); i != count; ++i)
        {
          const Game::MaterialShaderArgument& a (pass.args[i]);

          auto find ([this, &a] (const std::map<unsigned int, float4>& m, unsigned int key) -> const float4*
          {
            auto j (m.find (key));

            if (j == m.end ())
            {
              Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: the pass binds argument type {} {:#x} to register {}, which the test doesn't supply\n",
                                  name_, static_cast<unsigned int> (a.type), key, a.dest);
              return nullptr;
            }

            return &j->second;
          });

          const float4* v (nullptr);

          switch (a.type)
          {
            case Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER:
            case Game::MTL_ARG_CODE_PIXEL_SAMPLER:
            {
              if (!(v = find (a.type == Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER ? b.material_textures : b.code_textures,
                              a.type == Game::MTL_ARG_MATERIAL_PIXEL_SAMPLER ? a.u.nameHash : a.u.codeSampler)))
                return std::nullopt;

              com_ptr<IDirect3DTexture9> t (texture (*v));

              if (t == nullptr)
                return std::nullopt;

              device_->SetTexture (a.dest, t.get ());
              device_->SetSamplerState (a.dest, D3DSAMP_MINFILTER, D3DTEXF_POINT);
              device_->SetSamplerState (a.dest, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
              device_->SetSamplerState (a.dest, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
              device_->SetSamplerState (a.dest, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
              device_->SetSamplerState (a.dest, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
              device_->SetSamplerState (a.dest, D3DSAMP_SRGBTEXTURE, FALSE);
              textures.push_back (std::move (t));
              break;
            }
            case Game::MTL_ARG_CODE_PIXEL_CONST:
            {
              if (!(v = find (b.code_constants, a.u.codeConst.index)))
                return std::nullopt;

              device_->SetPixelShaderConstantF (a.dest, v->data (), 1);
              break;
            }
            case Game::MTL_ARG_MATERIAL_PIXEL_CONST:
            {
              if (!(v = find (b.material_constants, a.u.nameHash)))
                return std::nullopt;

              device_->SetPixelShaderConstantF (a.dest, v->data (), 1);
              break;
            }
            case Game::MTL_ARG_LITERAL_PIXEL_CONST:
            {
              device_->SetPixelShaderConstantF (a.dest, a.u.literalConst, 1);
              break;
            }
            default:
              break;
          }
        }

        for (unsigned int i (0); i != points.size (); ++i)
          points[i].position = {(2.0f * (static_cast<float> (i) + 0.5f)) / static_cast<float> (n_) - 1.0f, 0.0f, 0.5f, 1.0f};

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

        device_->SetVertexDeclaration (declaration_.get ());
        device_->SetVertexShader (vertex_shader_.get ());
        device_->SetPixelShader (ps.get ());

        device_->Clear (0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
        device_->BeginScene ();
        device_->DrawPrimitiveUP (D3DPT_POINTLIST, static_cast<UINT> (points.size ()), points.data (), sizeof (vertex));
        device_->EndScene ();

        device_->SetPixelShader (nullptr);

        for (DWORD s (0); s != 16; ++s)
          device_->SetTexture (s, nullptr);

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
        std::vector<float4> r (points.size ());

        for (std::size_t i (0); i != points.size (); ++i)
          std::memcpy (r[i].data (), f + i * 4, sizeof (float4));

        readback_->UnlockRect ();
        return r;
      }

    private:
      bool
      fail (const char* what, HRESULT hr)
      {
        Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: {} failed ({:#x})\n", name_, what, static_cast<unsigned int> (hr));
        return false;
      }

      com_ptr<IDirect3DTexture9>
      texture (const float4& v)
      {
        HRESULT hr;
        IDirect3DTexture9* s (nullptr);

        if (FAILED (hr = device_->CreateTexture (1, 1, 1, 0, D3DFMT_A32B32G32R32F, D3DPOOL_SYSTEMMEM, &s, nullptr)))
        {
          fail ("CreateTexture", hr);
          return nullptr;
        }

        com_ptr<IDirect3DTexture9> staging (s);

        D3DLOCKED_RECT l;

        if (FAILED (hr = staging->LockRect (0, &l, nullptr, 0)))
        {
          fail ("LockRect", hr);
          return nullptr;
        }

        // The format stores red, green, blue and alpha in that order.
        //
        std::memcpy (l.pBits, v.data (), sizeof (float4));
        staging->UnlockRect (0);

        IDirect3DTexture9* t (nullptr);

        if (FAILED (hr = device_->CreateTexture (1, 1, 1, 0, D3DFMT_A32B32G32R32F, D3DPOOL_DEFAULT, &t, nullptr)))
        {
          fail ("CreateTexture", hr);
          return nullptr;
        }

        com_ptr<IDirect3DTexture9> r (t);

        if (FAILED (hr = device_->UpdateTexture (staging.get (), r.get ())))
        {
          fail ("UpdateTexture", hr);
          return nullptr;
        }

        return r;
      }

      IDirect3DDevice9* device_;
      const char* name_;
      unsigned int n_ = 0;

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

    // The measured difference between the device and the reference:
    // absolute, and relative to the reference where that isn't tiny.
    //
    struct error
    {
      unsigned int channels = 0;
      double absolute = 0;
      double relative = 0;

      void
      add (double gpu, double reference)
      {
        ++channels;

        double d (std::fabs (gpu - reference));
        absolute = std::max (absolute, d);

        if (std::fabs (reference) > 1e-3)
          relative = std::max (relative, d / std::fabs (reference));
      }
    };

    using vec3 = std::array<double, 3>;

    double dot (const vec3& a, const vec3& b) {return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];}
    vec3 scale (const vec3& a, double s) {return {a[0] * s, a[1] * s, a[2] * s};}
    vec3 sum (const vec3& a, const vec3& b) {return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};}
    vec3 xyz (const float4& v) {return {v[0], v[1], v[2]};}
    vec3 normalize (const vec3& a) {return scale (a, 1.0 / std::sqrt (dot (a, a)));}
    double saturate (double x) {return std::clamp (x, 0.0, 1.0);}

    // The inputs of one dynamic light specular case.
    //
    struct light_case
    {
      float4 color_map;
      float4 normal_map;
      float4 specular_map;
      float4 detail_map;
      float4 attenuation;
      float4 shadow_map;

      float4 position;
      float4 diffuse;
      float4 specular;
      float4 direction;
      float4 factors;
      float4 env;
      float4 detail_scale;
      float4 shadow_adjust;
    };

    // IW5's light pass, written from its equations rather than its
    // instructions, in double precision.
    //
    vec3
    reference_light (const light_case& c, const vertex& v, DynamicLight light, const DynamicSpecular::Set& set)
    {
      // IW5's literals, as the single precision values its programs hold.
      //
      auto f ([] (unsigned int bits) {return static_cast<double> (std::bit_cast<float> (bits));});

      const double kx (f (0x40828F5C)), ky (f (0x40821084)), kz (f (0xC0051EB8)), kw (f (0xC0042108));
      const double gloss_scale (f (0x41160A50)), gloss_bias (f (0x40E00000)), lobe_bias (f (0xBF7FCED9)), log2e (f (0x3FB8AA3B));

      vec3 n;

      if (set.normal_map || set.detail == SurfaceDetail::normal)
      {
        double x (0), y (0);

        if (set.normal_map)
        {
          x = c.normal_map[3] * kx + kz;
          y = c.normal_map[1] * ky + kw;
        }

        if (set.detail == SurfaceDetail::normal)
        {
          x += c.detail_map[3] * kx + kz;
          y += c.detail_map[1] * ky + kw;
        }

        n = normalize (sum (sum (xyz (v.normal), scale (xyz (v.tangent), x)), scale (xyz (v.binormal), y)));
      }
      else
        n = normalize (xyz (v.normal));

      vec3 view (normalize (xyz (v.eye)));
      double nv (dot (view, n));
      vec3 reflection (sum (scale (n, -2.0 * nv), view));
      double t (std::pow (1.0 - std::fabs (nv), c.env[2]));
      double fresnel (c.env[1] * t + c.env[0] * (1.0 - t));

      vec3 to_light (sum (xyz (c.position), scale (xyz (v.eye), -1.0)));
      double distance (std::sqrt (dot (to_light, to_light)));
      vec3 l (scale (to_light, 1.0 / distance));
      vec3 attenuation {c.attenuation[0] * c.attenuation[0], c.attenuation[1] * c.attenuation[1], c.attenuation[2] * c.attenuation[2]};

      double exponent (std::exp2 (c.specular_map[3] * gloss_scale) + gloss_bias);
      double lobe (saturate (std::exp2 ((dot (reflection, l) + lobe_bias) * exponent * log2e)));

      vec3 color;

      for (int k (0); k != 3; ++k)
      {
        double albedo (c.color_map[k]);

        if (set.detail == SurfaceDetail::color)
          albedo += (c.detail_map[k] - 0.5) * c.color_map[3];

        albedo *= v.color[k];
        albedo *= albedo;

        double s (lobe * c.specular[k] * c.specular_map[k] * c.specular_map[k] * fresnel);
        double d (saturate (dot (l, n)) * c.diffuse[k]);

        color[k] = albedo * d + s;
      }

      vec3 light_amount (attenuation);

      if (light != DynamicLight::omni)
      {
        double cone (saturate (dot (l, xyz (c.direction)) * c.factors[0] + c.factors[1]));
        double falloff (std::pow (cone, c.factors[2]));
        double shadow (1.0);

        if (light == DynamicLight::spot_shadow)
        {
          double lit (c.shadow_map[0] >= v.shadow[2] ? 1.0 : 0.0);
          shadow = c.factors[3] * (lit - 1.0) + 1.0;
        }

        light_amount = cone <= 0.0 ? vec3 {0, 0, 0} : scale (attenuation, falloff * shadow);
      }

      return {v.normal[3] * light_amount[0] * color[0],
              v.normal[3] * light_amount[1] * color[1],
              v.normal[3] * light_amount[2] * color[2]};
    }

    // Points around a surface facing the viewer, with a light in front of
    // it at several distances and angles.
    //
    std::vector<vertex>
    light_points ()
    {
      std::vector<vertex> r;

      for (float a: {0.0f, 0.3f, 0.7f, 1.1f, 1.4f})
        for (float b: {-0.6f, 0.0f, 0.5f})
          for (float fog: {1.0f, 0.6f})
          {
            vertex v {};
            v.color = {1.0f, 0.9f, 0.8f, 1.0f};
            v.uv = {0.25f, 0.75f, 0.0f, 0.0f};
            v.normal = {std::sin (b), 0.0f, -std::cos (b), fog};
            v.binormal = {0.0f, 1.0f, 0.0f, 0.0f};
            v.tangent = {std::cos (b), 0.0f, std::sin (b), 0.0f};
            v.shadow = {0.5f, 0.5f, 0.5f, 1.0f};
            v.eye = {std::sin (a) * 120.0f, 8.0f * b, std::cos (a) * 120.0f, 1.0f};
            r.push_back (v);
          }

      // Then points whose normal mirrors the view into the light of the
      // cases below, tilted a little further each time, so that the
      // specular lobe itself is sampled from its peak down its sides. The
      // other points hardly ever see the lobe, since at a gloss of 1 the
      // exponent is about 967. Note that the surfaces lie beyond the light,
      // inside the spot's cone, which opens towards them.
      //
      const vec3 light {10.0, 20.0, 60.0};

      for (double x: {-10.0, 5.0})
        for (double y: {0.0, 15.0})
          for (double tilt: {0.0, 0.02, 0.05, 0.1, 0.2})
          {
            vec3 p {x, y, 150.0};
            vec3 h (normalize (sum (normalize (scale (p, -1.0)), normalize (sum (light, scale (p, -1.0))))));
            vec3 t (normalize (vec3 {h[2], 0.0, -h[0]}));
            vec3 n (normalize (sum (h, scale (t, std::tan (tilt)))));
            t = normalize (sum (t, scale (n, -dot (t, n))));
            vec3 b {n[1] * t[2] - n[2] * t[1], n[2] * t[0] - n[0] * t[2], n[0] * t[1] - n[1] * t[0]};

            auto f ([] (double v) {return static_cast<float> (v);});

            vertex v {};
            v.color = {1.0f, 1.0f, 1.0f, 1.0f};
            v.uv = {0.25f, 0.75f, 0.0f, 0.0f};
            v.normal = {f (n[0]), f (n[1]), f (n[2]), 1.0f};
            v.binormal = {f (b[0]), f (b[1]), f (b[2]), 0.0f};
            v.tangent = {f (t[0]), f (t[1]), f (t[2]), 0.0f};
            v.shadow = {0.5f, 0.5f, 0.5f, 1.0f};
            v.eye = {f (p[0]), f (p[1]), f (p[2]), 1.0f};
            r.push_back (v);
          }

      return r;
    }

    constexpr std::size_t mirror_points = 20;

    std::vector<light_case>
    light_cases ()
    {
      light_case base {};
      base.color_map = {0.6f, 0.5f, 0.4f, 0.7f};
      base.normal_map = {0.0f, 0.55f, 0.0f, 0.45f};
      base.specular_map = {0.8f, 0.7f, 0.6f, 0.5f};
      base.detail_map = {0.6f, 0.52f, 0.4f, 0.48f};
      base.attenuation = {0.9f, 0.9f, 0.9f, 1.0f};
      base.shadow_map = {1.0f, 0.0f, 0.0f, 0.0f};
      base.position = {10.0f, 20.0f, 60.0f, 1.0f / 500.0f};
      base.diffuse = {1.5f, 1.2f, 0.9f, 1.0f};
      base.specular = {2.0f, 1.8f, 1.6f, 1.0f};
      base.direction = {0.1f, 0.2f, -0.97f, 0.0f};
      base.factors = {4.0f, -2.5f, 2.0f, 0.75f};
      base.env = {0.2f, 1.3f, 5.0f, 2.3f};
      base.detail_scale = {4.0f, 4.0f, 0.0f, 0.0f};
      base.shadow_adjust = {0.001f, 0.0005f, -0.0005f, 0.001f};

      std::vector<light_case> r;

      light_case zero (base);
      zero.specular_map = {0.0f, 0.0f, 0.0f, 0.0f};
      r.push_back (zero);

      light_case full (base);
      full.specular_map = {1.0f, 1.0f, 1.0f, 1.0f};
      r.push_back (full);

      r.push_back (base);

      light_case rough (base);
      rough.specular_map = {0.9f, 0.9f, 0.9f, 0.1f};
      rough.position = {-40.0f, 5.0f, 20.0f, 1.0f / 200.0f};
      r.push_back (rough);

      light_case outside (base);
      outside.direction = {0.0f, 0.0f, 1.0f, 0.0f};
      r.push_back (outside);

      light_case shadowed (base);
      shadowed.shadow_map = {0.0f, 0.0f, 0.0f, 0.0f};
      r.push_back (shadowed);

      // The mirror cases: flat normal and detail maps, so that the mirror
      // points stay mirrors, with no specular, a broad lobe and a sharp
      // one.
      //
      light_case mirror (base);
      mirror.normal_map = {0.0f, 2.06452f / 4.06452f, 0.0f, 2.08f / 4.08f};
      mirror.detail_map = {0.5f, 2.06452f / 4.06452f, 0.5f, 2.08f / 4.08f};

      light_case dark (mirror);
      dark.specular_map = {0.0f, 0.0f, 0.0f, 0.0f};
      r.push_back (dark);

      light_case broad (mirror);
      broad.specular_map = {0.8f, 0.7f, 0.6f, 0.3f};
      r.push_back (broad);

      light_case sharp (mirror);
      sharp.specular_map = {0.8f, 0.7f, 0.6f, 0.9f};
      r.push_back (sharp);

      return r;
    }

    bindings
    light_bindings (const light_case& c)
    {
      bindings b;
      b.material_textures[Game::R_HashString ("colorMap")] = c.color_map;
      b.material_textures[Game::R_HashString ("normalMap")] = c.normal_map;
      b.material_textures[Game::R_HashString ("specularMap")] = c.specular_map;
      b.material_textures[Game::R_HashString ("detailMap")] = c.detail_map;
      b.code_textures[Game::TEXTURE_SRC_CODE_LIGHT_ATTENUATION] = c.attenuation;
      b.code_textures[Game::TEXTURE_SRC_CODE_SHADOWMAP_SPOT] = c.shadow_map;
      b.code_constants[Game::CONST_SRC_CODE_LIGHT_POSITION] = c.position;
      b.code_constants[Game::CONST_SRC_CODE_LIGHT_DIFFUSE] = c.diffuse;
      b.code_constants[Game::CONST_SRC_CODE_LIGHT_SPECULAR] = c.specular;
      b.code_constants[Game::CONST_SRC_CODE_LIGHT_SPOTDIR] = c.direction;
      b.code_constants[Game::CONST_SRC_CODE_LIGHT_SPOTFACTORS] = c.factors;
      b.code_constants[Game::CONST_SRC_CODE_SPOT_SHADOWMAP_PIXEL_ADJUST] = c.shadow_adjust;
      b.material_constants[Game::R_HashString ("envMapParms")] = c.env;
      b.material_constants[Game::R_HashString ("detailScale")] = c.detail_scale;
      return b;
    }
  }

  void
  TestDynamicSpecular (IDirect3DDevice9* device)
  {
    constexpr const char* name ("iw5SpecularSelfTest");

    device_state saved (device);

    if (FAILED (saved.result ()))
    {
      Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: CreateStateBlock failed ({:#x})\n", name, static_cast<unsigned int> (saved.result ()));
      return;
    }

    std::vector<vertex> points (light_points ());
    std::vector<light_case> cases (light_cases ());

    harness h (device, name);

    if (!h.setup (static_cast<unsigned int> (points.size ())))
      return;

    constexpr std::pair<Game::MaterialTechniqueType, DynamicLight> techniques[] =
    {
      {Game::TECHNIQUE_LIGHT_SPOT, DynamicLight::spot},
      {Game::TECHNIQUE_LIGHT_OMNI, DynamicLight::omni},
      {Game::TECHNIQUE_LIGHT_SPOT_SHADOW, DynamicLight::spot_shadow}
    };

    bool ok (true);
    unsigned int sets (0);

    for (const DynamicSpecular::Set& set: DynamicSpecular::sets)
    {
      const Game::XAssetEntry* e (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, set.name));

      if (e == nullptr || e->asset.header.techniqueSet == nullptr || e->zoneIndex == 0)
        continue;

      ++sets;

      for (const auto& [t, light]: techniques)
      {
        const Game::MaterialTechnique* technique (e->asset.header.techniqueSet->techniques[t]);

        if (technique == nullptr)
        {
          Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: {} has no technique {}\n", name, set.name, static_cast<int> (t));
          ok = false;
          continue;
        }

        error err;
        double zero_max (0), full_max (0), outside_max (0), shadowed_max (0), lit_max (0);
        std::vector<std::vector<float4>> outputs;

        for (std::size_t k (0); k != cases.size (); ++k)
        {
          std::optional<std::vector<float4>> gpu (h.draw (technique->passArray[0], light_bindings (cases[k]), points));

          if (!gpu)
            return;

          outputs.push_back (*gpu);

          for (std::size_t i (0); i != points.size (); ++i)
          {
            vec3 ref (reference_light (cases[k], points[i], light, set));

            for (int c (0); c != 3; ++c)
            {
              err.add ((*gpu)[i][c], ref[c]);

              double g (std::fabs ((*gpu)[i][c]));
              if (k < 6)
              {
                double& m (k == 0 ? zero_max : k == 1 ? full_max : k == 4 ? outside_max : k == 5 ? shadowed_max : lit_max);
                m = std::max (m, g);
              }
            }

            err.add ((*gpu)[i][3], 1.0);
          }
        }

        // What the specular term adds at the mirror points, the peak and
        // the sides of the lobe, over the same points without specular: if
        // the lobe were wrong, these would be too, and if it were missing,
        // they'd be 0.
        //
        double broad_peak (0), sharp_peak (0), sharp_side (0);

        for (std::size_t i (points.size () - mirror_points); i != points.size (); ++i)
        {
          double broad (0), sharp (0);

          for (int c (0); c != 3; ++c)
          {
            broad = std::max (broad, static_cast<double> (outputs[7][i][c] - outputs[6][i][c]));
            sharp = std::max (sharp, static_cast<double> (outputs[8][i][c] - outputs[6][i][c]));
          }

          // The tilts are 0, 0.02, 0.05, 0.1 and 0.2 radians; the first
          // two are still at the saturated top of a sharp lobe, so the side
          // is the last two.
          //
          std::size_t tilt ((i - (points.size () - mirror_points)) % 5);
          broad_peak = std::max (broad_peak, tilt == 0 ? broad : 0.0);
          sharp_peak = std::max (sharp_peak, tilt == 0 ? sharp : 0.0);
          sharp_side = std::max (sharp_side, tilt >= 3 ? sharp : 0.0);
        }

        // The tolerance: the device computes in single precision, with
        // exp2 and pow accurate to a few ulps, and the specular exponent
        // reaches 960, which carries a relative error of the argument
        // into the lobe almost a thousandfold.
        //
        bool passed (err.relative <= 2e-3 && err.absolute <= 2e-3 && (light == DynamicLight::omni || outside_max == 0.0) &&
                     broad_peak > 0.05 && sharp_side < 0.5 * sharp_peak);
        ok = ok && passed;

        Logger::Print ("{}: {} {}: {} channels; against the IW5 equations: max absolute {:.3g}, max relative {:.3g}; "
                       "largest output with zero specular {:.4g}, full specular {:.4g}, outside the cone {:.4g}, shadowed {:.4g}, lit {:.4g}; "
                       "specular added at the mirror peak: broad lobe {:.4g}, sharp lobe {:.4g}, sharp lobe off the peak {:.4g}: {}\n",
                       name, set.name, technique->name, err.channels, err.absolute, err.relative,
                       zero_max, full_max, outside_max, shadowed_max, lit_max, broad_peak, sharp_peak, sharp_side, passed ? "ok" : "FAILED");
      }
    }

    if (sets == 0)
    {
      Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: no dynamic light specular set is loaded\n", name);
      return;
    }

    Logger::Print ("{}: {} sets: {}\n", name, sets, ok ? "passed" : "FAILED");
  }

  void
  TestThermal (IDirect3DDevice9* device)
  {
    constexpr const char* name ("iw5ThermalSelfTest");

    device_state saved (device);

    if (FAILED (saved.result ()))
    {
      Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: CreateStateBlock failed ({:#x})\n", name, static_cast<unsigned int> (saved.result ()));
      return;
    }

    const Game::XAssetEntry* e (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_TECHNIQUE_SET, Thermal::technique_set));

    if (e == nullptr || e->asset.header.techniqueSet == nullptr || e->zoneIndex == 0)
    {
      Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}: {} is not loaded\n", name, Thermal::technique_set);
      return;
    }

    const Game::MaterialTechnique* technique (e->asset.header.techniqueSet->techniques[Game::TECHNIQUE_EMISSIVE]);
    const Game::MaterialPass& pass (technique->passArray[0]);

    // The heat map spans 0 to 1 with a point on either side of each end
    // of the 8-bit range; each point carries its own heat map value in the
    // same draw through its own texture, so we draw one point at a time
    // group by group instead.
    //
    std::vector<vertex> points (1);
    points[0].uv = {0.5f, 0.5f, 0.0f, 0.0f};

    harness h (device, name);

    if (!h.setup (1))
      return;

    error err;
    unsigned int cases (0);

    for (float heat: {0.0f, 1.0f / 255.0f, 0.25f, 0.5f, 0.75f, 254.0f / 255.0f, 1.0f})
      for (float nz: {0.0f, 0.5f, 1.0f})
        for (float detail: {0.0f, 0.3f, 1.0f})
          for (const float4& offset: {float4 {0.0f, 1.0f, 1.0f, 0.0f}, float4 {0.2f, 0.5f, 2.0f, 0.0f}, float4 {-0.5f, 4.0f, -1.0f, 0.0f}})
          {
            float4 heat_map {heat, heat * 0.5f, 1.0f - heat, 1.0f};
            float4 color_map {0.3f, 0.4f, 0.5f, heat};

            bindings b;
            b.material_textures[Game::R_HashString ("heatmap")] = heat_map;
            b.material_textures[Game::R_HashString ("normalMap")] = {0.5f, 0.5f, nz, 0.5f};
            b.material_textures[Game::R_HashString ("colorMap")] = color_map;
            b.material_constants[Game::R_HashString ("heatMapDetail")] = {detail, 0.0f, 0.0f, 0.0f};

            // The pass's literal holds IW5's defaults; the renderer
            // replaces it with the dvars in SetupPass, which we stand in
            // for by setting the register after the pass's arguments.
            //
            Game::MaterialPass p (pass);
            std::vector<Game::MaterialShaderArgument> args (pass.args, pass.args + pass.perPrimArgCount + pass.perObjArgCount + pass.stableArgCount);

            for (Game::MaterialShaderArgument& a: args)
              if (a.type == Game::MTL_ARG_LITERAL_PIXEL_CONST && a.dest == ThermalRegisters::color_offset)
                a.u.literalConst = const_cast<float*> (offset.data ());

            p.args = args.data ();

            std::optional<std::vector<float4>> gpu (h.draw (p, b, points));

            if (!gpu)
              return;

            for (int c (0); c != 3; ++c)
            {
              double v (heat_map[c] * static_cast<double> (offset[1]) + offset[0] + offset[2] * static_cast<double> (detail) * (nz - 0.5));
              err.add ((*gpu)[0][c], v * v);
            }

            err.add ((*gpu)[0][3], color_map[3]);
            ++cases;
          }

    bool passed (err.absolute <= 1e-5 && err.relative <= 1e-5);

    Logger::Print ("{}: {} cases, {} channels; against the IW5 equation: max absolute {:.3g}, max relative {:.3g}: {}\n",
                   name, cases, err.channels, err.absolute, err.relative, passed ? "passed" : "FAILED");
  }
}
