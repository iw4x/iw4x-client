#pragma once

extern "C"
{
  void
  PlayerCommands_Notify_Stub ();

  void
  PlayerCommands_Notify (int local_client);
}

namespace Components
{
  // Make notifyOnPlayerCommand() work for any command, as it does on x86.
  //
  // A script calls notifyOnPlayerCommand() to be notified whenever a player
  // runs a command that it names. That can be a button command that a key is
  // bound to (+attack, say), and it can just as well be something typed into
  // the console. Mods rely on this a lot to give players extra commands (a
  // ufo command, for example), since the client forwards a command that it
  // doesn't know to the server anyway.
  //
  // On x86 this works by name. Cmd_ExecuteSingleCommand() tells the server
  // about every command that the client runs at the top level by sending nt
  // followed by the command, and the server notifies the scripts that
  // registered that command for the player.
  //
  // x64 does it by index instead (see Bindings for the table). Only a key
  // that is bound to one of IW4's 78 commands tells the server, from
  // CL_ExecBinding(), and notifyOnPlayerCommand() drops a command that isn't
  // in the table without a word. So a mod's command never gets notified, be
  // it typed into the console, be it bound to a key. Worse, the server keeps
  // every registration (for all the players) in one array of 256 entries,
  // which a mod with a few dozen commands fills up with a handful of players.
  //
  // So we bring back x86's half of it. The client again sends nt from
  // Cmd_ExecuteSingleCommand(), which x64 compiles out, and the server
  // registers a command that it doesn't know by adding it to the table, so
  // that it ends up with an index like any other (Compatibility translates
  // the name to it). We also move the registrations to a larger array.
  //
  class player_commands: public Component
  {
  public:
    player_commands ();
  };
}
