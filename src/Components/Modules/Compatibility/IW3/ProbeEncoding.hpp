#pragma once

#include "ProbeDecodeShader.hpp"
#include "WorldCompatRecord.hpp"

namespace Components
{
  // Reflection probes in IW3 and IW4 serve much the same purpose but the
  // two games differ in how they represent the lighting information stored
  // in the probe images. When converting an IW3 world to IW4, we have the
  // option of retaining the original probe images, provided the renderer
  // knows how to interpret them.
  //
  // The arrangement we have with the converter in this case is that it
  // accompanies the converted world with a rawfile named:
  //
  //   iw4x/compatibility/iw3/world/<world name>
  //
  // Containing the following compatibility record:
  //
  //   iw4x world compatibility 1
  //   renderer iw3_reflection_probes
  //
  // There is an interesting aspect of reflection probe sampling in IW4
  // that makes it possible to implement this compatibility behaviour at the
  // world level. The reflection probe used when drawing a surface comes
  // from the current world's array of reflection probe images. The renderer
  // binds the appropriate image from GfxWorldDraw::reflectionProbes to
  // custom sampler 1 as part of drawing the surface.
  //
  // Note that this applies regardless of the material used to draw the
  // surface. The material describes how the reflection probe is incorporated
  // into the shading calculation, with the world supplying the actual
  // image from which it samples. None of the stock material passes that
  // use reflection probes obtain the image via the reflection probe code
  // sampler.
  //
  // As a result, we only need to establish the encoding of the probes
  // once for the current world. Every reflection probe sample performed
  // during the drawing of that world will need to be decoded according
  // to the same convention, including those performed by materials that
  // originated in IW4.
  //
  // For a world retaining its IW3 probe images, we arrange for every
  // material pass that samples the reflection probe to use a variant of
  // its pixel shader that implements the corresponding IW3 decode. The
  // actual modification of the shader program is done by ProbeDecodeShader.
  //
  // One detail worth pointing out here is that the decode takes place
  // after the texture sampling operation has produced a filtered value.
  // Decoding the individual texels beforehand would change the values
  // between which the texture sampling hardware interpolates, and in the
  // case of a non-linear encoding this doesn't necessarily produce the
  // same result as decoding the interpolated value.
  //
  // In the absence of a world compatibility record, we have the usual
  // arrangement where the world's reflection probes are assumed to have
  // been encoded for the stock IW4 shaders. This includes every stock
  // IW4 world and requires no intervention on our part.
  //
  // The capability is entirely local to the renderer. There is no reason
  // for a dedicated server to concern itself with the encoding of the
  // probe images, so it doesn't participate in reading the record or
  // constructing the corresponding shader variants.
  //
  // For a client, on the other hand, our ability to interpret the record
  // determines whether we know how to draw the world correctly. If the
  // record is malformed or asks us to provide a capability that this
  // version doesn't know about, we leave the level and report the reason.
  //
  // The particularly unfortunate aspect of proceeding with the stock
  // shaders in this case is that the reflection probe samples would
  // continue to produce perfectly valid floating-point values. We could
  // end up with an apparently functional renderer whose lighting is
  // considerably different from what was intended for the converted world,
  // without there being any other indication of the problem.
  //
  class ProbeEncoding : public Component
  {
  public:
    ProbeEncoding();

    // Return whether reflection probe samples for the currently loaded
    // world need to be decoded according to the IW3 convention.
    //
    // Note that this describes a property of the world from which the
    // renderer obtains its probe images. It applies equally to any material
    // drawn using those images, regardless of the game from which the
    // material originated.
    //
    static bool
    Active();

    // The representation of a pixel shader derived from an existing
    // material shader by adjusting its reflection probe decode for IW3.
    //
    // We keep the shader program and its name together with the shader
    // asset structure since the latter references their storage. In
    // particular, we need the modified program to remain available for
    // as long as we have reason to retain the corresponding shader
    // variant, including for the recreation of its renderer resource.
    //
    struct Variant
    {
      Game::MaterialPixelShader shader {};
      std::vector<unsigned int> program;
      std::string name;

      // There is a subtle lifetime issue with identifying the original
      // shader by the address of its asset structure.
      //
      // The storage for a shader asset in the database may be reused
      // following the unloading of the zone that supplied it. If we
      // subsequently encounter a shader at the same address, we could
      // mistakenly conclude that we have already constructed a variant
      // for it and end up using a program derived from an entirely
      // different shader.
      //
      // We retain the address and size of the original program as an
      // additional means of establishing whether the shader still
      // corresponds to the one from which we derived this variant. If
      // either has changed, we have a reason to reconsider the cached
      // result.
      //
      // @@ This gives us a way of detecting changes in the identity of
      //    the source program without having to compare its contents on
      //    every use. It does assume that a replacement program doesn't
      //    happen to occupy the same storage and have the same size.
      //
      const unsigned int* source = nullptr;
      unsigned short source_size = 0;
    };

  private:

    static void
    SetupPass(Game::GfxCmdBufContext context, unsigned int passIndex);

    static Game::MaterialPixelShader*
    Find(const Game::MaterialPixelShader* shader);

    static void
    Release();

    static void
    Evaluate();

    static void
    SelfTest(IDirect3DDevice9* device);
  };
}
