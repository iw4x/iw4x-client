#include <Components/Modules/Sentry.hpp>
#include "ScriptPatches.hpp"
#include "Script.hpp"
#include "ScriptError.hpp"

using namespace Utils::String;

namespace Components::GSC
{
  constexpr auto offset = 511;

  namespace
  {
    // Script memory, which holds script strings among other things, is an
    // array of slots. There is a bit for each slot, starting from the most
    // significant bit in each word, and the bit is set if the slot is free.
    //
    constexpr size_t mt_slot_size (12);
    constexpr size_t mt_slots (0x10000);

    using mt_bitmap = std::array<uint32_t, mt_slots / 32>;

    struct mt_usage
    {
      size_t free;    // Number of free slots.
      size_t largest; // Number of slots in the largest free block.
    };

    // Return how many slots IW4 allocates for size bytes.
    //
    constexpr size_t
    mt_block (size_t size)
    {
      return std::bit_ceil (
        std::max<size_t> ((size + mt_slot_size - 1) / mt_slot_size, 1));
    }

    // Note that the number of slots in a block is a power of two and that
    // IW4 only places a block at a multiple of this number. So the longest
    // run of free slots can be larger than the largest block that IW4 can
    // allocate.
    //
    mt_usage
    mt_measure (const mt_bitmap& m)
    {
      // Start with single slots and keep merging pairs of free blocks.
      //
      std::vector<bool> bs (mt_slots);

      for (size_t i (0); i != mt_slots; ++i)
        bs[i] = (m[i / 32] & (0x80000000u >> (i % 32))) != 0;

      mt_usage r {static_cast<size_t> (std::ranges::count (bs, true)), 0};

      for (size_t n (1); std::ranges::find (bs, true) != bs.end (); n *= 2)
      {
        r.largest = n;

        if (bs.size () == 1)
          break;

        for (size_t i (0); i != bs.size () / 2; ++i)
          bs[i] = bs[2 * i] && bs[2 * i + 1];

        bs.resize (bs.size () / 2);
      }

      return r;
    }
  }

  Game::game_hudelem_s* ScriptPatches::HECmd_GetHudElem(Game::scr_entref_t entref)
  {
    if (entref.classnum != 1)
    {
      Game::Scr_ObjectError("not a hud element");
      return nullptr;
    }

    assert(entref.entnum < 1024);
    return &Game::g_hudelems[entref.entnum];
  }

  void ScriptPatches::Scr_TableLookupIStringByRow_Hk()
  {
    if (Game::Scr_GetNumParam() < 3)
    {
      Game::Scr_Error("USAGE: tableLookupIStringByRow( filename, rowNum, returnValueColumnNum )");
      return;
    }

    const auto* fileName = Game::Scr_GetString(0);
    const auto rowNum = Game::Scr_GetInt(1);
    const auto returnValueColumnNum = Game::Scr_GetInt(2);

    const auto* table = Game::DB_FindXAssetHeader(Game::ASSET_TYPE_STRINGTABLE, fileName).stringTable;

    if (!table)
    {
      Game::Scr_ParamError(0, Utils::String::VA("%s does not exist", fileName));
      return;
    }

    const auto* value = Game::StringTable_GetColumnValueForRow(table, rowNum, returnValueColumnNum);
    Game::Scr_AddIString(value);
  }

  // Return the frames of the running thread, innermost first, as the script
  // functions they are in. See ScriptError::DescribeCodePos() for details.
  //
  std::string ScriptPatches::DescribeFrames ()
  {
    const auto& fs (*reinterpret_cast<Game::function_stack_t*> (0x142287F78));

    std::string r (ScriptError::DescribeCodePos (fs.pos));
    for (int i (Game::scrVmPub->function_count - 1); i > 0; --i)
    {
      r += ", ";
      r += ScriptError::DescribeCodePos (Game::scrVmPub->function_frame_start[i].fs.pos);
    }

    return r;
  }

  // Log and report that the script state is corrupt and end the match.
  //
  void ScriptPatches::ReportCorruptState (const std::string& logger, const std::string& details)
  {
    Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}\n", details);

    if (auto* r = Sentry::Runtime ())
      r->capture (SENTRY_LEVEL_ERROR, logger, details);

    Logger::Error (Game::ERR_DROP,
                   "Script error: the game's script state is corrupt, so "
                   "the match had to end.");
  }

  // Make sure the stack of a thread that is about to wait is sane before the
  // game archives it.
  //
  // When a thread waits, the game copies what its frame has on the stack,
  // that is, from the start of the frame to the top. We've seen the top end
  // up below the start (with Bot Warfare in a private match), at which point
  // the copy runs off the bottom of the stack and crashes. Something corrupts
  // the VM before that and we don't know what yet. So instead of crashing we
  // end the match with an error and offer to report what we know about the
  // stack, which is hopefully enough to find the culprit.
  //
  // Note that we don't try to recover: by now the stack can't be trusted and
  // carrying on would only move the crash somewhere else.
  //
  unsigned int ScriptPatches::VM_ArchiveStack_Hk()
  {
    const auto& fs (*reinterpret_cast<Game::function_stack_t*> (0x142287F78));

    if (fs.top < fs.startTop)
    {
      const auto details (
        std::format ("script stack is corrupt: top is {} values below the "
                     "start of the frame (frames {}: {}; fs_game '{}')",
                     fs.startTop - fs.top,
                     Game::scrVmPub->function_count,
                     DescribeFrames (),
                     (*Game::fs_gameDirVar)->current.string));

      ReportCorruptState ("script_stack", details);
    }

    return Utils::Hook::Call<unsigned int ()> (0x1402299C0) ();
  }

  // Report the id passed to RemoveRefToObject() that can't be an object and
  // end the match. See the RemoveRefToObject() hook below for details.
  //
  // We've seen RemoveRefToObject() crash on such an id in a private match
  // without mods. This is most likely the same corruption that
  // VM_ArchiveStack_Hk() detects, only noticed before any thread waits, so we
  // handle it the same way. Note that the caller is what we are after: it is
  // where the bad id comes from (or at least passes through). If a script is
  // running, we also describe its frames, which is where to look next.
  //
  void ScriptPatches::RemoveRefToObject_Bad (unsigned int id, uintptr_t caller)
  {
    const auto frames (Game::scrVmPub->function_count > 0
                       ? DescribeFrames ()
                       : std::string ("none"));

    ReportCorruptState (
      "script_object",
      std::format ("script object id {:#x} is out of range (called from "
                   "{:#x}, frames {}: {}; fs_game '{}')",
                   id,
                   caller,
                   Game::scrVmPub->function_count,
                   frames,
                   (*Game::fs_gameDirVar)->current.string));
  }

  // Fail because there is no free block for size bytes of script memory.
  //
  // IW4's error doesn't say why there is no free block (and on the server
  // thread it doesn't even include the size). For example, script memory may
  // have enough free slots but be too fragmented for this block. So we add
  // this information to the error.
  //
  // Note that Sentry groups these errors by message. So we only include
  // numbers there (which it ignores when grouping) and leave the rest in the
  // console and breadcrumbs.
  //
  // Note also that the other thread can still allocate and free while we copy
  // the bitmap, so the numbers are approximate. The same goes for the frames:
  // if we are not on the server thread, then they may not be ours.
  //
  // Return true if we are on the server thread, the same as the call that we
  // replace. Normally the error doesn't return. But if it does, then IW4 uses
  // this result to raise the original error.
  //
  bool ScriptPatches::MT_AllocIndex_Failed (const int size)
  {
    const auto* words (reinterpret_cast<const volatile uint32_t*> (0x141EED480));

    mt_bitmap m;
    for (size_t i (0); i != m.size (); ++i)
      m[i] = words[i];

    const mt_usage u (mt_measure (m));
    const bool server (Game::Sys_IsServerThread ());

    const auto usage (
      std::format ("{} bytes need a block of {} slots, {} of {} slots are "
                   "free, largest free block is {} slots",
                   size,
                   mt_block (static_cast<size_t> (size)),
                   u.free,
                   mt_slots,
                   u.largest));

    const auto details (
      std::format ("script memory: {} ({} thread, frames {}: {}; "
                   "fs_game '{}')",
                   usage,
                   server ? "server" : "other",
                   Game::scrVmPub->function_count,
                   Game::scrVmPub->function_count > 0
                   ? DescribeFrames ()
                   : std::string ("none"),
                   (*Game::fs_gameDirVar)->current.string));

    Sentry::Leave (::Sentry::trail::error, SENTRY_LEVEL_FATAL, details);
    Logger::PrintError (Game::CON_CHANNEL_ERROR, "{}\n", details);

    if (server)
      Game::Sys_Error ("failed memory allocation for script usage (%s)",
                       usage.c_str ());
    else
      Game::Com_Error (Game::ERR_DROP,
                       "\x15" "MT_AllocIndex: failed memory allocation for "
                       "script usage (%s)",
                       usage.c_str ());

    return server;
  }

  ScriptPatches::ScriptPatches()
  {
    // Give the script compiler more room. Scr_BeginLoadScripts() makes it a
    // 1.5MB hunk, which holds the source of every script until they are all
    // compiled, and a mod with a lot of scripts runs out of it ("out of
    // memory for 'Scr_BeginLoadScripts'"). Note that the hunk only reserves
    // the address space and commits what it uses, so this costs us nothing
    // unless a mod actually needs it.
    //
    Utils::Hook::Replace32(0x14021C0C4, 5, 0x180000, 0x1000000);

    Utils::Hook (0x14022B80E, VM_ArchiveStack_Hk, HOOK_CALL).install ()->quick (); // VM_Execute: wait.
    Utils::Hook (0x14022B8AE, VM_ArchiveStack_Hk, HOOK_CALL).install ()->quick (); // VM_Execute: waittillframeend.
    Utils::Hook (0x14022BE68, VM_ArchiveStack_Hk, HOOK_CALL).install ()->quick (); // VM_Execute: waittill.

    // Make sure the id passed to RemoveRefToObject() is an object, that is,
    // it is in the parent part of the variable list (child ids start at
    // 0x9002). Otherwise the function decrements a reference count somewhere
    // in memory and, if we are lucky, crashes. Should RemoveRefToObject_Bad()
    // return, the stub skips the call rather than crash.
    //
    Utils::Hook (0x1402233A0, ScriptPatches_RemoveRefToObject_Stub, HOOK_JUMP).install ()->quick ();

    // Add script memory usage to the error if there is no free block (see
    // MT_AllocIndex_Failed()). Note that IW4 only makes this call once the
    // allocation has failed, so the hook costs nothing otherwise.
    //
    Utils::Hook (0x14021C70E, ScriptPatches_MT_AllocIndex_Stub, HOOK_CALL).install ()->quick (); // MT_AllocIndex: Sys_IsServerThread().

    // Correct builtin function pointer
    Utils::Hook::Set<Game::BuiltinFunction>(0x1404213E8, Scr_TableLookupIStringByRow_Hk);

    Script::AddMethod("ClearHudText", [](Game::scr_entref_t entref) -> void
    {
      auto* hud = HECmd_GetHudElem(entref);

      // Frees config string up
      if ((hud->elem).text)
      {
        Game::SV_SetConfigstring((hud->elem).text + offset, nullptr);
      }
    });
  }
}

void ScriptPatches_RemoveRefToObject_Bad(unsigned int id, uintptr_t caller)
{
  Components::GSC::ScriptPatches::RemoveRefToObject_Bad(id, caller);
}

bool ScriptPatches_MT_AllocIndex_Failed(int size)
{
  return Components::GSC::ScriptPatches::MT_AllocIndex_Failed(size);
}
