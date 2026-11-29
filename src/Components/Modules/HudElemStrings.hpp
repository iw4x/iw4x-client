#pragma once

extern "C"
{
  void
  HudElemStrings_Text_Stub ();

  bool
  HudElemStrings_Text (const Game::hudelem_s* elem, char* text);
}

namespace Components
{
  // The hud elements that show the map name and the gametype, whose strings
  // the server keeps in configstrings. The scripts make them with the
  // setmapnamestring() and setgametypestring() methods.
  //
  // x86 has a hud element type for each, which x64 compiles out along with
  // the two methods. We could add the types back, but x64's client switches
  // on the type in a good number of places (the text, the width, the height,
  // and the drawing itself), which would all have to learn about them. So
  // instead we keep each such element as a player name element, the closest
  // that x64 has, with a value that no player name element can have (a
  // player name element's value is a client number). We then translate it to
  // and from x86's type on the wire and give it its string where x64 gives a
  // player name element the player's name.
  //
  class hud_elem_strings: public Component
  {
  public:
    hud_elem_strings ();

    // If the element is one of ours, translate it to its x86 form, which is
    // how it goes over the wire, and return true. Otherwise, leave it as it
    // is and return false.
    //
    static bool
    to_wire (Game::hudelem_s&);

    // If the element in its x86 form is one of ours, translate it to its x64
    // form and return true. Otherwise, leave it as it is and return false.
    //
    static bool
    from_wire (Game::hudelem_s&);
  };
}
