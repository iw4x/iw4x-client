#include "Sentry.hpp"

#include "Events.hpp"
#include "Exception.hpp"
#include "Scheduler.hpp"
#include "TextRenderer.hpp"

#include "../../Sentry/Engine/Dvar.hpp"

namespace Components
{
  namespace
  {
    std::unique_ptr<::Sentry::runtime> theRuntime;

    struct ErrorClass
    {
      Game::errorParm_t parm;
      const char* name;
      sentry_level_t level;
    };

    constexpr ErrorClass errorClasses[] =
    {
      {Game::ERR_FATAL,                "fatal",         SENTRY_LEVEL_FATAL},
      {Game::ERR_DROP,                 "drop",          SENTRY_LEVEL_ERROR},
      {Game::ERR_SERVERDISCONNECT,     "serverdrop",    SENTRY_LEVEL_ERROR},
      {Game::ERR_DISCONNECT,           "disconnect",    SENTRY_LEVEL_WARNING},
      {Game::ERR_SCRIPT,               "script",        SENTRY_LEVEL_ERROR},
      {Game::ERR_SCRIPT_DROP,          "scriptdrop",    SENTRY_LEVEL_ERROR},
      {Game::ERR_LOCALIZATION,         "localization",  SENTRY_LEVEL_WARNING},
      {Game::ERR_MAPLOADERRORSUMMARY,  "maploadsummary", SENTRY_LEVEL_ERROR},
    };

    const ErrorClass& Classify(const Game::errorParm_t parm)
    {
      for (const auto& entry : errorClasses)
      {
        if (entry.parm == parm)
        {
          return entry;
        }
      }

      return errorClasses[0];
    }

    // Fatal errors for which a crash report is unlikely to tell us
    // anything we don't already know from the error message itself.
    //
    // These tend to account for a fair proportion of the reports we
    // receive and make it rather difficult to spot failures that warrant
    // investigation on our part.
    //
    // We still record them as breadcrumbs so that, if we subsequently
    // receive a crash report, we have some indication of what happened
    // leading up to the crash.
    //
    constexpr std::string_view unreported[] =
    {
      "Couldn't load image '",            // Images missing from the install.
      "Could not read the game file '",   // A damaged fastfile.
      "IWD modified.",                    // An IWD changed under the game.
      "Direct3DDevice9::Present failed",  // The driver lost the device.
      "Join through Ranked or Unranked",  // A server turning direct joins away.
      "SetPlayerData: Error at argument", // A mod's stats out of step with ours.
    };

    bool Reportable(const std::string_view text)
    {
      return std::ranges::none_of(unreported, [text](const std::string_view p) {return text.starts_with(p);});
    }

    // Sys_Error shows the error in a dialog and then keeps the game around
    // until it is closed, which doesn't go through Com_Error. So capture it
    // ourselves before showing the dialog, which is otherwise what
    // Sys_SetErrorText does.
    //
    void SetErrorText(const char* text)
    {
      if (Reportable(text))
        theRuntime->capture_with_minidump(SENTRY_LEVEL_FATAL, "sys_error", text);
      else
        theRuntime->leave(::Sentry::trail::error, SENTRY_LEVEL_FATAL, std::format("sys_error: {}", text));

      Game::I_strncpyz(Game::s_wcd->errorString, text, sizeof(Game::s_wcd->errorString));

      DestroyWindow(Game::s_wcd->hwndInputLine);
      Game::s_wcd->hwndInputLine = nullptr;

      MessageBoxA(GetActiveWindow(), text, "Error", MB_ICONERROR);
    }

    // By the time an uncaught C++ exception results in a call to abort(),
    // there is relatively little information about the exception itself
    // in the crash report. In particular, the stack we get on the Sentry
    // side tends to describe the termination machinery and the SDK's
    // abort handler.
    //
    // We can still obtain the exception in our terminate handler, so
    // record whatever information is available about it as a breadcrumb
    // before letting abort() take its usual course.
    //
    [[noreturn]] void Terminate()
    {
      std::string what("no exception is in flight");

      if (const std::exception_ptr e = std::current_exception())
      {
        try
        {
          std::rethrow_exception(e);
        }
        catch (const std::exception& x)
        {
          what = x.what();
        }
        catch (...)
        {
          what = "an exception not derived from std::exception";
        }
      }

      if (theRuntime != nullptr)
        theRuntime->leave(::Sentry::trail::error, SENTRY_LEVEL_FATAL, std::format("terminate: {}", what));

      std::abort();
    }
  }

  ::Sentry::runtime* Sentry::Runtime()
  {
    return theRuntime.get();
  }

  void Sentry::CaptureError(const Game::errorParm_t error, const std::string& message)
  {
    if (theRuntime == nullptr)
    {
      return;
    }

    const auto& classification = Classify(error);

    // Only a fatal error ends the game, which is worth asking the player to
    // report. The others (being kicked, a script error, etc.) are common
    // enough that asking every time would only get in the way, so we keep
    // them as breadcrumbs for when something does go wrong.
    //
    if (error != Game::ERR_FATAL || !Reportable(message))
    {
      theRuntime->leave(::Sentry::trail::error, classification.level,
        std::format("com_error.{}: {}", classification.name, message));
      return;
    }

    theRuntime->capture_with_minidump(classification.level,
      std::format("com_error.{}", classification.name), message);
  }

  void Sentry::Leave(const ::Sentry::trail trail, const sentry_level_t level, const std::string& message)
  {
    if (theRuntime != nullptr)
    {
      theRuntime->leave(trail, level, message);
    }
  }

  void Sentry::Print(const char* message)
  {
    if (theRuntime != nullptr && message != nullptr)
    {
      theRuntime->print(TextRenderer::StripColors(message));
    }
  }

  Sentry::Sentry()
  {
    Exception::ChainFilterInstalledBy([]
    {
      theRuntime = std::make_unique<::Sentry::runtime>(::Sentry::discover());
    });

    if (theRuntime == nullptr || !theRuntime->started())
    {
      return;
    }

    Events::OnDvarInit([]
    {
      ::Sentry::engine::publish_status(theRuntime->configuration());
    });

    Scheduler::OnGameInitialized([]
    {
      theRuntime->engine_ready();
    }, Scheduler::Pipeline::MAIN);

    Scheduler::Loop([]
    {
      theRuntime->refresh();
    }, Scheduler::Pipeline::MAIN, theRuntime->configuration().refresh_interval);

    Utils::Hook(Game::Sys_SetErrorText, SetErrorText, HOOK_JUMP).install()->quick();

    std::set_terminate(Terminate);

    Scheduler::OnGameShutdown([]
    {
      if (theRuntime != nullptr)
      {
        theRuntime->shutdown();
      }
    });
  }

  Sentry::~Sentry()
  {
    theRuntime.reset();
  }
}
