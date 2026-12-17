#include "Language.hpp"
#include "Dedicated.hpp"
#include "Localization.hpp"
#include "Scheduler.hpp"

namespace Components
{
  namespace
  {
    // Win_InitLocalization() keeps the language's name and index here, and
    // Win_GetLanguage() returns the name.
    //
    auto** const winLanguageName (reinterpret_cast<const char**>(0x146786038));
    auto* const winLanguageIndex (reinterpret_cast<int*>(0x146786024));

    auto** const loc_language (reinterpret_cast<Game::dvar_t**>(0x14651EF98));

    constexpr const char* waitPidVariable ("IW4X_LANGUAGE_RESTART_PID");

    // The language we run in, or -1 until Win_InitLocalization() has run.
    //
    int currentLanguage (-1);
    char currentName[32];

    // The installed languages for the menu, with a null at the end as
    // Dvar_RegisterEnum() wants it.
    //
    // Note that the menu's dvar enum item keeps the index of the value in
    // its dvar (ui_language), as the video mode menu does with ui_r_mode, so
    // ui_language and ui_languageCurrent hold indices into this list.
    //
    std::vector<std::string> listNames;
    std::vector<const char*> listValues;

    Dvar::Var ui_language;

    std::string GameDirectory()
    {
      char p[MAX_PATH] {};
      GetModuleFileNameA(nullptr, p, sizeof(p));

      std::string r (p);
      return r.substr(0, r.find_last_of("\\/") + 1);
    }

    std::string ChoiceFile()
    {
      return GameDirectory() + "players\\language.txt";
    }

    // Return the language's name as we show it ("Japanese").
    //
    std::string DisplayName(int language)
    {
      std::string r (Game::SEH_GetLanguageName(language));
      if (!r.empty())
        r[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(r[0])));

      return r;
    }

    // Return true if the language's localized zones and iwds are there. We
    // need both: the zones hold its fonts and menus, the iwds the images
    // and sounds they refer to.
    //
    bool IsInstalled(int language)
    {
      const std::string n (Game::SEH_GetLanguageName(language));
      const std::string d (GameDirectory());

      return Utils::IO::FileExists(std::format("{}zone\\{}\\localized_common_mp.ff", d, n)) &&
             Utils::IO::FileExists(std::format("{}main\\localized_{}_iw00.iwd", d, n));
    }

    // Return the language with this name (we ignore case and surrounding
    // whitespace) or -1 if there is none.
    //
    int FindLanguage(std::string name)
    {
      const auto b (name.find_first_not_of(" \t\r\n"));
      if (b == std::string::npos)
        return -1;

      name = name.substr(b, name.find_last_not_of(" \t\r\n") - b + 1);

      for (int i (0); i != Game::MAX_LANGUAGES; ++i)
      {
        if (_stricmp(name.c_str(), Game::SEH_GetLanguageName(i)) == 0)
          return i;
      }

      return -1;
    }

    // Return the language the player picked or -1 if there is none or it
    // isn't installed (anymore).
    //
    int PickedLanguage()
    {
      std::string s;
      if (!Utils::IO::ReadFile(ChoiceFile(), &s))
        return -1;

      const int l (FindLanguage(s));
      return l != -1 && IsInstalled(l) ? l : -1;
    }

    void PrintInstalled()
    {
      for (int i (0); i != Game::MAX_LANGUAGES; ++i)
      {
        if (IsInstalled(i))
          Logger::Print("  {}{}\n", Game::SEH_GetLanguageName(i), i == currentLanguage ? " (current)" : "");
      }
    }

    // Start the game again with the same command line and quit.
    //
    // Note that the new game waits for us to exit (see WaitForRestart()),
    // both so that we get to write the config first and so that it doesn't
    // find us still running and offer to start a second instance.
    //
    void Restart()
    {
      std::wstring c (GetCommandLineW());

      STARTUPINFOW si {};
      si.cb = sizeof(si);
      PROCESS_INFORMATION pi {};

      SetEnvironmentVariableA(waitPidVariable, std::to_string(GetCurrentProcessId()).c_str());
      const bool r (CreateProcessW(nullptr, c.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != FALSE);
      SetEnvironmentVariableA(waitPidVariable, nullptr);

      if (!r)
      {
        Logger::PrintError(Game::CON_CHANNEL_SYSTEM, "Unable to restart the game (error {}), restart it to switch the language\n", GetLastError());
        return;
      }

      CloseHandle(pi.hThread);
      CloseHandle(pi.hProcess);

      Game::Cbuf_AddText(0, "quit\n");
    }

    void SwitchLanguage(const std::string& name)
    {
      const int l (FindLanguage(name));

      if (l == -1 || !IsInstalled(l))
      {
        Logger::Print("'{}' is not an installed language, these are:\n", name);
        PrintInstalled();
        return;
      }

      if (!Utils::IO::WriteFile(ChoiceFile(), std::format("{}\n", Game::SEH_GetLanguageName(l))))
      {
        Logger::PrintError(Game::CON_CHANNEL_SYSTEM, "Unable to write {}\n", ChoiceFile());
        return;
      }

      if (l == currentLanguage)
        return;

      Logger::Print("Restarting in {}\n", DisplayName(l));
      Restart();
    }
  }

  // Use the player's pick in place of localization.txt's language.
  //
  // Note that this is what decides loc_language's default as well (see
  // SEH_InitLanguage()), so the strings and the localized iwds follow.
  //
  bool Language::Win_InitLocalization_Hk(int* language)
  {
    const bool r (Utils::Hook::Call<bool(int*)>(0x1402A2BC0)(language)); // Win_InitLocalization

    currentLanguage = *winLanguageIndex;

    if (!r)
      return r;

    const int l (PickedLanguage());
    if (l == -1 || l == currentLanguage)
      return r;

    strncpy_s(currentName, Game::SEH_GetLanguageName(l), _TRUNCATE);
    *winLanguageName = currentName;
    *winLanguageIndex = l;

    if (language != nullptr)
      *language = l;

    currentLanguage = l;
    return r;
  }

  void Language::WaitForRestart()
  {
    char v[16] {};
    if (GetEnvironmentVariableA(waitPidVariable, v, sizeof(v)) == 0)
      return;

    SetEnvironmentVariableA(waitPidVariable, nullptr);

    if (HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, std::strtoul(v, nullptr, 10)))
    {
      WaitForSingleObject(p, 30000);
      CloseHandle(p);
    }
  }

  Language::Language()
  {
    if (Dedicated::IsEnabled())
      return;

    Utils::Hook(0x1402A41D7, Win_InitLocalization_Hk, HOOK_CALL).install()->quick();

    // Note that this has to wait until the game is initialized: the dvars
    // are first set up before Win_InitLocalization() runs, and the configs
    // run after it.
    //
    Scheduler::OnGameInitialized([]
    {
      for (int i (0); i != Game::MAX_LANGUAGES; ++i)
      {
        if (IsInstalled(i) || i == currentLanguage)
          listNames.push_back(DisplayName(i));
      }

      for (const auto& n: listNames)
        listValues.push_back(n.c_str());

      listValues.push_back(nullptr);

      const auto ci (std::ranges::find(listNames, DisplayName(currentLanguage)) - listNames.begin());
      const std::string c (std::to_string(ci));

      Game::Dvar_RegisterEnum("ui_languageList", listValues.data(), static_cast<int>(ci), Game::DVAR_ROM, "Installed languages");
      Dvar::Register<const char*>("ui_languageCurrent", c.c_str(), Game::DVAR_ROM, "Index of the language the game runs in, in ui_languageList");
      ui_language = Dvar::Register<const char*>("ui_language", c.c_str(), Game::DVAR_NONE, "Index of the language picked in the options menu, in ui_languageList (see language_apply)");

      // loc_language is archived and latched, so the config sets it to
      // whatever it was when the game last quit and a vid_restart would
      // then switch the strings over while the zones stay. Keep it on the
      // language we run in.
      //
      if (auto* d = *loc_language)
      {
        d->current.integer = currentLanguage;
        d->latched.integer = currentLanguage;
      }

      // The Japanese strings have NULL_EMPTY, the string menus use for no
      // hint, read "This playlist requires a map pack that you do not have"
      // and so every options menu shows that as its hint. Empty it again.
      //
      const char* e (Localization::Get("NULL_EMPTY"));
      if (e != nullptr && *e != '\0' && std::strcmp(e, "NULL_EMPTY") != 0)
        Localization::Set("NULL_EMPTY", "");
    }, Scheduler::Pipeline::MAIN);

    Command::Add("language", [] (const Command::Params* params)
    {
      if (params->size() < 2)
      {
        Logger::Print("Current language is {}, installed are:\n", DisplayName(currentLanguage));
        PrintInstalled();
        return;
      }

      SwitchLanguage(params->get(1));
    });

    Command::Add("language_apply", []
    {
      if (listNames.empty()) // Not initialized yet.
        return;

      // Take a name as well, from the console, say.
      //
      const auto v (ui_language.get<std::string>());

      if (!v.empty() && std::ranges::all_of(v, [] (char c) {return c >= '0' && c <= '9';}))
      {
        const int i (std::atoi(v.c_str()));
        if (i < static_cast<int>(listNames.size()))
          SwitchLanguage(listNames[i]);
      }
      else
        SwitchLanguage(v);
    });
  }
}
