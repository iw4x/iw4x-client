#pragma once

#include "Shader.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Components::Common
{
  // Draw the world of another game the way that game draws it.
  //
  // A converted world carries a compatibility record (a rawfile named after
  // the world under its game's prefix) that lists what it needs. Each game
  // registers its prefix with a function that reads its record, and the
  // pixel shader transforms it needs along with a function that picks them
  // for each pass. While a world with a record is drawn, we replace the
  // pixel shader of a pass with a variant that has the requested transforms
  // applied, which we make the first time it's requested.
  //
  // Note that a world comes from one game and so can't have a record of
  // more than one.
  //
  class World : public Component
  {
  public:
    World ();

    static constexpr unsigned char custom_sampler_reflection_probe = 1;

    using Transform = Shader::Result (*) (const std::vector<unsigned int>& program, const char* shader);

    // What a game wants done to a pass: the transforms to apply to its pixel
    // shader, and a function to call once the pass is set up with the bits
    // of the transforms that are in effect.
    //
    struct PassRequest
    {
      unsigned int transforms = 0;
      void (*after) (Game::GfxCmdBufState& state, unsigned int applied) = nullptr;
    };

    using Pass = std::function<PassRequest (const Game::GfxCmdBufState& state,
                                            const Game::MaterialPass& pass,
                                            unsigned int pass_index)>;

    // Called with the world and its record when the world or its record
    // changes.
    //
    using Evaluate = std::function<void (const Game::GfxWorld& world,
                                         const std::string& file,
                                         const std::string& text)>;

    // Return the bit of the transform. The suffix goes into the name of the
    // variant and the failure completes "Pixel shader X can't ".
    //
    static unsigned int
    AddTransform (std::string_view suffix, std::string_view failure, Transform transform);

    // The reset function forgets the previous world.
    //
    static void
    AddGame (std::string_view prefix, std::function<void ()> reset, Evaluate evaluate, Pass pass);

    // The world the renderer draws, if any.
    //
    static const Game::GfxWorld*
    Current ();

    static unsigned int
    Generation ();

    static void
    PrintVariants ();

  private:
    static void
    SetupPass (Game::GfxCmdBufContext context, unsigned int pass);

    static void
    Reevaluate ();

    static void
    Release ();
  };
}
