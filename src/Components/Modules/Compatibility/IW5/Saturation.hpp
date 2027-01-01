#pragma once

extern "C"
{
  void Saturation_CaptureVision_Stub ();

  void Saturation_CaptureVision (const Game::visionSetVars_t* vision);
}

namespace Components::IW5
{
  // IW5 lit model shaders desaturate the color map sample after squaring it
  // and before multiplying it by the lighting. The weights come from a
  // matrix that the renderer computes for every view from the hero
  // saturation of the active vision (r_filmHeroSaturation), 1 being the
  // identity. IW4 has neither the vision setting nor the shader block.
  //
  // We derive saturating variants of the IW4 technique sets that IW5's
  // mc_l_sm_r0c0_sat, mc_l_sm_r0c0n0_sat and their specular, probe gamma
  // (p0) and detail (d0, q0) forms were verified against, and supply the
  // matrix while drawing them. The
  // variants carry the converter's name for the IW5 set so that a converted
  // material refers to it by that name. Native IW4 materials keep using the
  // original sets.
  //
  // The specular variants also select the reflection probe level the IW5
  // way (see ReflectionProbe.hpp). That is a property of the material, so
  // it travels with the set to whatever world draws it.
  //
  // The value travels the way the other film settings do: the vision file
  // supplies it, the vision lerp interpolates it with the game's own curve,
  // the client game copies the active vision into the scene's film settings
  // and the renderer copies those into the view it draws. IW4's structures
  // have no field for it, so it rides in the padding that follows the film
  // enable and invert flags, which every one of these copies preserves.
  //
  class Saturation : public Component
  {
  public:
    Saturation ();

    static constexpr const char* bases[] =
    {
      "mc_l_sm_r0c0",
      "mc_l_sm_r0c0n0",
      "mc_l_sm_r0c0s0",
      "mc_l_sm_r0c0n0s0",
      "mc_l_sm_r0c0p0",
      "mc_l_sm_r0c0n0p0",
      "mc_l_sm_r0c0s0p0",
      "mc_l_sm_r0c0n0s0p0",
      "mc_l_sm_r0c0d0",
      "mc_l_sm_r0c0d0n0",
      "mc_l_sm_r0c0d0s0",
      "mc_l_sm_r0c0d0n0s0",
      "mc_l_sm_r0c0d0p0",
      "mc_l_sm_r0c0d0n0p0",
      "mc_l_sm_r0c0d0s0p0",
      "mc_l_sm_r0c0d0n0s0p0",
      "mc_l_sm_r0c0q0",
      "mc_l_sm_r0c0q0n0",
      "mc_l_sm_r0c0q0s0",
      "mc_l_sm_r0c0q0n0s0",
      "mc_l_sm_r0c0q0p0",
      "mc_l_sm_r0c0q0n0p0",
      "mc_l_sm_r0c0q0s0p0",
      "mc_l_sm_r0c0q0n0s0p0"
    };
    static constexpr const char* suffix = "_sat";
    static constexpr const char* program_suffix = "_iw5sat";

    // The constant registers the derived pixel shaders read the matrix rows
    // from, and the one holding the literal 1 for the fourth component.
    //
    static constexpr unsigned int red = 220;
    static constexpr unsigned int green = 221;
    static constexpr unsigned int blue = 222;
    static constexpr unsigned int one = 223;

    // Insert the IW5 saturation block after the color map sample has been
    // multiplied by the vertex color and squared. Return nullopt if the
    // program doesn't sample the color map and throw std::runtime_error if
    // it does so in a way we don't recognize.
    //
    static std::optional<std::vector<unsigned int>>
    Saturate (const unsigned int* program, std::size_t size);

    // Scale the binormal by the inverse length of the world normal before
    // the vertex shader writes it, as IW5's normal-mapped lit shaders do.
    // Return nullopt if the program writes no tangent frame and throw
    // std::runtime_error if it writes one we don't recognize.
    //
    static std::optional<std::vector<unsigned int>>
    ScaleBinormal (const unsigned int* program, std::size_t size);

    // The hero saturation a vision or a film block carries, 1 if it carries
    // none. The film block starts at the film enable flag.
    //
    static float
    Read (const void* film);

    static void
    Write (void* film, float value);

    // Called by the vision file parser for every vision it loads, with the
    // value of r_filmHeroSaturation or nullopt if the file has none.
    //
    static void
    Parse (Game::visionSetVars_t& vision, std::optional<float> value);

  private:
    friend void (::Saturation_CaptureVision) (const Game::visionSetVars_t*);

    static Utils::Memory::Allocator allocator;

    static void
    Build (const Game::MaterialTechniqueSet& base);

    static void
    SetupPass (Game::GfxCmdBufContext context, unsigned int passIndex);

    static void
    LerpVisionSet (const Game::visionSetVars_t* from,
                   const Game::visionSetVars_t* to,
                   Game::visionSetVars_t* current,
                   int style,
                   float fraction);
  };
}
