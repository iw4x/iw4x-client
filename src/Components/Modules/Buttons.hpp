#pragma once

namespace Components
{
  // Bring back the button commands (+attack, weapnext, and so on) that x64
  // compiled out.
  //
  // On x86 these are console commands like any other. A key bound to
  // +attack runs "+attack <key> <time>" through the command buffer, and so
  // does anything else that wants to press a button: a script, a vstr, the
  // console, our controller. x64 only knows them as binding table entries
  // (see Bindings), and CL_ExecBinding() runs each of them inline in a
  // switch over that table. So on x64 typing +attack into the console gets
  // you "Unknown command", and the controller, which presses its buttons the
  // x86 way, could move but not shoot.
  //
  // So we register them again. Each command parses its arguments the way
  // that x86 parses them: the key and the time for a button, the slot number
  // for +actionslot. Then it does what x64's CL_ExecBinding() does for the
  // same entry. Where x86 and x64 differ (x64 checks for voice chat before
  // +talk, say), we go by x64, since that is what a key bound to the command
  // does, and the two had better agree.
  //
  // Note that x86 also tells the server about every command that it runs
  // while in a game, which is what lets the scripts wait on the button
  // commands (see notifyCommands in Compatibility). x64 only does so for the
  // bindings that it runs, so we do it ourselves for these.
  //
  class Buttons : public Component
  {
  public:
    Buttons();
  };
}
