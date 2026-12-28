#include "Upscale.hpp"

#include "Events.hpp"

#include <cstring> // strncmp()
#include <string>

namespace Components
{
  namespace
  {
    const Game::dvar_t* r_upscale (nullptr);

    // The idea is to have each set of upscaled images in a subdirectory
    // of images/ with otherwise exactly the same names as the original
    // images. This allows us to have several versions of the same image
    // installed and select which one to use with r_upscale.
    //
    // The entries here correspond to the values of r_upscale, with 0
    // meaning that we should use the original images.
    //
    const char* const sets[] {nullptr, "pbrify"};

    // Note that IW4 passes the reader to use to the image loading code.
    // In particular, the reader we get when loading a zone on the database
    // thread is different from the one we get on the render thread when
    // recovering from a lost device.
    //
    // We need to remember which reader we were given since we will be
    // calling it ourselves from read() below. And since we can have both
    // threads doing this, keep a copy of the reader for each thread.
    //
    thread_local Game::Reader_t original (nullptr);

    int
    read (const char* path, Game::fileHandle_t* h)
    {
      // We may get here before our dvar has been registered. For the
      // purposes of loading an image at this point, assume upscaling
      // is disabled.
      //
      const int s (r_upscale != nullptr ? r_upscale->current.integer : 0);

      // See if there is another version of this image that we could use.
      // For example, with r_upscale=1, a request to open:
      //
      // images/menu_background.iwi
      //
      // will first result in an attempt to open:
      //
      // images/pbrify/menu_background.iwi
      //
      // Note that we leave the rest of the path as passed to us by the
      // game. In particular, we have no knowledge here of which images
      // belong to a particular set.
      //
      if (s > 0 && s < static_cast<int> (std::size (sets)) &&
          std::strncmp (path, "images/", 7) == 0)
      {
        const std::string p (std::string ("images/") + sets[s] + '/' + (path + 7));

        // Now try opening the image using the reader the game originally
        // wanted us to use. From the reader's point of view, this is just
        // another file in the images/ directory.
        //
        // Note that we don't expect a set to supply a replacement for
        // every image in the game. For images that haven't been upscaled
        // (or for which the original is preferable), we can simply omit
        // them from the set.
        //
        // Check both the result of the open and the resulting file handle
        // before returning it to the caller. If we haven't managed to open
        // the replacement, we still have the original path to try below.
        //
        const int n (original (p.c_str (), h));
        if (n >= 0 && *h != 0)
          return n;
      }

      // If we haven't managed to get the upscaled version of the image,
      // or if we weren't supposed to be looking for one to begin with,
      // perform the lookup as the game originally requested it.
      //
      // In particular, if the original image is missing as well, let the
      // caller see the failure it would normally get from its reader.
      //
      return original (path, h);
    }
  }

  Game::Reader_t Upscale::
  Reader (Game::Reader_t r)
  {
    // Save the reader we were given and have the image loading code call
    // our reader instead. The latter will eventually call the former with
    // either the original path or the path to the upscaled image.
    //
    // @@ We assume that we won't get another call to Reader() with a
    //    different reader on this thread before we are done using the
    //    previous one.
    //
    original = r;
    return &read;
  }

  Upscale::
  Upscale ()
  {
    if (Dedicated::IsEnabled ())
      return;

    Events::OnDvarInit ([] ()
    {
      // Note that r_upscale controls which file we open when presented
      // with a request to load an image. Changing it has no effect on
      // images that have already been loaded, hence the need for the
      // vid_restart.
      //
      r_upscale = Game::Dvar_RegisterInt (
        "r_upscale",
        1,
        0,
        1,
        Game::DVAR_ARCHIVE,
        "Upscaled menu and HUD images: 0 none, 1 PBRify (applies on vid_restart)");

      // Similar to the other renderer options in the game, the options
      // menu needs a copy of the dvar that it can fiddle with before we
      // commit to restarting the renderer.
      //
      // In particular, if the user changes the option and then declines
      // the restart, we want r_upscale to retain its previous value.
      // The copying of ui_r_upscale to r_upscale is taken care of by the
      // menu scripts (see all_restart_popmenu).
      //
      // There is no point in archiving this copy since the value we want
      // to carry over between runs is the one in r_upscale.
      //
      Game::Dvar_RegisterInt (
        "ui_r_upscale",
        1,
        0,
        1,
        Game::DVAR_NONE,
        "Options menu copy of r_upscale");
    });
  }
}
