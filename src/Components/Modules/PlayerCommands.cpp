#include "PlayerCommands.hpp"

#include <algorithm> // ranges::any_of()
#include <array>
#include <cassert>
#include <cstddef>   // offsetof
#include <cstdint>
#include <cstring>   // strlen(), strncmp()
#include <format>    // format_to_n()
#include <span>

#include "Bindings.hpp"

using namespace std;

namespace Components
{
  namespace
  {
    constexpr uintptr_t image_base (0x140000000);

    // A registration of notifyOnPlayerCommand(): the player's client number,
    // the command's index into the binding table, and the notify as a script
    // string.
    //
    struct registration
    {
      int      client;
      uint16_t command;
      uint16_t notify;
    };

    static_assert (sizeof (registration) == 8);

    // IW4's array of registrations and its size, and the size of ours.
    //
    constexpr uintptr_t game_registrations (0x141BD0760);
    constexpr uint32_t  game_max_registrations (256);
    constexpr uint32_t  max_registrations (4096);

    // The instructions that reach IW4's array, each a 7-byte lea of the
    // registration's member at offset.
    //
    struct registration_lea
    {
      uintptr_t place;
      uintptr_t offset;
    };

    const registration_lea registration_leas[] =
    {
      {0x1401E70C6, offsetof (registration, command)}, // Notify.
      {0x1401E7123, offsetof (registration, notify)},  // Clear.
      {0x1401E7840, offsetof (registration, command)}, // Load.
      {0x1401E7909, offsetof (registration, command)}, // Register (find).
      {0x1401E794C, offsetof (registration, client)},  // Register (append).
      {0x1401E7A2F, offsetof (registration, command)}, // Save.
      {0x1401E7EB3, offsetof (registration, notify)}   // Clear.
    };

    // The commands that x86 never tells the server about.
    //
    const char* const unnotified_commands[] = {"", "exec", "cmd"};

    // The bindings that CL_ExecBinding() runs through the command buffer.
    //
    const char* const buffered_bindings[] = {"chatmodepublic", "chatmodeteam"};

    // Return true if the command is one of commands, ignoring case as x86
    // does.
    //
    bool
    contains (span<const char* const> commands, const char* command)
    {
      return ranges::any_of (commands, [command] (const char* c)
      {
        return Game::I_stricmp (c, command) == 0;
      });
    }

    // Return true if we should skip the command's notify since too many
    // reliable commands are pending and they already include one for it.
    //
    // A command that runs over and over (say, from a menu slider's action
    // while dragging it) can add notifies faster than the server acknowledges
    // them. And once more than 128 reliable commands are pending, IW4 drops
    // the client with "Client command overflow".
    //
    // Note that we don't skip every notify past the threshold, since scripts
    // may well need it (for +attack, etc). Note also that we only compare
    // names, so a pending notify counts even if its arguments are different.
    //
    bool
    notify_pending (int local_client, const char* command)
    {
      const Game::clientConnection_t& c (
        Game::clientConnections[local_client]);

      AssertOffset (Game::clientConnection_t, reliableSequence, 0x134);
      AssertOffset (Game::clientConnection_t, reliableAcknowledge, 0x138);
      AssertOffset (Game::clientConnection_t, reliableCommands, 0x13C);

      if (c.reliableSequence - c.reliableAcknowledge < 64)
        return false;

      const size_t n (strlen (command));

      for (int i (c.reliableAcknowledge + 1); i <= c.reliableSequence; ++i)
      {
        const char* r (c.reliableCommands[i & 127]);

        if (strncmp (r, "nt ", 3) == 0       &&
            strncmp (r + 3, command, n) == 0 &&
            (r[3 + n] == '\0' || r[3 + n] == ' '))
          return true;
      }

      return false;
    }

    // Tell the server about the command that Cmd_ExecuteSingleCommand() has
    // just tokenized, the way x86 does before running it.
    //
    void
    send_command_notify (int local_client)
    {
      const Game::CmdArgs& a (*Game::cmd_args);

      // Only a command that runs at the top level in an active game. Skip it
      // while paused, as well as during a demo.
      //
      const Game::connstate_t s (
        Game::CL_GetLocalClientConnectionState (local_client));

      if (s < Game::CA_ACTIVE                               ||
          Game::clientConnections[local_client].demoplaying ||
          (*Game::cl_paused)->current.integer != 0          ||
          a.nesting != 0)
        return;

      assert (a.argc[0] > 0);

      const span<const char*> args (a.argv[0], a.argc[0]);

      if (contains (unnotified_commands, args[0]) ||
          notify_pending (local_client, args[0]))
        return;

      // Build the command in a buffer as large as a reliable command, cutting
      // off whatever doesn't fit, as x86 does.
      //
      // Note that x86 leaves out the last two arguments, presumably since a
      // button command from a key gets the key and the event's time there
      // (see Bindings::Execute()) and the server doesn't need them. It does
      // so for any command though, and so we do the same.
      //
      array<char, 1024> b;
      char* const e (b.data () + b.size () - 1);

      char* p (format_to_n (b.data (), e - b.data (), "nt {}", args[0]).out);

      const size_t n (args.size () > 3 ? args.size () - 3 : 0);

      for (const char* arg: args.subspan (1, n))
        p = format_to_n (p, e - p, " {}", arg).out;

      *p = '\0';

      Game::CL_AddReliableCommand (local_client, b.data ());
    }

    // CL_ExecBinding() tells the server about IW4's bindings by index before
    // it runs them. It runs all of them directly, except for chatmodepublic
    // and chatmodeteam, which go through the command buffer.
    // send_command_notify() now tells the server about these two as well, so
    // we skip them here to keep the scripts from being notified twice.
    //
    // Note that these notifies don't go through send_command_notify(), so we
    // have to check for pending ones here as well.
    //
    const auto CL_SendBindingNotify (
      reinterpret_cast<void (*) (int, int)> (0x1400F8740));

    void
    send_binding_notify (int local_client, int binding)
    {
      const char* c (Game::keyBindingCommands[binding]);

      if (contains (buffered_bindings, c) || notify_pending (local_client, c))
        return;

      CL_SendBindingNotify (local_client, binding);
    }
  }

  player_commands::
  player_commands ()
  {
    // Move the registrations to an array of max_registrations. Every
    // function that touches them reaches IW4's array with a lea, and only
    // notifyOnPlayerCommand() checks the count against its size.
    //
    // Note that we allocate the array near the image, since the leas reach
    // it with 32-bit displacements.
    //
    const uintptr_t rs (reinterpret_cast<uintptr_t> (
      Utils::Hook::AllocateNear (image_base,
                                 max_registrations * sizeof (registration))));

    for (const registration_lea& l: registration_leas)
      Utils::Hook::Displace (l.place,
                             7,
                             game_registrations + l.offset,
                             rs + l.offset);

    Utils::Hook::Replace32 (0x1401E7930,
                            7,
                            game_max_registrations,
                            max_registrations);

    // Look the command up for notifyOnPlayerCommand() with FindOrAdd(),
    // which adds a command that the table doesn't have yet. IW4's lookup
    // drops it.
    //
    Utils::Hook (0x1401E78D7, Bindings::FindOrAdd, HOOK_CALL)
      .install ()->quick ();

    if (Dedicated::IsEnabled ())
      return;

    // Send nt where x86's Cmd_ExecuteSingleCommand() does, right after it
    // tokenizes the command and before it looks the command up. The stub
    // calls us with the local client from r14d and then does the lea that
    // our jump replaces.
    //
    // Note that the stub is free to call us, since nothing past that point
    // counts on a volatile register before setting it.
    //
    Utils::Hook (0x1401E73D3, PlayerCommands_Notify_Stub, HOOK_JUMP)
      .install ()->quick ();

    Utils::Hook (0x1400F5F01, send_binding_notify, HOOK_CALL)
      .install ()->quick ();
  }
}

void
PlayerCommands_Notify (int local_client)
{
  Components::send_command_notify (local_client);
}
