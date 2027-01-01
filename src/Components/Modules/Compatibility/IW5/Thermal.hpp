#pragma once

extern "C"
{
  void Thermal_SelectMaterial_Stub ();

  Game::Material**
  Thermal_SelectMaterial (Game::Material** slot, unsigned int index);
}

namespace Components::IW5
{
  // Under thermal vision IW4 draws every surface of a player model with the
  // thermal body material (setthermalbodymaterial, thermalbody_default by
  // default) in place of its own. IW5 does the same for materials without
  // a thermal technique, and draws those with one through it: their heat
  // map, offset and scaled by r_thermalColorOffset and r_thermalColorScale,
  // plus the normal map's detail scaled by r_thermalDetailScale and the
  // material's heatMapDetail, squared.
  //
  // IW4 materials have no technique slot for that, so the converter gives
  // such a material a second one, drawn in the emissive camera region with
  // the technique set we derive here from effect_zfeather_add's emissive
  // pass, and names it in the material's compatibility record:
  //
  //   iw4x material compatibility 1
  //   renderer thermal iw5/thermal/<material>
  //
  // While a model draws in thermal vision we pick that material for each
  // surface that has one, and the thermal body material for the others, at
  // the point where IW4 picks the thermal body material. Ordinary vision
  // and IW4's own materials draw as before.
  //
  class Thermal : public Component
  {
  public:
    Thermal ();

    static constexpr const char* technique_set = "iw4x_iw5_thermal";
    static constexpr const char* base = "effect_zfeather_add";
    static constexpr const char* program = "iw5_thermal";

    static constexpr std::string_view record_prefix = "iw4x/compatibility/iw5/material/";
    static constexpr std::string_view record_header = "iw4x material compatibility 1";

    struct Record
    {
      std::string thermal;
      std::vector<std::string> unsupported_renderer;

      // Parse the record text. Return an error if it isn't a material
      // compatibility record of a version we read.
      //
      static std::optional<std::string>
      Parse (std::string_view text, Record& record);
    };

    // Return the material to draw in place of this one under thermal
    // vision, or nullptr if it has none.
    //
    static const Game::Material*
    Find (const Game::Material* material);

    // Supply the thermal color offset, scale and detail scale to a pass of
    // the thermal technique.
    //
    static void
    SetupPass (Game::GfxCmdBufContext context, unsigned int passIndex);

  private:
    static Utils::Memory::Allocator allocator;

    static void
    Build (const Game::MaterialTechniqueSet& zfeather);
  };

  // Draw the thermal pass on the device and compare it with IW5's
  // equation (ExtensionTest.cpp).
  //
  void
  TestThermal (IDirect3DDevice9* device);
}
