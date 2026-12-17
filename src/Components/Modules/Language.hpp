#pragma once

namespace Components
{
  // Switch the game's language from the options menu or the console rather
  // than by editing localization.txt.
  //
  // IW4 takes its language from the first line of localization.txt when it
  // starts, and that decides the localized zones (zone/<language>/) as well
  // as loc_language, which picks the strings and the localized iwds. So the
  // language can only change with a restart. We keep the player's pick in
  // players/language.txt and use it in place of localization.txt's, as long
  // as that language is installed.
  //
  //   language            print the current and installed languages
  //   language <name>     switch to this language (restarts the game)
  //   language_apply      switch to the language picked in the menu
  //
  // The game options menu (in the rawfiles) picks from ui_languageList into
  // ui_language and shows its apply button while that differs from
  // ui_languageCurrent.
  //
  class Language : public Component
  {
  public:
    Language();

    // If we were started by a language switch, wait for the game that
    // started us to exit.
    //
    static void WaitForRestart();

  private:
    static bool Win_InitLocalization_Hk(int* language);
  };
}
