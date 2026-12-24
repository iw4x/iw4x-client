#pragma once

namespace Components
{
  // IW3 has a separate technique set for model materials that use skin
  // shading (mc_l_sm_skin_r0c0n0s0), for which there is no direct equivalent
  // in IW4. The material definition itself can be converted to IW4, but
  // we still need to account for the difference in how the material is
  // shaded when drawn.
  //
  // As it happens, the stock mc_l_sm_r0c0n0s0 technique set gives us most
  // of what we need to reproduce the IW3 behaviour. We derive the missing
  // technique set from this one by adjusting the relevant shader programs.
  // This allows us to retain the rest of the material's rendering behaviour
  // as implemented by IW4.
  //
  // We do this whenever a zone brings in the base technique set so that
  // the derived technique set corresponds to the actual techniques made
  // available by that zone.
  //
  class SkinTechnique : public Component
  {
  public:
    SkinTechnique();

    static constexpr const char* Name = "mc_l_sm_skin_r0c0n0s0";
    static constexpr const char* BaseName = "mc_l_sm_r0c0n0s0";

    // Given a shader program from one of the base techniques, arrange for
    // its reflection probe contribution to be modulated by the value in
    // envMapParms.w, as required by the IW3 skin material.
    //
    // Note that some of the programs making up the technique set don't
    // sample the reflection probe in the first place. For these we have
    // nothing to adjust and return nullopt to indicate that the original
    // program can be used as is.
    //
    // If we do find a reflection probe sample, then we need to establish
    // that it participates in the shading calculation in a way that we
    // know how to modify. If we cannot establish this, we throw
    // std::runtime_error since at that point we cannot make any useful
    // guarantees about the behaviour of the resulting shader program.
    //
    static std::optional<std::vector<unsigned int>>
    ScaleProbe(const unsigned int* program, std::size_t size);

    // Derive the name of the skin variant of a technique from the name of
    // its base technique. The IW3 naming convention places the skin
    // qualifier immediately before r0c0n0s0, with the rest of the name
    // retaining its usual meaning.
    //
    static std::string
    SkinName(const char* name);

  private:
    static Utils::Memory::Allocator Allocator;

    static void Build(const Game::MaterialTechniqueSet& base);
  };
}
