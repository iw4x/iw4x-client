#pragma once

#include <array>
#include <vector>

namespace Components::IW5
{
  // The light a dynamic light pass draws.
  //
  enum class DynamicLight
  {
    spot,
    omni,
    spot_shadow
  };

  // What the detail map of a set adds: nothing, color (d0) or a normal
  // (q0).
  //
  enum class SurfaceDetail
  {
    none,
    color,
    normal
  };

  struct DynamicSpecularVariant
  {
    DynamicLight light;
    bool normal_map;
    SurfaceDetail detail;
  };

  // The registers a dynamic light specular pixel shader reads. The samplers
  // and constants the IW4 pass already binds keep their registers; the
  // specular map, the light's specular color, the material's envMapParms
  // and the four literals go into registers the pass leaves free.
  //
  struct DynamicSpecularRegisters
  {
    unsigned int color_map;
    unsigned int normal_map;
    unsigned int detail_map;
    unsigned int specular_map;
    unsigned int attenuation;
    unsigned int shadow_map;

    unsigned int fog_color;
    unsigned int light_position;
    unsigned int light_diffuse;
    unsigned int light_specular;
    unsigned int spot_direction;
    unsigned int spot_factors;
    unsigned int env_map_parms;
    unsigned int detail_scale;
    unsigned int shadow_adjust;

    std::array<unsigned int, 4> literals;
  };

  // The registers of the thermal pixel shader, the same in every pass.
  //
  struct ThermalRegisters
  {
    static constexpr unsigned int color_map = 0;
    static constexpr unsigned int normal_map = 4;
    static constexpr unsigned int heat_map = 5;
    static constexpr unsigned int heat_map_detail = 3;
    static constexpr unsigned int color_offset = 5;
  };

  // Return the pixel shader of IW5's lit model light passes with specular
  // (the sd0 sets) for the variant, in the registers given.
  //
  std::vector<unsigned int>
  DynamicSpecularProgram (const DynamicSpecularVariant&,
                          const DynamicSpecularRegisters&);

  // Return the pixel shader of IW5's thermal technique (ps_thermal).
  //
  std::vector<unsigned int>
  ThermalProgram ();
}
