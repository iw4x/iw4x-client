#pragma once

#include "Program.hpp"

namespace Components::IW5
{
  // IW5's sd0 lit model sets add a specular term to the spot, omni and
  // shadowed spot light passes, which IW4's light passes don't have: the
  // gloss from the specular map's alpha, an exponential lobe around the
  // reflection vector, the light's specular color, the squared specular
  // map and a fresnel term from the material's envMapParms. The rest of an
  // sd0 set is its s0 twin.
  //
  // So we derive each sd0 set from the saturating variant of its s0 twin
  // (see Saturation.hpp) once that is built, giving the three light
  // techniques the IW5 pixel shader. The renderer already supplies the
  // light's specular color (code constant 2, the light color times
  // r_specularColorScale, next to the diffuse color) in these passes, so
  // drawing needs nothing more. The variants carry the converter's name for
  // the IW5 set.
  //
  class DynamicSpecular : public Component
  {
  public:
    DynamicSpecular ();

    struct Set
    {
      const char* name;
      const char* base;
      bool normal_map;
      SurfaceDetail detail;
    };

    static constexpr Set sets[] =
    {
      {"mc_l_sm_r0c0sd0_sat",       "mc_l_sm_r0c0s0_sat",       false, SurfaceDetail::none},
      {"mc_l_sm_r0c0sd0p0_sat",     "mc_l_sm_r0c0s0p0_sat",     false, SurfaceDetail::none},
      {"mc_l_sm_r0c0n0sd0_sat",     "mc_l_sm_r0c0n0s0_sat",     true,  SurfaceDetail::none},
      {"mc_l_sm_r0c0n0sd0p0_sat",   "mc_l_sm_r0c0n0s0p0_sat",   true,  SurfaceDetail::none},
      {"mc_l_sm_r0c0d0n0sd0_sat",   "mc_l_sm_r0c0d0n0s0_sat",   true,  SurfaceDetail::color},
      {"mc_l_sm_r0c0d0n0sd0p0_sat", "mc_l_sm_r0c0d0n0s0p0_sat", true,  SurfaceDetail::color},
      {"mc_l_sm_r0c0d0sd0_sat",     "mc_l_sm_r0c0d0s0_sat",     false, SurfaceDetail::color},
      {"mc_l_sm_r0c0d0sd0p0_sat",   "mc_l_sm_r0c0d0s0p0_sat",   false, SurfaceDetail::color},
      {"mc_l_sm_r0c0q0sd0_sat",     "mc_l_sm_r0c0q0s0_sat",     false, SurfaceDetail::normal},
      {"mc_l_sm_r0c0q0sd0p0_sat",   "mc_l_sm_r0c0q0s0p0_sat",   false, SurfaceDetail::normal},
      {"mc_l_sm_r0c0q0n0sd0_sat",   "mc_l_sm_r0c0q0n0s0_sat",   true,  SurfaceDetail::normal},
      {"mc_l_sm_r0c0q0n0sd0p0_sat", "mc_l_sm_r0c0q0n0s0p0_sat", true,  SurfaceDetail::normal}
    };

    static constexpr const char* program_suffix = "_iw5sd0";

    // Work out the registers of the specular pixel shader for a light pass
    // of the base set. Throw std::runtime_error if the pass binds something
    // the IW5 program doesn't read, or lacks something it does.
    //
    static DynamicSpecularRegisters
    Layout (const Game::MaterialPass& pass, DynamicLight light, const Set& set);

  private:
    static Utils::Memory::Allocator allocator;

    static void
    Build (const Game::MaterialTechniqueSet& base, const Set& set);
  };

  // Draw the light passes of every loaded dynamic light specular set on
  // the device and compare them with IW5's equations (ExtensionTest.cpp).
  //
  void
  TestDynamicSpecular (IDirect3DDevice9* device);
}
