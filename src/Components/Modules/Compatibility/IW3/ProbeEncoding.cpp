#include "Components/Modules/AssetHandler.hpp"
#include "Components/Modules/Dedicated.hpp"
#include "ProbeEncoding.hpp"
#include "Components/Modules/Renderer.hpp"
#include "Components/Modules/Scheduler.hpp"

#include <array>
#include <atomic>
#include <bit>
#include <unordered_map>
#include <unordered_set>

namespace Components
{
  namespace
  {
    // We need a place in the renderer where we can substitute the pixel
    // shader used by a material pass without having to modify the material
    // itself. R_SetupPass() is where the renderer ordinarily establishes
    // the state necessary for drawing a pass, including binding its pixel
    // shader to the device.
    //
    // Note that at this point the reflection probe image that will be used
    // for drawing a particular surface may not have been bound yet. The
    // functions responsible for drawing the surfaces take care of that
    // subsequently, obtaining the appropriate probe from the current
    // world's array of reflection probes.
    //
    // This arrangement suits us quite well since the shader variant we
    // want to use is a function of the encoding of the world's probes
    // and is independent of which particular probe will end up being
    // sampled. We can make the substitution here and leave the rest of
    // the drawing mechanism to establish the actual probe binding as it
    // normally would.
    //
    constexpr std::uintptr_t setup_pass = 0x14006BD30;
    constexpr std::uintptr_t setup_pass_calls[] = {
      0x14003A600, 0x140049897, 0x140050904, 0x140050A58, 0x140050B72,
      0x140050CA2, 0x140050DD2, 0x140050F05, 0x140051054, 0x14005118D,
      0x1400512EA, 0x14005143A, 0x14005155C, 0x1400516A6, 0x140054FD4
    };

    // Having constructed a modified pixel shader program, we end up in
    // much the same situation as the game when it encounters a pixel
    // shader load definition in a fastfile.
    //
    // The game already has a function that knows how to turn this load
    // definition into the corresponding Direct3D shader object. It takes
    // care of acquiring the device lock and establishing whether the
    // renderer for which the program was compiled is the one currently
    // being used.
    //
    // We use this function to create our variants so that the resulting
    // shader objects are created under the same conditions as the game's
    // own material shaders.
    //
    constexpr std::uintptr_t create_pixel_shader = 0x14001A4C0;

    constexpr unsigned char custom_sampler_reflection_probe = 1;

    // The decision to use the IW3 reflection probe decode originates
    // outside the render thread. In particular, we need to invalidate
    // that decision when the database brings in another world and
    // establish it again once the main thread has had an opportunity
    // to examine the corresponding compatibility record.
    //
    // The render thread observes the result of this decision when setting
    // up a material pass. It is also responsible for maintaining the
    // shader variants derived from the programs available at the time
    // the decision was made.
    //
    // We use a generation counter to indicate that those variants may
    // no longer be usable. This allows the database and main threads to
    // request their invalidation without having to concern themselves
    // with the lifetime of renderer resources.
    //
    std::atomic<bool> active (false);
    std::atomic<unsigned int> generation (0);

    // One thing we need to account for here is that the world for which
    // we have established the probe encoding may not remain the world
    // being drawn by the renderer.
    //
    // For example, we may have established that a world contains IW3
    // reflection probes and subsequently leave the level before the
    // main thread gets another opportunity to evaluate the compatibility
    // state. Merely remembering that we last encountered an IW3 world
    // would then be insufficient to establish how a probe sampled by the
    // next material pass is supposed to be decoded.
    //
    // The renderer maintains a pointer to the GfxWorldDraw belonging to
    // the world from which it obtains its reflection probes. R_LoadWorld()
    // establishes this pointer when making a world available to the
    // renderer, and the corresponding release code clears it when the
    // renderer lets go of the world.
    //
    // We retain the identity of the world for which we read the record
    // and require it to agree with the world currently held by the
    // renderer before enabling the IW3 decode. This way an encoding
    // decision made for a world that has since gone away cannot carry
    // over to an unrelated world merely on account of us not having
    // evaluated the new one yet.
    //
    std::atomic<const Game::GfxWorld*> active_world (nullptr);
    Game::GfxWorldDraw* const* const renderer_draw (
      reinterpret_cast<Game::GfxWorldDraw* const*> (0x148CC8028));

    // R_LoadWorld() obtains the address of the GfxWorldDraw by adding
    // 0x78 to the address of the GfxWorld. Since below we go through
    // this operation in reverse to recover the world from the draw
    // structure, make sure our declaration of GfxWorld agrees with
    // the layout assumed by the executable.
    //
    static_assert (offsetof (Game::GfxWorld, draw) == 0x78);

    const Game::GfxWorld*
    renderer_world ()
    {
      auto* d (*renderer_draw);
      return d != nullptr
        ? reinterpret_cast<const Game::GfxWorld*> (
            reinterpret_cast<const char*> (d) -
            offsetof (Game::GfxWorld, draw))
        : nullptr;
    }

    // We cannot assume that a world's compatibility record will already
    // be available by the time the world itself is added to the database.
    // The record is normally supplied by the mod's zone, which is loaded
    // again together with the UI zones during the initialization of
    // cgame. Depending on the order in which we get here, we may encounter
    // the record before the world or the world before the record.
    //
    // We arrange for the addition of either asset to request another
    // evaluation of the compatibility state. The evaluation itself takes
    // place outside the database's asset addition callback, at which
    // point we can establish the relationship between the assets currently
    // available in the database.
    //
    std::atomic<bool> pending (false);

    // The identity of the renderer's world as of the last evaluation.
    // We use this to detect changes in the current world independently
    // of notifications from the database, which is useful in particular
    // when the renderer releases a world without another one immediately
    // taking its place.
    //
    // This state belongs to the main-thread evaluation of compatibility
    // records. The result exposed to the render thread is maintained
    // separately above.
    //
    const Game::GfxWorld* evaluated_world (nullptr);

    // The shader variant cache belongs to the render thread, including
    // the generation for which its contents were last established.
    //
    // Note that we cache the absence of a usable variant as well. Once we
    // have established that a shader requires no modification, or that
    // we cannot construct a usable variant for it, there is little reason
    // to repeat the work every time the corresponding material pass is
    // drawn.
    //
    // The exception to the render-thread ownership of this state is the
    // release that takes place as part of device recovery. At that point
    // the render thread is no longer drawing with these resources and
    // we can dispose of them before the renderer proceeds with the
    // recovery of the device.
    //
    unsigned int released_generation (0);
    std::unordered_map<const Game::MaterialPixelShader*,
                       std::unique_ptr<ProbeEncoding::Variant>> variants;
    std::unordered_set<const Game::MaterialPixelShader*> plain;
    std::unordered_set<const Game::MaterialPixelShader*> failed;

    // There is a somewhat non-obvious constraint on the lifetime of a
    // variant's shader structure that arises from the renderer's tracking
    // of the device state.
    //
    // The command buffer state remembers the last material pixel shader
    // that was bound to the device by the address of its asset structure.
    // When setting up another pass, the renderer can compare the address
    // of the shader required by the pass with the address recorded in the
    // command buffer state and dispense with a redundant device call if
    // the two are the same.
    //
    // Suppose we release one of our variants and subsequently allocate a
    // different variant at the same address. If the command buffer state
    // still contains that address from an earlier pass, the renderer may
    // conclude that the newly constructed shader is already bound to the
    // device. The address comparison would succeed even though the object
    // it originally referred to no longer exists.
    //
    // So we retain the storage occupied by a released variant's structure,
    // having disposed of its Direct3D shader object. This prevents that
    // address from being reused for another variant that the renderer
    // could mistake for the previous one.
    //
    // @@ We could conceivably reclaim this storage once we have established
    //    that none of the command buffer states retain references to these
    //    structures. For now we keep them around since the structures
    //    themselves are relatively small.
    //
    std::vector<std::unique_ptr<ProbeEncoding::Variant>> retired;

    std::string
    record_text (Game::RawFile* rawfile)
    {
      int n (Game::DB_GetRawFileLen (rawfile));

      if (n <= 0)
        return {};

      std::string r (static_cast<std::size_t> (n), '\0');
      Game::DB_GetRawBuffer (rawfile, r.data (), n);
      r.resize (std::strlen (r.c_str ()));

      return r;
    }
  }

  bool ProbeEncoding::
  Active ()
  {
    return active &&
           renderer_world () != nullptr &&
           renderer_world () == active_world;
  }

  void ProbeEncoding::
  Release ()
  {
    for (auto& [_, v]: variants)
    {
      if (v->shader.prog.ps != nullptr)
        v->shader.prog.ps->Release ();

      v->shader.prog.ps = nullptr;
      v->program = {};
      v->shader.prog.loadDef.program = nullptr;
      retired.push_back (std::move (v));
    }

    variants.clear ();
    plain.clear ();
    failed.clear ();

    released_generation = generation;
  }

  Game::MaterialPixelShader* ProbeEncoding::
  Find (const Game::MaterialPixelShader* shader)
  {
    if (auto i (variants.find (shader)); i != variants.end ())
    {
      if (i->second->source == shader->prog.loadDef.program &&
          i->second->source_size == shader->prog.loadDef.programSize)
        return &i->second->shader;

      // We appear to have encountered a shader at an address for which
      // we have already constructed a variant, but the program described
      // by the shader's load definition is no longer the one from which
      // we derived it.
      //
      // Presumably the asset that originally occupied this storage has
      // since been removed from the database and some other shader has
      // taken its place. Whatever compatibility transformation we applied
      // to the previous program has no bearing on the program we have
      // in front of us.
      //
      // We discard the cached association and proceed as we would for a
      // shader encountered for the first time. Note that we retain the
      // old variant's structure for the same reason we do in Release()
      // (see retired above), since there may still be a command buffer
      // state that remembers its address.
      //
      if (i->second->shader.prog.ps != nullptr)
        i->second->shader.prog.ps->Release ();

      i->second->shader.prog.ps = nullptr;
      retired.push_back (std::move (i->second));
      variants.erase (i);
    }

    if (plain.contains (shader) || failed.contains (shader))
      return nullptr;

    const auto& def (shader->prog.loadDef);
    const char* name (shader->name != nullptr ? shader->name : "");

    if (def.program == nullptr)
    {
      plain.insert (shader);
      return nullptr;
    }

    auto r (ProbeDecodeShader::Patch (def.program,
                                      def.programSize,
                                      ProbeDecodeShader::DecodeFor (name)));

    if (!r.program)
    {
      if (r.error.empty ())
        plain.insert (shader);
      else
      {
        // At this point we have established that the program contains
        // something that requires our intervention, but we haven't been
        // able to construct the corresponding IW3 variant.
        //
        // For now we allow the material pass to be drawn using its
        // original shader. Since the source probe images are encoded for
        // IW3, this may give us an incorrect reflection probe contribution
        // for any surface subsequently drawn with this shader.
        //
        // We issue a diagnostic identifying the shader and the part of
        // the transformation we couldn't account for. We remember the
        // failure so that drawing further surfaces with the same shader
        // doesn't repeatedly attempt the transformation and produce the
        // same diagnostic.
        //
        failed.insert (shader);

        Logger::PrintError (Game::CON_CHANNEL_ERROR,
                            "Pixel shader {} can't decode the world's IW3 "
                            "reflection probes and draws them the IW4 way: "
                            "it {}\n",
                            name,
                            r.error);
      }

      return nullptr;
    }

    auto v (std::make_unique<Variant> ());

    v->program = std::move (*r.program);
    v->name = std::string (name) + "_iw3probe";
    v->shader.name = v->name.c_str ();
    v->shader.prog.loadDef.program = v->program.data ();
    v->shader.prog.loadDef.programSize =
      static_cast<unsigned short> (v->program.size ());
    v->shader.prog.loadDef.loadForRenderer = def.loadForRenderer;
    v->source = def.program;
    v->source_size = def.programSize;

    Utils::Hook::Call<void (Game::MaterialPixelShader*)> (
      create_pixel_shader) (&v->shader);

    if (v->shader.prog.ps == nullptr)
    {
      failed.insert (shader);

      Logger::PrintError (Game::CON_CHANNEL_ERROR,
                          "Pixel shader {} can't decode the world's IW3 "
                          "reflection probes and draws them the IW4 way: "
                          "its variant could not be created\n",
                          name);

      return nullptr;
    }

    auto* s (&v->shader);

    variants.emplace (shader, std::move (v));

    return s;
  }

  void ProbeEncoding::
  SetupPass (Game::GfxCmdBufContext context, unsigned int passIndex)
  {
    auto original (
      Utils::Hook::Call<void (Game::GfxCmdBufContext, unsigned int)> (
        setup_pass));

    // The contents of the variant cache are only meaningful in the context
    // of the set of assets from which we constructed them. A change of
    // world normally involves a change in the set of loaded zones, and
    // the shader assets used as the keys in our cache may have ceased to
    // exist in the meantime.
    //
    // We defer the actual release of the variants to this point on the
    // render thread. The database and the main thread merely advance the
    // generation when they encounter a change that may invalidate the
    // assumptions under which the variants were constructed.
    //
    // Note that we do this before establishing whether the IW3 decode is
    // active for the current world. Leaving an IW3 world is sufficient
    // reason to dispose of the old variants, even if we won't need to
    // construct any replacements for the world we are about to draw.
    //
    if (released_generation != generation)
      Release ();

    if (!Active ())
      return original (context, passIndex);

    Game::GfxCmdBufState* state (context.state);

    const Game::MaterialPass& pass (state->technique->passArray[passIndex]);

    if ((pass.customSamplerFlags & custom_sampler_reflection_probe) == 0 ||
        pass.pixelShader == nullptr)
      return original (context, passIndex);

    Game::MaterialPixelShader* variant (Find (pass.pixelShader));

    if (variant == nullptr)
      return original (context, passIndex);

    // R_SetupPass() normally binds the pixel shader specified by the
    // material pass if its address differs from the one remembered in
    // the command buffer state.
    //
    // This becomes somewhat awkward in our case when consecutive passes
    // use the same shader variant. The device already has the shader we
    // want bound to it, but as far as R_SetupPass() is concerned the
    // recorded shader differs from the one specified by the pass.
    //
    // If we let it proceed with the usual shader binding, it would bind
    // the original shader only for us to immediately bind the variant
    // again. We would incur two redundant device calls every time we
    // set up such a pass.
    //
    // We can avoid this by temporarily arranging for the shader recorded
    // in the command buffer state to agree with the shader specified by
    // the pass. R_SetupPass() will conclude that the shader is already
    // bound and proceed with establishing the remainder of the pass state
    // without changing the pixel shader on the device.
    //
    // Once it returns, we restore the record of the shader that is
    // actually bound. It is significant that we do this since a subsequent
    // pass may require the original shader, in which case the renderer
    // needs to be able to establish that a different shader is presently
    // bound to the device.
    //
    if (state->pixelShader == variant)
    {
      state->pixelShader = pass.pixelShader;
      original (context, passIndex);
      state->pixelShader = variant;
      return;
    }

    original (context, passIndex);

    state->prim.device->SetPixelShader (variant->prog.ps);

    state->pixelShader = variant;
  }

  void ProbeEncoding::
  Evaluate ()
  {
    const Game::GfxWorld* current (renderer_world ());

    if (current != evaluated_world)
    {
      evaluated_world = current;
      ++generation;
    }

    active = false;
    active_world = nullptr;

    if (current == nullptr || current->name == nullptr)
      return;

    std::string w (current->name);
    std::string file (WorldCompatRecord::Name (w));
    auto* asset (Game::DB_FindXAssetEntry (Game::ASSET_TYPE_RAWFILE,
                                           file.c_str ()));

    if (asset == nullptr || asset->asset.header.rawfile == nullptr)
      return;

    WorldCompatRecord::Record record;
    if (auto error = WorldCompatRecord::Parse (
          record_text (asset->asset.header.rawfile), record))
    {
      Game::Com_Error (Game::ERR_DROP,
                       "World %s can't be drawn: its compatibility record "
                       "%s: %s",
                       w.c_str (),
                       file.c_str (),
                       error->c_str ());
      return;
    }

    for (const auto& c: record.unsupported_renderer)
    {
      Game::Com_Error (Game::ERR_DROP,
                       "World %s can't be drawn: its compatibility record "
                       "%s asks for \"%s\", which this version of IW4x "
                       "doesn't support",
                       w.c_str (),
                       file.c_str (),
                       c.c_str ());

      return;
    }

    for (const auto& c: record.unsupported_gameplay)
    {
      Game::Com_Error (Game::ERR_DROP,
                       "World %s can't be played: its compatibility record "
                       "%s asks for \"%s\", which this version of IW4x "
                       "doesn't support",
                       w.c_str (),
                       file.c_str (),
                       c.c_str ());

      return;
    }

    if (record.iw3_reflection_probes)
    {
      active_world = current;
      active = true;
      Logger::Print ("World {} has IW3 reflection probes; they are decoded "
                     "the IW3 way\n",
                     w);
    }
  }

  namespace
  {
    constexpr unsigned int
    f32 (float f)
    {
      return std::bit_cast<unsigned int> (f);
    }

    // We need very little from the vertex shader for the purposes of the
    // probe decoding test. Each vertex specifies the position of a sample
    // point in clip space and a four-component texture coordinate
    // describing the location at which we want to sample the cube.
    //
    // The vertex shader simply passes these through to the corresponding
    // position and texture coordinate outputs. In particular, there is
    // no transformation of the direction from which the cube is sampled,
    // and the explicit level of detail in the fourth component is
    // preserved for use by the pixel shader.
    //
    const std::vector<unsigned int> selftest_vs {
      0xFFFE0300,
      0x0200001F, 0x80000000, 0x900F0000,
      0x0200001F, 0x80000005, 0x900F0001,
      0x0200001F, 0x80000000, 0xE00F0000,
      0x0200001F, 0x80000005, 0xE00F0001,
      0x02000001, 0xE00F0000, 0x90E40000,
      0x02000001, 0xE00F0001, 0x90E40001,
      0x0000FFFF
    };

    // Construct a small pixel shader program containing the parts of a
    // stock material shader that are of interest to the probe decoding
    // transformation.
    //
    // The program includes a constant table identifying sampler s0 by
    // the name reflectionProbeSampler. This is significant since we want
    // the patcher to establish which sampler contains the probe by
    // interpreting the constant table, just as it would for an actual
    // material shader.
    //
    // The shader samples the cube at the coordinate supplied by the vertex
    // shader, executes the supplied decoding instructions, and squares
    // the resulting RGB value before writing it out. This last operation
    // gives the program the same relevant shape as the stock IW4 shader
    // programs that we are attempting to modify.
    //
    // By varying the instructions inserted between the sample and the
    // squaring operation, we can obtain a reference program containing
    // the IW3 decode directly and a stock-shaped program suitable for
    // passing to ProbeDecodeShader.
    //
    std::vector<unsigned int>
    selftest_ps (const std::vector<unsigned int>& decode)
    {
      std::vector<unsigned int> p {0xFFFF0300};

      std::vector<unsigned int> c {
        0x42415443, 28, 0, 0x300, 1, 28, 0, 0, 48, 3, 1, 0, 0
      };

      const char name[] = "reflectionProbeSampler\0\0";

      for (std::size_t i (0); i + 4 <= sizeof name; i += 4)
      {
        unsigned int w;
        std::memcpy (&w, name + i, 4);
        c.push_back (w);
      }

      p.push_back (0xFFFE | (unsigned (c.size ()) << 16));
      p.insert (p.end (), c.begin (), c.end ());

      p.insert (p.end (), {
        0x05000051, 0xA00F0000, f32 (4.0f), f32 (4.0f), f32 (4.0f), f32 (4.0f),
        0x0200001F, 0x80000005, 0x900F0000,
        0x0200001F, 0x98000000, 0xA00F0800,
        0x0300005F, 0x800F0000, 0x90E40000, 0xA0E40800
      });

      p.insert (p.end (), decode.begin (), decode.end ());

      p.insert (p.end (), {
        0x03000005, 0x80070000, 0x80E40000, 0x80E40000,
        0x02000001, 0x800F0800, 0x80E40000,
        0x0000FFFF
      });

      return p;
    }

    // The decoding operations as they appear in the IW3 shader programs,
    // expressed here independently of the code responsible for constructing
    // the shader variants.
    //
    // For an ordinary lit material the alpha component of the sampled
    // value acts as a multiplier for its RGB components. Water materials
    // perform an additional multiplication by four and saturate the
    // result. In terms of the sampled components, the two calculations
    // are respectively:
    //
    //   rgb = a * rgb
    //
    // And:
    //
    //   rgb = saturate (4 * a * rgb)
    //
    // Note that in both cases the calculation operates on the result of
    // sampling the texture, with any filtering having already taken place.
    // These instruction sequences give us the reference behaviour against
    // which we can compare the programs produced by the patcher.
    //
    const std::vector<unsigned int> iw3_lit {
      0x03000005, 0x80070000, 0x80FF0000, 0x80E40000
    };

    const std::vector<unsigned int> iw3_water {
      0x03000005, 0x80070000, 0x80FF0000, 0x80E40000,
      0x03000005, 0x80170000, 0x80E40000, 0xA0000000
    };

    struct SelfTestVertex
    {
      float position[4];
      float probe[4];
    };

    std::array<std::uint8_t, 4>
    selftest_texel (unsigned int fixture,
                    unsigned int face,
                    unsigned int level,
                    unsigned int x,
                    unsigned int y)
    {
      switch (fixture)
      {
      case 0:
        // Give each face and mip level distinguishable values.
        //
        return {std::uint8_t (255 - face * 40),
                std::uint8_t (level * 60),
                std::uint8_t (face * 50),
                std::uint8_t (40 + face * 30 + level * 5)};

      case 1:
      {
        // Vary the colour and its multiplier together across adjacent
        // texels.
        //
        bool b ((x + y + face) % 2 == 0);
        return {std::uint8_t (b ? 255 : 0),
                std::uint8_t (b ? 255 : 0),
                std::uint8_t (b ? 255 : 0),
                std::uint8_t (b ? 255 : 6)};
      }

      case 2:
        // Exercise the water decode across texels that produce saturated
        // and dark values.
        //
        return {64,
                200,
                std::uint8_t (x % 2 ? 255 : 30),
                std::uint8_t (x % 2 ? 255 : 20)};

      default:
      {
        // Exercise a wider range of independently varying channel values.
        //
        unsigned int i ((face * 64 + level * 16 + y * 8 + x) * 37);
        return {std::uint8_t (255 - i),
                std::uint8_t (i >> 3),
                std::uint8_t (i),
                std::uint8_t (i * 7)};
      }
      }
    }
  }

  void ProbeEncoding::
  SelfTest (IDirect3DDevice9* device)
  {
    // The question we are trying to answer with this test is whether
    // modifying the shader program to decode an IW3 reflection probe
    // reproduces the values that would have been obtained by sampling
    // the same probe in IW3.
    //
    // We could establish some of this by examining the instructions
    // produced by the patcher, but that would leave us relying on our
    // interpretation of how the instructions interact with the actual
    // texture sampling operation. Of particular interest here is the
    // filtering performed by the device since the relative order of
    // filtering and decoding is the reason for retaining the original
    // probe encoding in the first place.
    //
    // We construct a small cube texture with four mip levels and draw a
    // collection of points corresponding to positions on its faces and
    // at various levels of detail. The fractional levels of detail give
    // us the opportunity to exercise interpolation between mip levels
    // in addition to the filtering that takes place within a face.
    //
    // The points are drawn into a one-dimensional floating-point render
    // target so that every sample occupies a separate pixel and can be read
    // back individually without incurring the quantization associated
    // with an ordinary eight-bit render target.
    //
    // For each fixture we perform the same drawing operation three times.
    // The first program contains the IW3 decode as written in the original
    // shader. The second is obtained by passing a stock-shaped IW4 program
    // to ProbeDecodeShader. Both sample the original cube.
    //
    // The third program is the unmodified IW4 program sampling a different
    // representation of the same cube, obtained by applying the per-texel
    // transformation that we used in milestone 11.3 of the converter.
    //
    // This last case gives us some indication of the difference introduced
    // by performing the decode during conversion. Consider two adjacent
    // texels whose colour and alpha values are c0, a0 and c1, a1. For a
    // filtering weight t, decoding after filtering gives us:
    //
    //   ((1 - t) * c0 + t * c1) * ((1 - t) * a0 + t * a1)
    //
    // Decoding the individual texels and subsequently filtering them
    // gives us:
    //
    //   (1 - t) * c0 * a0 + t * c1 * a1
    //
    // These expressions don't necessarily give the same result. For the
    // water decode we have the further complication of saturation, whose
    // interaction with filtering is similarly dependent on the order in
    // which the operations take place.
    //
    // Note that all three programs retain the squaring operation performed
    // by the stock IW4 shading calculation. We are interested in whether
    // the compatibility transformation preserves the decoded contribution
    // at the point where the rest of that calculation would use it.
    //
    constexpr unsigned int size (8), levels (4);

    std::vector<SelfTestVertex> points;

    for (unsigned int f (0); f != 6; ++f)
    {
      for (float lod: {0.0f, 0.5f, 1.0f, 1.5f, 2.25f, 3.0f})
      {
        for (unsigned int k (0); k != 33; ++k)
        {
          float sc (-1.0f + k / 16.0f),
                tc (-1.0f + ((k * 7) % 33) / 16.0f);

          float d[3];

          switch (f)
          {
          case 0:
            d[0] = 1;
            d[1] = -tc;
            d[2] = -sc;
            break;

          case 1:
            d[0] = -1;
            d[1] = -tc;
            d[2] = sc;
            break;

          case 2:
            d[0] = sc;
            d[1] = 1;
            d[2] = tc;
            break;

          case 3:
            d[0] = sc;
            d[1] = -1;
            d[2] = -tc;
            break;

          case 4:
            d[0] = sc;
            d[1] = -tc;
            d[2] = 1;
            break;

          default:
            d[0] = -sc;
            d[1] = -tc;
            d[2] = -1;
            break;
          }

          points.push_back ({{0, 0, 0.5f, 1}, {d[0], d[1], d[2], lod}});
        }
      }
    }

    const unsigned int n (static_cast<unsigned int> (points.size ()));

    for (unsigned int i (0); i != n; ++i)
    {
      points[i].position[0] = (i + 0.5f) / n * 2.0f - 1.0f;
    }

    IDirect3DStateBlock9* block (nullptr);
    IDirect3DSurface9* old_target (nullptr);
    IDirect3DSurface9* old_depth (nullptr);
    IDirect3DSurface9* target (nullptr);
    IDirect3DSurface9* readback (nullptr);
    IDirect3DVertexShader9* vs (nullptr);
    IDirect3DVertexDeclaration9* decl (nullptr);
    std::vector<IDirect3DPixelShader9*> ps;
    std::vector<IDirect3DCubeTexture9*> textures;

    auto cleanup = [&]
    {
      if (block != nullptr)
      {
        block->Apply ();
        block->Release ();
      }

      if (old_target != nullptr)
      {
        device->SetRenderTarget (0, old_target);
        old_target->Release ();
      }

      if (old_depth != nullptr)
      {
        device->SetDepthStencilSurface (old_depth);
        old_depth->Release ();
      }

      for (auto* p: ps)
      {
        if (p != nullptr)
          p->Release ();
      }

      for (auto* t: textures)
      {
        if (t != nullptr)
          t->Release ();
      }

      if (target != nullptr)
        target->Release ();

      if (readback != nullptr)
        readback->Release ();

      if (vs != nullptr)
        vs->Release ();

      if (decl != nullptr)
        decl->Release ();
    };

    auto fail = [&] (const char* what, HRESULT hr)
    {
      Logger::PrintError (Game::CON_CHANNEL_ERROR,
                          "probeEncodingSelfTest: {} failed ({:#x})\n",
                          what,
                          static_cast<unsigned int> (hr));
      cleanup ();
    };

    HRESULT hr;
    if (FAILED (hr = device->CreateStateBlock (D3DSBT_ALL, &block)))
      return fail ("CreateStateBlock", hr);

    device->GetRenderTarget (0, &old_target);
    device->GetDepthStencilSurface (&old_depth);

    if (FAILED (hr = device->CreateRenderTarget (
                  n, 1, D3DFMT_A32B32G32R32F,
                  D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr)))
      return fail ("CreateRenderTarget", hr);

    if (FAILED (hr = device->CreateOffscreenPlainSurface (
                  n, 1, D3DFMT_A32B32G32R32F,
                  D3DPOOL_SYSTEMMEM, &readback, nullptr)))
      return fail ("CreateOffscreenPlainSurface", hr);

    if (FAILED (hr = device->CreateVertexShader (
                  reinterpret_cast<const DWORD*> (selftest_vs.data ()), &vs)))
      return fail ("CreateVertexShader", hr);

    const D3DVERTEXELEMENT9 elements[] = {
      {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT,
       D3DDECLUSAGE_POSITION, 0},
      {0, 16, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT,
       D3DDECLUSAGE_TEXCOORD, 0},
      D3DDECL_END ()
    };

    if (FAILED (hr = device->CreateVertexDeclaration (elements, &decl)))
      return fail ("CreateVertexDeclaration", hr);

    bool passed (true);

    for (unsigned int fixture (0); fixture != 4; ++fixture)
    {
      for (auto decode: {ProbeDecodeShader::Decode::lit,
                         ProbeDecodeShader::Decode::water})
      {
        // Construct two representations of the same fixture. The first
        // retains the colour and multiplier as they would have been
        // stored in an IW3 reflection probe image.
        //
        // For the second we reproduce the per-texel transformation used
        // by milestone 11.3 to make these images suitable for sampling
        // by the unmodified IW4 material shaders. We multiply each colour
        // component by the alpha component, including the additional
        // factor of four in the case of the water decode, and store the
        // resulting value back into the eight-bit colour component.
        //
        // Note that this necessarily incorporates both the rounding to
        // the precision of the destination image and any saturation
        // required to represent the result therein. The alpha component
        // can then be set to its maximum value since the multiplication
        // it originally represented has already been accounted for.
        //
        // Apart from this transformation the two cubes contain the same
        // fixture, with the same values assigned to the corresponding
        // faces and mip levels.
        //
        IDirect3DCubeTexture9* cubes[2] {};

        for (int t (0); t != 2; ++t)
        {
          IDirect3DCubeTexture9* staging (nullptr);

          if (FAILED (hr = device->CreateCubeTexture (
                        size, levels, 0, D3DFMT_A8R8G8B8,
                        D3DPOOL_SYSTEMMEM, &staging, nullptr)))
            return fail ("CreateCubeTexture", hr);

          for (unsigned int face (0); face != 6; ++face)
          {
            for (unsigned int level (0); level != levels; ++level)
            {
              D3DLOCKED_RECT r;

              if (FAILED (staging->LockRect (
                            static_cast<D3DCUBEMAP_FACES> (face),
                            level, &r, nullptr, 0)))
                continue;

              unsigned int s (size >> level);

              for (unsigned int y (0); y != s; ++y)
              {
                for (unsigned int x (0); x != s; ++x)
                {
                  auto v (selftest_texel (fixture, face, level, x, y));
                  auto* p (static_cast<std::uint8_t*> (r.pBits) +
                           y * r.Pitch + x * 4);

                  if (t == 1)
                  {
                    unsigned int m (
                      decode == ProbeDecodeShader::Decode::water ? 4 : 1);

                    for (int k (0); k != 3; ++k)
                    {
                      v[k] = std::uint8_t (
                        std::min (255u, (v[k] * unsigned (v[3]) * m + 127) /
                                        255));
                    }

                    v[3] = 255;
                  }

                  p[0] = v[2];
                  p[1] = v[1];
                  p[2] = v[0];
                  p[3] = v[3];
                }
              }

              staging->UnlockRect (
                static_cast<D3DCUBEMAP_FACES> (face), level);
            }
          }

          if (FAILED (hr = device->CreateCubeTexture (
                        size, levels, 0, D3DFMT_A8R8G8B8,
                        D3DPOOL_DEFAULT, &cubes[t], nullptr)))
          {
            staging->Release ();
            return fail ("CreateCubeTexture", hr);
          }

          textures.push_back (cubes[t]);

          hr = device->UpdateTexture (staging, cubes[t]);

          staging->Release ();

          if (FAILED (hr))
            return fail ("UpdateTexture", hr);
        }

        auto native (selftest_ps ({}));

        auto patched (ProbeDecodeShader::Patch (native.data (),
                                                native.size (),
                                                decode));

        if (!patched.program)
        {
          Logger::PrintError (Game::CON_CHANNEL_ERROR,
                              "probeEncodingSelfTest: the patch failed: {}\n",
                              patched.error);
          return cleanup ();
        }

        std::vector<unsigned int> programs[3] {
          selftest_ps (decode == ProbeDecodeShader::Decode::water
                       ? iw3_water
                       : iw3_lit),
          *patched.program,
          native
        };

        std::vector<float> results[3];

        for (int k (0); k != 3; ++k)
        {
          IDirect3DPixelShader9* p (nullptr);

          if (FAILED (hr = device->CreatePixelShader (
                        reinterpret_cast<const DWORD*> (programs[k].data ()),
                        &p)))
            return fail ("CreatePixelShader", hr);

          ps.push_back (p);

          device->SetRenderTarget (0, target);
          device->SetDepthStencilSurface (nullptr);

          D3DVIEWPORT9 viewport {0, 0, n, 1, 0.0f, 1.0f};

          device->SetViewport (&viewport);
          device->SetRenderState (D3DRS_ZENABLE, FALSE);
          device->SetRenderState (D3DRS_ALPHABLENDENABLE, FALSE);
          device->SetRenderState (D3DRS_ALPHATESTENABLE, FALSE);
          device->SetRenderState (D3DRS_CULLMODE, D3DCULL_NONE);
          device->SetRenderState (D3DRS_COLORWRITEENABLE, 0xF);
          device->SetRenderState (D3DRS_SRGBWRITEENABLE, FALSE);
          device->SetRenderState (D3DRS_SCISSORTESTENABLE, FALSE);
          device->SetRenderState (D3DRS_STENCILENABLE, FALSE);
          device->SetRenderState (D3DRS_FOGENABLE, FALSE);
          device->SetRenderState (D3DRS_POINTSIZE, f32 (1.0f));

          device->SetTexture (0, cubes[k == 2 ? 1 : 0]);
          device->SetSamplerState (0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
          device->SetSamplerState (0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
          device->SetSamplerState (0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
          device->SetSamplerState (0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
          device->SetSamplerState (0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
          device->SetSamplerState (0, D3DSAMP_ADDRESSW, D3DTADDRESS_CLAMP);
          device->SetSamplerState (0, D3DSAMP_SRGBTEXTURE, FALSE);
          device->SetSamplerState (0, D3DSAMP_MAXMIPLEVEL, 0);

          device->SetVertexDeclaration (decl);
          device->SetVertexShader (vs);
          device->SetPixelShader (p);

          device->Clear (0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
          device->BeginScene ();
          device->DrawPrimitiveUP (D3DPT_POINTLIST,
                                   n,
                                   points.data (),
                                   sizeof (SelfTestVertex));
          device->EndScene ();

          if (FAILED (hr = device->GetRenderTargetData (target, readback)))
            return fail ("GetRenderTargetData", hr);

          D3DLOCKED_RECT r;

          if (FAILED (hr = readback->LockRect (&r, nullptr, D3DLOCK_READONLY)))
            return fail ("LockRect", hr);

          results[k].assign (static_cast<const float*> (r.pBits),
                             static_cast<const float*> (r.pBits) + n * 4);

          readback->UnlockRect ();
        }

        // What we have read back from the render target is the square of
        // the decoded reflection probe value. We are primarily interested
        // in the difference introduced by the decoding operation itself,
        // so we take the square root of each colour component to recover
        // the corresponding decoded value, subject to the rounding that
        // has already taken place in the shading calculation.
        //
        // We establish the maximum absolute difference over the RGB
        // components of every sample. Looking at the maximum is useful
        // here since a relatively large discrepancy confined to a small
        // number of samples could otherwise disappear into an average
        // taken over the entire fixture.
        //
        // For the patched program we count the number of components
        // whose actual floating-point representations agree exactly
        // with those produced by the reference program. This gives us
        // some additional information about how closely we reproduce the
        // reference calculation beyond satisfying the numerical tolerance.
        //
        // Note that the comparison against the per-texel transformation
        // is informational. We expect that representation to give different
        // results under some filtering conditions. Whether the test
        // passes is determined by the agreement between the hand-written
        // reference program and the program produced by our patcher.
        //
        double compat (0), transform (0);
        unsigned int equal (0);

        for (unsigned int i (0); i != n; ++i)
        {
          for (int c (0); c != 3; ++c)
          {
            float a (results[0][i * 4 + c]),
                  b (results[1][i * 4 + c]),
                  t (results[2][i * 4 + c]);

            compat = std::max (compat,
                               std::fabs (std::sqrt (double (a)) -
                                          std::sqrt (double (b))));
            transform = std::max (transform,
                                  std::fabs (std::sqrt (double (a)) -
                                             std::sqrt (double (t))));

            equal += std::memcmp (&a, &b, 4) == 0;
          }
        }

        bool ok (compat <= 1e-6);

        passed = passed && ok;

        Logger::Print ("probeEncodingSelfTest: fixture {} {}: IW3 against "
                       "the variant {:.9f} ({} of {} channels equal), against "
                       "the 11.3 transform {:.6f}: {}\n",
                       fixture,
                       decode == ProbeDecodeShader::Decode::water
                       ? "water"
                       : "lit",
                       compat,
                       equal,
                       n * 3,
                       transform,
                       ok ? "ok" : "FAILED");
      }
    }

    Logger::Print ("probeEncodingSelfTest: {}\n",
                   passed ? "passed" : "FAILED");

    cleanup ();
  }

  ProbeEncoding::
  ProbeEncoding ()
  {
    if (Dedicated::IsEnabled ())
      return;

    for (auto call: setup_pass_calls)
    {
      Utils::Hook (call, SetupPass, HOOK_CALL).install ()->quick ();
    }

    AssetHandler::OnAdd ([] (Game::XAssetType type,
                             Game::XAssetHeader,
                             Game::XAssetHeader added)
    {
      if (type == Game::ASSET_TYPE_RAWFILE &&
          added.rawfile != nullptr &&
          added.rawfile->name != nullptr &&
          std::string_view (added.rawfile->name).starts_with (
            WorldCompatRecord::prefix))
      {
        pending = true;
        return;
      }

      // The addition of a world to the database suggests that we are
      // going through a change in the set of zones available to the game.
      // Some of the shader assets from which we constructed our variants
      // may have been removed, with their storage potentially being
      // reused for shaders from the incoming zones.
      //
      // At this point we cannot make any useful assumptions about the
      // continued applicability of the previous world's compatibility
      // state. We disable it, advance the generation so that the render
      // thread will invalidate its cached shader variants, and arrange
      // for the current world to be evaluated again.
      //
      // We leave the actual release of renderer resources and the reading
      // of the new compatibility record to their respective threads.
      //
      if (type == Game::ASSET_TYPE_GFXWORLD)
      {
        active = false;
        ++generation;
        pending = true;
      }
    });

    // We perform the evaluation on the main thread since finding a
    // compatibility record we cannot satisfy may require us to leave
    // the level. We want to do this in a context from which the game
    // can perform its usual error recovery.
    //
    // There are two reasons for reconsidering our decision about the
    // encoding of the current world's probes. The more obvious one is
    // that the renderer has acquired another world. The somewhat less
    // obvious one is that the contents of the asset database relevant
    // to the decision have changed since we last made it.
    //
    // Recall that the compatibility record normally comes from the mod's
    // zone, which is loaded again together with the UI zones during the
    // initialization of cgame. We may have already evaluated the world
    // by the time the mod's zone makes the record available. Conversely,
    // we may encounter the record before the renderer has established
    // which world it is going to draw.
    //
    // We account for both arrangements by examining the pending flag
    // maintained by the asset addition callback and independently checking
    // the identity of the renderer's world. Either is sufficient reason
    // to have another look at the compatibility state.
    //
    // In the interval between the renderer acquiring a different world
    // and our evaluation of its record, Active() will fail the comparison
    // with the world for which we previously established the encoding.
    // This prevents the previous world's decode from being applied to
    // the newly acquired world.
    //
    auto check = []
    {
      if (pending.exchange (false) || renderer_world () != evaluated_world)
        Evaluate ();
    };

    Scheduler::Loop (check, Scheduler::Pipeline::MAIN);
    Scheduler::Loop (check, Scheduler::Pipeline::CLIENT);

    // Direct3D pixel shader objects can survive a reset of the device on
    // which they were created. This doesn't extend to the case where
    // the device itself is destroyed and another one is created in its
    // place, as is the case during vid_restart.
    //
    // Since our shader variants are maintained outside the asset database,
    // the game doesn't know to account for them when disposing of the
    // resources associated with the previous device.
    //
    // We release the variants at the beginning of device recovery and
    // let them be constructed again on demand the next time a material
    // pass requires one. At that point the game's shader creation
    // function will obtain its device from the newly established
    // renderer state.
    //
    Renderer::OnDeviceRecoveryBegin (Release);

    Command::Add ("probeEncoding", []
    {
      const Game::GfxWorld* current (renderer_world ());

      std::string w (current != nullptr && current->name != nullptr
                     ? current->name
                     : "");
      std::string file (WorldCompatRecord::Name (w));

      Logger::Print ("world {}: {} reflection probes, generation {}, "
                     "record {} {}\n",
                     w.empty () ? "(none)" : w,
                     Active () ? "IW3" : "IW4",
                     generation.load (),
                     file,
                     Game::DB_FindXAssetEntry (Game::ASSET_TYPE_RAWFILE,
                                               file.c_str ()) != nullptr
                     ? "loaded"
                     : "not loaded");

      Renderer::OnNextBackendFrame ([] (IDirect3DDevice9*)
      {
        Logger::Print ("render thread: {} variants, {} plain, {} failed, "
                       "made at generation {}\n",
                       variants.size (),
                       plain.size (),
                       failed.size (),
                       released_generation);

        for (const auto& [s, v]: variants)
        {
          Logger::Print ("  {} -> {}\n",
                         s->name != nullptr ? s->name : "",
                         v->name);
        }
      });
    });

    Command::Add ("probeEncodingSelfTest", []
    {
      Renderer::OnNextBackendFrame (SelfTest);
    });
  }
}
