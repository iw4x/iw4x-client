#include "FileSystem.hpp"
#include "Maps.hpp"
#include "Sound.hpp"

namespace Components
{
  // patch max file amount returned by Sys_ListFiles
  constexpr auto FILE_COUNT_MULTIPLIER = 8;
  constexpr auto NEW_MAX_FILES_LISTED = 8191 * FILE_COUNT_MULTIPLIER;

  std::mutex FileSystem::Mutex;
  std::recursive_mutex FileSystem::FSMutex;
  Utils::Memory::Allocator FileSystem::MemAllocator;

  int (*FileSystem::FS_FOpenFileReadForThread_Original)(const char* filename, Game::fileHandle_t* file, int thread);
  Game::iwd_t* (*FileSystem::FS_IsShippedIWD_Original) (const char* path, const char* name);

  void FileSystem::File::read(Game::FsThread thread)
  {
    std::lock_guard _(FSMutex);

    assert(!filePath.empty());

    Game::fileHandle_t handle;
    const auto len = Game::FS_FOpenFileReadForThread(filePath.data(), &handle, thread);

    if (!handle)
    {
      return;
    }

    auto* buf = AllocateFile(len + 1);

    [[maybe_unused]] auto bytesRead = Game::FS_Read(buf, len, handle);

    assert(bytesRead == len);

    buf[len] = '\0';

    Game::FS_FCloseFile(handle);

    this->buffer.append(buf, len);
    FreeFile(buf);
  }

  void FileSystem::RawFile::read()
  {
    this->buffer.clear();

    auto* rawfile = Game::DB_FindXAssetHeader(Game::XAssetType::ASSET_TYPE_RAWFILE, this->filePath.data()).rawfile;
    if (!rawfile || Game::DB_IsXAssetDefault(Game::XAssetType::ASSET_TYPE_RAWFILE, this->filePath.data())) return;

    this->buffer.resize(Game::DB_GetRawFileLen(rawfile));
    Game::DB_GetRawBuffer(rawfile, this->buffer.data(), static_cast<int>(this->buffer.size()));
  }

  // Note that on the database thread we open the file through the thread's
  // only file handle, which IW4 also reads images through, so we keep the
  // others off it until we close the file (see FSMutex).
  //
  FileSystem::FileReader::FileReader(std::string file) : handle(0), name(std::move(file))
  {
    if (Game::Sys_IsDatabaseThread())
    {
      this->lock = std::unique_lock(FSMutex);
    }

    this->size = Game::FS_FOpenFileReadCurrentThread(this->name.data(), &this->handle);
  }

  FileSystem::FileReader::~FileReader()
  {
    if (this->exists() && this->handle)
    {
      Game::FS_FCloseFile(this->handle);
    }
  }

  bool FileSystem::FileReader::exists() const noexcept
  {
    return (this->size >= 0 && this->handle);
  }

  std::string FileSystem::FileReader::getName() const
  {
    return this->name;
  }

  int FileSystem::FileReader::getSize() const noexcept
  {
    return this->size;
  }

  std::string FileSystem::FileReader::getBuffer() const
  {
    Utils::Memory::Allocator allocator;
    if (!this->exists()) return {};

    const auto position = Game::FS_FTell(this->handle);
    this->seek(0, Game::FS_SEEK_SET);

    char* buffer = allocator.allocateArray<char>(this->size);
    if (!this->read(buffer, this->size))
    {
      this->seek(position, Game::FS_SEEK_SET);
      return {};
    }

    this->seek(position, Game::FS_SEEK_SET);

    return {buffer, static_cast<std::size_t>(this->size)};
  }

  bool FileSystem::FileReader::read(void* buffer, std::size_t _size) const noexcept
  {
    if (!this->exists() || static_cast<std::size_t>(this->size) < _size || Game::FS_Read(buffer, static_cast<int>(_size), this->handle) != static_cast<int>(_size))
    {
      return false;
    }

    return true;
  }

  void FileSystem::FileReader::seek(int offset, int origin) const
  {
    if (this->exists())
    {
      Game::FS_Seek(this->handle, offset, origin);
    }
  }

  void FileSystem::FileWriter::write(const std::string& data) const
  {
    if (this->handle)
    {
      Game::FS_Write(data.data(), static_cast<int>(data.size()), this->handle);
    }
  }

  void FileSystem::FileWriter::open(bool append)
  {
    // x64 inlines FS_FOpenFileAppend(), which we call on x86, into
    // FS_FOpenFileByMode(), so we open the file through the latter. If the
    // file can't be opened, it leaves the handle 0, the same as
    // FS_FOpenFileWrite() does, so the rest of the writer doesn't have to
    // care which one it was.
    //
    if (append)
    {
      Game::FS_FOpenFileByMode(this->filePath.data(), &this->handle, Game::FS_APPEND);
    }
    else
    {
      this->handle = Game::FS_FOpenFileWrite(this->filePath.data());
    }
  }

  void FileSystem::FileWriter::close()
  {
    if (this->handle)
    {
      Game::FS_FCloseFile(this->handle);
      this->handle = 0;
    }
  }

  std::filesystem::path FileSystem::GetAppdataPath()
  {
    PWSTR path;
    if (!SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)))
    {
      throw std::runtime_error("Failed to read APPDATA path!");
    }

    auto _0 = gsl::finally([&path]
    {
      CoTaskMemFree(path);
    });

    return std::filesystem::path(path) / "iw4x";
  }

  std::vector<std::string> FileSystem::GetFileList(const std::string& path, const std::string& extension,  Game::FsListBehavior_e behaviour)
  {
    std::vector<std::string> fileList;

    auto numFiles = 0;
    const auto** files = Game::FS_ListFiles(path.data(), extension.data(), behaviour, &numFiles, 10);

    if (files)
    {
      for (int i = 0; i < numFiles; ++i)
      {
        if (files[i])
        {
          fileList.emplace_back(files[i]);
        }
      }

      Game::FS_FreeFileList(files, 10);
    }

    return fileList;
  }

  std::vector<std::string> FileSystem::GetSysFileList(const std::string& path, const std::string& extension, bool folders)
  {
    std::vector<std::string> fileList;

    auto numFiles = 0;
    const auto** files = Game::Sys_ListFiles(path.data(), extension.data(), nullptr, &numFiles, folders);

    if (files)
    {
      for (int i = 0; i < numFiles; ++i)
      {
        if (files[i])
        {
          fileList.emplace_back(files[i]);
        }
      }

      Game::Sys_FreeFileList(files);
    }

    return fileList;
  }

  // On x86 we call FS_BuildPathToFile() here, which only passes its
  // arguments on to FS_BuildOSPath(). x64 inlines it, so we just call the
  // latter ourselves.
  //
  bool FileSystem::_DeleteFile(const std::string& folder, const std::string& file)
  {
    char path[MAX_PATH]{};
    Game::FS_BuildOSPath((*Game::fs_basepath)->current.string, Game::fs_gamedir, Utils::String::VA("%s/%s", folder.data(), file.data()), path);
    return Game::FS_Remove(path);
  }

  int FileSystem::ReadFile(const char* path, char** buffer)
  {
    if (!buffer) return -1;
    if (!path) return -1;

    std::lock_guard _(Mutex);
    FileReader reader(path);

    int size = reader.getSize();
    if (reader.exists() && size >= 0)
    {
      *buffer = AllocateFile(size + 1);
      if (reader.read(*buffer, size)) return size;

      FreeFile(*buffer);
      *buffer = nullptr;
    }

    return -1;
  }

  char* FileSystem::AllocateFile(int size)
  {
    return MemAllocator.allocateArray<char>(size);
  }

  void FileSystem::FreeFile(void* buffer)
  {
    MemAllocator.free(buffer);
  }

  void FileSystem::RegisterFolder(const char* folder)
  {
    const std::string fs_cdpath = (*Game::fs_cdpath)->current.string;
    const std::string fs_basepath = (*Game::fs_basepath)->current.string;
    const std::string fs_homepath = (*Game::fs_homepath)->current.string;

    if (!fs_cdpath.empty())   Game::FS_AddLocalizedGameDirectory(fs_cdpath.data(),   folder);
    if (!fs_basepath.empty()) Game::FS_AddLocalizedGameDirectory(fs_basepath.data(), folder);
    if (!fs_homepath.empty()) Game::FS_AddLocalizedGameDirectory(fs_homepath.data(), folder);
  }

  void FileSystem::RegisterFolders()
  {
    RegisterFolder("userraw");
  }

  int FileSystem::Cmd_Exec_f_Stub(const char* s0, [[maybe_unused]] const char* s1)
  {
    Game::fileHandle_t f;
    const auto len = Game::FS_FOpenFileByMode(s0, &f, Game::FS_READ);
    if (len < 0)
    {
      return 1; // Not found
    }

    Game::FS_FCloseFile(f);
    return 0; // Found
  }

  // Run the command line's "set <dvar> <value>" (or seta) for the dvar that
  // matches, or for every dvar if match is NULL.
  //
  // x64 compiles Com_StartupVariable() out, so this is the x86 one
  // (0x4C92E0), down to letting the set command's handler, Dvar_Set_f(), do
  // the setting.
  //
  void FileSystem::Com_StartupVariable(const char* match)
  {
    const auto Dvar_Set_f(reinterpret_cast<void (*)()>(0x1401FC430));

    for (int i = 0; i < *Game::com_numConsoleLines; ++i)
    {
      Game::Cmd_TokenizeString(Game::com_consoleLines[i]);

      Command::ClientParams params;

      if (!match || !std::strcmp(params[1], match))
      {
        if (!_stricmp(params[0], "set"))
        {
          Dvar_Set_f();
        }
        else if (!_stricmp(params[0], "seta"))
        {
          Logger::Print(Game::CON_CHANNEL_SYSTEM,
            "\"SetA\" is deprecated.  Forcing \"{}\" to be a \"Set\" command, instead.\n",
            Game::com_consoleLines[i]);

          Dvar_Set_f();
        }
      }

      Game::Cmd_EndTokenizedString();
    }
  }

  // x86 runs the command line's file system and language dvars at the start
  // of FS_InitFilesystem(), before SEH_InitLanguage() and FS_Startup() get to
  // them, but x64 leaves these calls out. So, for example, a +set fs_game of
  // the command line misses the first FS_Startup(): the mod's directory is
  // left out, FastFiles::LoadInitialZones() doesn't load its mod.ff, and a
  // map started from the command line (+map, +devmap) then hangs on the mod's
  // scripts. The same goes for fs_basepath and the rest, so we put all of
  // x86's calls back in front of SEH_InitLanguage().
  //
  // Note that none of these dvars is registered yet (SEH_InitLanguage() and
  // FS_Startup() do that). Dvar_SetCommand() then creates them as external
  // dvars and the registration keeps their value, which is also how it works
  // on x86.
  //
  void FileSystem::FS_InitFilesystem_SEH_InitLanguage_Hk()
  {
    Com_StartupVariable("fs_cdpath");
    Com_StartupVariable("fs_basepath");
    Com_StartupVariable("fs_homepath");
    Com_StartupVariable("fs_game");
    Com_StartupVariable("fs_copyfiles");
    Com_StartupVariable("loc_language");

    Utils::Hook::Call<void()>(0x14024CFA0)(); // SEH_InitLanguage
  }

  // x86 also runs every command line dvar, three times over in
  // Com_Init_Try_Block_Function(): before Com_InitDvars(), after the configs
  // are executed, and before SND_InitDriver(). Each pass sets all of them
  // again, so the dvars registered in between get the command line value,
  // and the second pass overrides what the configs set. x64 leaves all three
  // out, so we put them back at the same points (the first one is in
  // Events::Com_InitDvars_Hk(), which already hooks that call).
  //
  // Without them a command line dvar only gets set when IW4 runs the startup
  // commands, which is after Com_Init_Try_Block_Function() has registered
  // and used most dvars. A latched dvar then only gets the latched value:
  // for example, with +set net_port on the command line the server still
  // listens on the default port.
  //
  // Note that x86 runs the second pass right before it stores a float of 1.0,
  // which x64 does just before Live_Init(). Since that float isn't a dvar,
  // we can just as well go after the store. That way we hook a plain call,
  // the one to Live_Init(), and not a jump target.
  //
  void FileSystem::Com_Init_Live_Init_Hk()
  {
    Com_StartupVariable(nullptr);

    Utils::Hook::Call<void()>(0x1402A20F0)(); // Live_Init
  }

  void FileSystem::Com_Init_SND_InitDriver_Hk()
  {
    Com_StartupVariable(nullptr);

    Utils::Hook::Call<void()>(0x1402C0140)(); // SND_InitDriver
  }

  void FileSystem::FsStartupSync(const char* a1)
  {
    std::lock_guard _(FSMutex);
    return Utils::Hook::Call<void(const char*)>(0x140276D70)(a1); // FS_Startup
  }

  void FileSystem::FsRestartSync(int localClientNum, int checksumFeed)
  {
    // Let the database thread finish what it's loading before we take the
    // lock. FS_Restart() starts by doing the same (DB_SyncXAssets()), but the
    // database thread reads the images of the zones it loads through us (see
    // LoadTextureSync()), so waiting with the lock held deadlocks. Which is
    // what happens when the command line starts a map (+map) while the
    // startup zones, mod.ff among them, are still loading. FS_Restart()'s
    // own call then has nothing left to wait for.
    //
    Game::DB_SyncXAssets();

    std::lock_guard _(FSMutex);
    Maps::GetUserMap()->freeIwd();
    Utils::Hook::Call<void(int, int)>(0x1402764D0)(localClientNum, checksumFeed); // FS_Restart
    Maps::GetUserMap()->reloadIwd();
    Sound::ClearStreamCache();
  }

  // Restart the file system if it needs one, returning true if it did.
  //
  // x64 compiles FS_ConditionalRestart() out (FS_NeedRestart() is left with
  // a single caller, in CL_ParseGamestate()), so this is the x86 one. On x86
  // we hook its call of FS_Restart() to go through FsRestartSync(), and here
  // we can simply call that ourselves.
  //
  bool FileSystem::FS_ConditionalRestart(const int localClientNum, const int checksumFeed)
  {
    if (!Utils::Hook::Call<int(int)>(0x140275FD0)(checksumFeed)) // FS_NeedRestart
    {
      return false;
    }

    FsRestartSync(localClientNum, checksumFeed);
    return true;
  }

  // x86 restarts the file system in CL_Vid_Restart_f(), right before it
  // updates the language, so that a mod or a language picked from the menu
  // takes effect. And if it did restart, it reloads the mod's stats further
  // down (see FileSystem_VidRestarted). Not sure why x64 leaves this out,
  // perhaps the later revision handles mods some other way. Either way we
  // want x86's behavior, so we put the restart back in front of
  // SEH_UpdateLanguageInfo().
  //
  void FileSystem::CL_Vid_Restart_f_UpdateLanguageInfo_Hk()
  {
    AssertOffset(Game::clientConnection_t, checksumFeed, 0x130);

    FileSystem_VidRestarted = FS_ConditionalRestart(0, Game::clientConnections[0].checksumFeed);

    Utils::Hook::Call<void()>(0x14024D840)(); // SEH_UpdateLanguageInfo
  }

  // Note that FS_Shutdown() takes no argument on x64 (Com_Quitf() still
  // passes it 1, presumably out of habit).
  //
  void FileSystem::FsShutdownSync()
  {
    std::lock_guard _(FSMutex);
    Maps::GetUserMap()->freeIwd();
    Utils::Hook::Call<void()>(0x140276A30)(); // FS_Shutdown
  }

  void FileSystem::DelayLoadImagesSync()
  {
    std::lock_guard _(FSMutex);
    return Utils::Hook::Call<void()>(0x14012EA90)(); // DB_LoadDelayedImages
  }

  int FileSystem::LoadTextureSync(Game::GfxImageLoadDef** loadDef, Game::GfxImage* image)
  {
    std::lock_guard _(FSMutex);
    return Game::Load_Texture(loadDef, image);
  }

  void FileSystem::IwdFreeStub(Game::iwd_t* iwd)
  {
    Maps::GetUserMap()->handlePackfile(iwd);
    Utils::Hook::Call<void(void*)>(0x14027DD10)(iwd); // free
  }

  Game::iwd_t* FileSystem::
  FS_IsShippedIWD_Hk (const char* path, const char* name)
  {
    AssertOffset (Game::iwd_t, numfiles, 0x314);
    AssertOffset (Game::iwd_t, buildBuffer, 0x328);

    Game::iwd_t* r (FS_IsShippedIWD_Original (path, name));

    // Note that IW4 zeroes the entries and then fills them in order, so it is
    // enough to check the last one.
    //
    if (r != nullptr &&
        r->numfiles > 0 &&
        r->buildBuffer[r->numfiles - 1].name == nullptr)
    {
      Logger::Error (Game::ERR_FATAL,
                     "Unable to read all files in {}.\n\n"
                     "The file is probably damaged. Repair or reinstall it "
                     "and try again.",
                     name);
    }

    return r;
  }

  namespace
  {
    // A shipped iwd that IW4 has loaded: its path and the checksum that it had
    // then.
    //
    struct shipped_iwd
    {
      std::string path;
      int checksum;
    };

    std::vector<shipped_iwd> shipped_iwds;

    // Record a shipped iwd that IW4 has just loaded. If IW4 has loaded an iwd
    // from this path before, then fail unless its checksum is still the same.
    //
    // IW4 does this bookkeeping in FS_AddIwdFilesForGameDirectory(), with a
    // table of 64 entries that it never clears, and once the table is full, an
    // iwd from a new path is a fatal 'Too many IWDs'. An entry is a path, and
    // the iwds that IW4 considers shipped are iw_00 to iw_23 plus the current
    // language's localized ones, 8 to 10 depending on the language (8 for
    // English). So a directory with the full set takes 32 to 34 entries.
    //
    // Two such directories are enough to fill the table, and we can have two:
    // IW4 adds its directories under fs_homepath as well as under fs_cdpath
    // and fs_basepath, and while those two are both ours (see
    // Sys_DefaultInstallPath_Hk()), fs_homepath is the base game's directory
    // if the launcher gives us one (see Sys_HomePath_Hk()). On top of that,
    // every later file system start (for a mod, say) adds any paths that are
    // new to the table, such as a newly picked language's localized iwds.
    //
    // Nothing else in IW4 reads this table, so we keep it in a vector, which
    // grows as needed, and do the same check against it. Note that we compare
    // the paths with I_stricmp(), the same as IW4.
    //
    // Other iwds don't go in the table (see IsShippedIwd()), since a download
    // can replace a mod's iwd while the game runs. The table keeps every path
    // loaded since the game started, so loading the new iwd would then be a
    // fatal 'IWD modified.', even if the mod was unloaded in between.
    //
    void
    add_shipped_iwd (const Game::iwd_t& iwd)
    {
      if (!FileSystem::IsShippedIwd (iwd.iwdBasename))
        return;

      auto i (std::ranges::find_if (
                shipped_iwds,
                [&iwd] (const std::string& p)
                {
                  return Game::I_stricmp (p.c_str (), iwd.iwdFilename) == 0;
                },
                &shipped_iwd::path));

      if (i == shipped_iwds.end ())
        shipped_iwds.push_back ({iwd.iwdFilename, iwd.checksum});
      else if (i->checksum != iwd.checksum)
        Game::Sys_Error ("IWD modified.");
    }
  }

  // Note that IW4 itself only loads iw_00 to iw_23 and the localized iwds,
  // and we let every other iwd through as well (see QuickPatch), a mod's
  // among them. A mod's iwd isn't a shipped one, though.
  //
  // Helpers for IsShippedIwd() where iwd names are ASCII, so that we don't go
  // through the locale.
  //
  // Note that Utils::String has helpers along these lines, but none of them
  // is a good fit here.
  //
  namespace
  {
    char
    lcase (char c)
    {
      return c >= 'A' && c <= 'Z' ? static_cast<char> (c - 'A' + 'a') : c;
    }

    bool
    alpha (char c)
    {
      return lcase (c) >= 'a' && lcase (c) <= 'z';
    }

    bool
    digit (char c)
    {
      return c >= '0' && c <= '9';
    }

    bool
    skip (std::string_view n, std::size_t& p, std::string_view l)
    {
      if (n.size () - p < l.size ())
        return false;

      for (std::size_t i (0); i != l.size (); ++i)
        if (lcase (n[p + i]) != l[i])
          return false;

      p += l.size ();
      return true;
    }

    bool
    skip_digits (std::string_view n, std::size_t& p)
    {
      std::size_t b (p);

      for (; p != n.size () && digit (n[p]); ++p) ;

      return p != b;
    }

    bool
    number (std::string_view n, std::size_t p)
    {
      return n.size () - p == 2 && digit (n[p]) && digit (n[p + 1]);
    }
  }

  bool FileSystem::
  IsShippedIwd (std::string_view n)
  {
    // Note that here and below p is at most the size of n.
    //
    std::size_t p (0);

    // localized_<language>_iwNN
    //
    // Note that language can itself contain '_', so it's everything up to the
    // trailing _iwNN.
    //
    if (skip (n, p, "localized_"))
    {
      if (n.size () - p < 6)
        return false;

      for (std::size_t e (n.size () - 5); p != e; ++p)
        if (!alpha (n[p]) && n[p] != '_')
          return false;

      return skip (n, p, "_iw") && number (n, p);
    }

    // iw_NN, iw4x_NN and iw_dlc<N>_NN
    //
    if (!skip (n, p, "iw"))
      return false;

    if (skip (n, p, "_dlc"))
    {
      if (!skip_digits (n, p) || !skip (n, p, "_"))
        return false;
    }
    else if (!skip (n, p, "4x_") && !skip (n, p, "_"))
      return false;

    return number (n, p);
  }

  const char* FileSystem::Sys_DefaultInstallPath_Hk()
  {
    static auto current_path = std::filesystem::current_path().string();
    return current_path.data();
  }

  FILE* FileSystem::FS_FileOpenReadText_Hk(const char* file)
  {
    const auto path = Utils::GetBaseFilesLocation();
    if (!path.empty() && Utils::IO::FileExists((path / file).string()))
    {
      return Game::FS_FileOpenReadText((path / file).string().data());
    }

    return Game::FS_FileOpenReadText(file);
  }

  // Look up localized files in other languages if the current language
  // doesn't have them.
  //
  // The search path has the localized iwds of every language we have but the
  // lookup only considers those of the current language. The localized zones,
  // however, are those of the installation's language (see Win_GetLanguage())
  // and ours fall back to English if we don't have them in that language (see
  // FastFiles::LoadLocalizeZones()). So, say, with an English installation
  // switched to Japanese, the zones refer to images that are only in the
  // English iwds and the game fails to find them.
  //
  // So if the lookup fails, we retry it with the installation's language and
  // then English in place of the current language for the localized iwds.
  // Note that this way the current language still takes precedence.
  //
  // Note also that files are looked up from several threads (for example,
  // images are loaded from the database thread), thus thread-local.
  //
  static thread_local int fallback_language (-1);

  // Return the languages to look up localized files in, in order.
  //
  static std::vector<int>
  lookup_languages ()
  {
    std::vector<int> r {Game::SEH_GetCurrentLanguage ()};

    auto add = [&r] (int l)
    {
      if (std::ranges::find (r, l) == r.end ())
        r.push_back (l);
    };

    if (const char* n = Game::Win_GetLanguage ())
    {
      auto ls (std::views::iota (0, static_cast<int> (Game::MAX_LANGUAGES)));
      auto i (std::ranges::find_if (ls,
                                    [n] (int l)
      {
        return std::strcmp (Game::SEH_GetLanguageName (l), n) == 0;
      }));

      if (i != ls.end ())
        add (*i);
    }

    add (Game::LANGUAGE_ENGLISH);
    return r;
  }

  int FileSystem::
  FS_FOpenFileReadForThread_Hk (const char* filename, Game::fileHandle_t* file, int thread)
  {
    int r (FS_FOpenFileReadForThread_Original (filename, file, thread));

    if (r == -1)
    {
      for (int l: lookup_languages () | std::views::drop (1))
      {
        fallback_language = l;
        r = FS_FOpenFileReadForThread_Original (filename, file, thread);
        fallback_language = -1;

        if (r != -1)
          break;
      }
    }

    return r;
  }

  int FileSystem::
  SEH_GetCurrentLanguage_Hk ()
  {
    return fallback_language != -1
      ? fallback_language
      : Game::SEH_GetCurrentLanguage ();
  }

  // Explain why an image couldn't be loaded if it is missing.
  //
  // All the game says is that it couldn't load the image, which tells the
  // player nothing. So if that's because its file is nowhere to be found (in
  // any of the languages we look it up in, see above), we say so as well as
  // what is the likely cause. Otherwise (the file is truncated, etc), we keep
  // the original error.
  //
  void FileSystem::
  Image_LoadError (Game::errorParm_t error, const char* fmt, const char* name)
  {
    std::string f (std::format ("images/{}.iwi", name));

    if (Game::FS_FOpenFileReadForThread (f.c_str (), nullptr, Game::FS_THREAD_MAIN) != -1)
    {
      Game::Com_Error (error, fmt, name);
      return;
    }

    std::string ls;
    {
      std::vector<int> v (lookup_languages ());
      for (std::size_t i (0); i != v.size (); ++i)
      {
        if (i != 0)
          ls += (i + 1 == v.size () ? " and " : ", ");

        ls += Game::SEH_GetLanguageName (v[i]);
      }
    }

    Logger::Error (error,
                   "Couldn't load image '{}': {} is missing for {}. "
                   "Your game files are likely incomplete.",
                   name, f, ls);
  }

  void FileSystem::
  FS_CompareIwds_strcpy_Hk (const char* name, char* dest)
  {
    Game::I_strncpyz (dest, name, MAX_QPATH);
  }

  void FileSystem::
  FS_CompareIwds_Localized_Hk (void*, const char* name, char* dest)
  {
    // IW4 copies the whole name and then cuts it off right after
    // "localized_", which it has already found in the name. Note that the
    // cut alone also writes past the buffer if "localized_" ends beyond it.
    //
    const char* l (std::strstr (name, "localized_"));
    assert (l != nullptr);

    std::size_t n (l - name + std::strlen ("localized_"));
    Game::I_strncpyz (dest, name, static_cast<int> (std::min<std::size_t> (n + 1, MAX_QPATH)));
  }

  void FileSystem::
  FS_CompareIwds_I_strncpyz_Hk (char* dest, const char* name, int size)
  {
    Game::I_strncpyz (dest, name, std::min (size, MAX_OSPATH));
  }

  const char* FileSystem::Sys_DefaultCDPath_Hk()
  {
    return Sys_DefaultInstallPath_Hk();
  }

  const char* FileSystem::Sys_HomePath_Hk()
  {
    const auto path = Utils::GetBaseFilesLocation();
    if (!path.empty())
    {
      static auto current_path = path.string();
      return current_path.data();
    }

    return "";
  }

  const char* FileSystem::Sys_Cwd_Hk()
  {
    return Sys_DefaultInstallPath_Hk();
  }

  Game::HunkUser* Hunk_UserCreate_Stub(int maxSize, const char* name, bool fixed, int type)
  {
    maxSize *= FILE_COUNT_MULTIPLIER;
    return Utils::Hook::Call<Game::HunkUser*(int, const char*, bool, int)>(0x14027D390)(maxSize, name, fixed, type);
  }

  bool FileSystem::FileWrapper_Rotate(const char* ospath)
  {
    constexpr auto MAX_BACKUPS = 20;

    std::string renamedPath;

    std::optional<int> oldestIndex;
    auto currentIndex = 0;
    std::filesystem::file_time_type oldestime{};

    // Check if the original file exists
    if (!Utils::IO::FileExists(ospath))
    {
      return true; // Return true if the file does not exist (no file to rotate)
    }

    for (; currentIndex < MAX_BACKUPS; ++currentIndex)
    {
      renamedPath = std::format("{0}.{1:03}", ospath, currentIndex);

      if (!Utils::IO::FileExists(renamedPath))
      {
        break; // Stop if an available slot is found
      }

      auto time = std::filesystem::last_write_time(renamedPath);
      if (!oldestIndex.has_value() || time < oldestime)
      {
        oldestime = time;
        oldestIndex = currentIndex;
      }
    }

    if (currentIndex == MAX_BACKUPS)
    {
      renamedPath = std::format("{0}.{1:03}", ospath, *oldestIndex);
      Utils::IO::RemoveFile(renamedPath); // Remove the oldest backup file
    }
    else
    {
      renamedPath = std::format("{0}.{1:03}", ospath, currentIndex);
    }

    // Rename the original file to the selected backup slot
    std::error_code ec;
    std::filesystem::rename(ospath, renamedPath, ec);

    return !ec;
  }

  bool FileSystem::FileRotate(const std::string& filename)
  {
    std::array<char, MAX_OSPATH> ospath{};

    const auto* basepath = (*Game::fs_homepath)->current.string;
    Game::FS_BuildOSPath(basepath, Game::fs_gamedir, filename.c_str(), ospath.data());
    return FileWrapper_Rotate(ospath.data());
  }

  FileSystem::FileSystem()
  {
    // Thread safe file system interaction
    Utils::Hook(0x140277607, AllocateFile, HOOK_CALL).install()->quick();
    Utils::Hook(Game::FS_FreeFile, FreeFile, HOOK_JUMP).install()->quick();

    // Filesystem config checks
    Utils::Hook(0x1401E7220, Cmd_Exec_f_Stub, HOOK_CALL).install()->quick();

    // Don't strip the folders from the config name (otherwise our ExecIsFSStub fails)
    //
    // On x64 that takes two nops rather than one: the call that strips the
    // folders, and the move of its result from rax into the argument
    // register. Without the second, rcx would get whatever rax holds after
    // the dropped call rather than the full name it already has.
    //
    Utils::Hook::Nop(0x1401E7211, 5);
    Utils::Hook::Nop(0x1401E721D, 3);

    // Register additional folders
    //
    // We do it in FS_Startup() right after it adds the base game directories
    // and before it gets to fs_game, the same as x86. Every directory added
    // goes in front of the ones before it, so this way userraw overrides the
    // base game and a mod overrides userraw.
    //
    // Note that FS_Startup() starts on fs_game by loading the dvar into rax,
    // which is the instruction we replace, so the stub repeats that load
    // after calling us. No volatile register is live at that point, which
    // makes this one rather painless.
    //
    Utils::Hook(0x14027706C, FileSystem_StartupStub, HOOK_JUMP).install()->quick();

    // exec whitelist removal
    //
    // x86 calls a function to check the config against the whitelist, while
    // x64 inlines it as a loop over the three entries. So rather than nop a
    // call, we make the jump it takes on a match unconditional, and every
    // config is then on the whitelist.
    //
    Utils::Hook::Set<std::uint8_t>(0x1401E76C6, 0xEB);

    // ignore 'no iwd files found in main'
    Utils::Hook::Nop(0x1402732AF, 5);

    // Ignore bad magic, when trying to free hunk when it's already cleared
    //
    // x86 writes a 'pop esi; ret' over the start of the error call so the
    // function returns right there. On x64 the error sits in a branch of its
    // own, and jumping from there to the epilogue amounts to the same thing.
    //
    Utils::Hook(0x14027DCA2, 0x14027DD09, HOOK_JUMP).install()->quick();

    // Run the command line's startup dvars (see
    // FS_InitFilesystem_SEH_InitLanguage_Hk()).
    //
    Utils::Hook(0x140275356, FS_InitFilesystem_SEH_InitLanguage_Hk, HOOK_CALL).install()->quick(); // FS_InitFilesystem

    // Run the command line's dvars (see Com_Init_Live_Init_Hk()).
    //
    Utils::Hook(0x1401F5403, Com_Init_Live_Init_Hk, HOOK_CALL).install()->quick(); // Com_Init_Try_Block_Function
    Utils::Hook(0x1401F5629, Com_Init_SND_InitDriver_Hk, HOOK_CALL).install()->quick(); // Com_Init_Try_Block_Function

    // Synchronize filesystem starts
    Utils::Hook(0x140275362, FsStartupSync, HOOK_CALL).install()->quick(); // FS_InitFilesystem
    Utils::Hook(0x1402765CF, FsStartupSync, HOOK_CALL).install()->quick(); // FS_Restart

    // Synchronize filesystem restarts
    //
    // x64 has one FS_Restart() call that x86 doesn't, in the function that
    // starts a party match (see Maps::StartMatch()). We are not sure whether
    // x86 restarts there some other way, but either way the call needs the
    // lock. What x64 lacks is the call in FS_ConditionalRestart(), which we
    // make ourselves (see above).
    //
    Utils::Hook(0x140239802, FsRestartSync, HOOK_CALL).install()->quick(); // SV_SpawnServer
    Utils::Hook(0x140100308, FsRestartSync, HOOK_CALL).install()->quick(); // CL_ParseGamestate
    Utils::Hook(0x140111FCF, FsRestartSync, HOOK_CALL).install()->quick(); // StartMatch

    // Restart the file system on vid_restart the way x86 does (see
    // CL_Vid_Restart_f_UpdateLanguageInfo_Hk()).
    //
    // The second hook replaces the 'cmp dword_140C5AE68, r15d' that decides
    // whether to reload the stats. The stub forces the reload if we
    // restarted and otherwise repeats the comparison, against 0 since r15d
    // is zero throughout CL_Vid_Restart_f().
    //
    Utils::Hook(0x1400FDD86, CL_Vid_Restart_f_UpdateLanguageInfo_Hk, HOOK_CALL).install()->quick(); // CL_Vid_Restart_f
    Utils::Hook(0x1400FDF36, FileSystem_VidRestartedStub, HOOK_CALL).install()->quick(); // CL_Vid_Restart_f
    Utils::Hook::Nop(0x1400FDF3B, 2);

    // Synchronize filesystem stops
    //
    // On x86 we also hook the call of FS_Shutdown() in FS_Restart(), but x64
    // inlines it there. That seems fine, though, since every caller of
    // FS_Restart() already goes through FsRestartSync(), which takes the lock
    // and frees the user map's iwd.
    //
    Utils::Hook(0x1401F58D1, FsShutdownSync, HOOK_CALL).install()->quick(); // Com_Quitf

    // Synchronize db image loading
    Utils::Hook(0x140117F41, DelayLoadImagesSync, HOOK_CALL).install()->quick();
    Utils::Hook(0x14011AE16, LoadTextureSync, HOOK_CALL).install()->quick();

    // Handle IWD freeing
    //
    // x64 has two copies of the loop that frees the search paths, one in
    // FS_Shutdown() and one inlined into FS_Restart() (on x86 it's only in
    // the former, which the latter calls). Both have to let the user map
    // know that its iwd is going away.
    //
    Utils::Hook(0x140276ABC, IwdFreeStub, HOOK_CALL).install()->quick(); // FS_Shutdown
    Utils::Hook(0x14027656C, IwdFreeStub, HOOK_CALL).install()->quick(); // FS_Restart

    // Fail on iwds that IW4 could not read in full (see
    // FS_IsShippedIWD_Hk()).
    //
    FS_IsShippedIWD_Original = Utils::Hook::Detour (0x140275AF0, 5, &FS_IsShippedIWD_Hk);

    // Keep the table of shipped iwds ourselves (see add_shipped_iwd()).
    //
    Utils::Hook (0x140273689, FileSystem_AddShippedIwdStub, HOOK_JUMP)
      .install ()->quick ();

    // Set the working dir based on info from the Xlabs launcher
    Utils::Hook(0x14028C750, Sys_DefaultInstallPath_Hk, HOOK_JUMP).install()->quick();

    // Make the exe run from a folder other than the game folder
    Utils::Hook(0x1402A2BDF, FS_FileOpenReadText_Hk, HOOK_CALL).install()->quick();

    FS_FOpenFileReadForThread_Original = Utils::Hook::Detour (0x140274100, 5, &FS_FOpenFileReadForThread_Hk);
    Utils::Hook (0x1402741B1, SEH_GetCurrentLanguage_Hk, HOOK_CALL).install ()->quick (); // FS_FOpenFileReadForThread: SEH_GetCurrentLanguage().
    Utils::Hook (0x14027448E, SEH_GetCurrentLanguage_Hk, HOOK_CALL).install ()->quick (); // FS_FOpenFileReadForThread: SEH_GetCurrentLanguage().

    Utils::Hook (0x140037AC3, Image_LoadError, HOOK_CALL).install ()->quick (); // Delayed image load: Com_Error().
    Utils::Hook (0x140037BC9, Image_LoadError, HOOK_CALL).install ()->quick (); // Load_Texture: Com_Error().

    // Bound server's iwd names copies in FS_CompareIwds() (see
    // FS_CompareIwds_strcpy_Hk()).
    //
    // Each inlined strcpy() is a loop that copies through the difference
    // between the two pointers, and our call goes in place of the
    // subtraction, with the source and destination already in the argument
    // registers. Nothing after the loops reads the volatile registers that
    // our call clobbers, except for the localized name copy, which then
    // stores the terminator through rax and cl. We do the cut ourselves, so
    // that store goes as well.
    //
    Utils::Hook (0x1401FCD52, FS_CompareIwds_strcpy_Hk, HOOK_CALL).install ()->quick (); // Lowercase name for '_svr_'.
    Utils::Hook::Nop (0x1401FCD57, 0x17);
    Utils::Hook (0x1401FCF13, FS_CompareIwds_Localized_Hk, HOOK_CALL).install ()->quick (); // Name up to 'localized_'.
    Utils::Hook::Nop (0x1401FCF18, 0x1A);
    Utils::Hook::Nop (0x1401FCF39, 4);
    Utils::Hook (0x1401FCF63, FS_CompareIwds_strcpy_Hk, HOOK_CALL).install ()->quick (); // Name past 'localized_'.
    Utils::Hook::Nop (0x1401FCF68, 0x16);
    Utils::Hook (0x1401FCDEE, FS_CompareIwds_I_strncpyz_Hk, HOOK_CALL).install ()->quick (); // Usermap directory.

    // Make the exe run from a folder other than the game folder
    //
    // x86 nops the call of FS_IsBasePathValid() and makes the jump on its
    // result unconditional. x64 inlines the check into FS_InitFilesystem(),
    // so we jump from where it starts to past the error it raises.
    //
    Utils::Hook(0x14027536C, 0x1402753B4, HOOK_JUMP).install()->quick(); // FS_IsBasePathValid
    // ^^ This check by the game above is super redundant, IW4x has other checks in place to make sure we
    // are running from a properly installed directory. This only breaks the containerized patch and we don't need it

    // Patch FS dvar values
    Utils::Hook(0x140276332, Sys_DefaultCDPath_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x14027647E, Sys_HomePath_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x14027635A, Sys_Cwd_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x140035C5F, Sys_Cwd_Hk, HOOK_CALL).install()->quick();

    // patch max file amount returned by Sys_ListFiles
    //
    // On x86 Sys_ListFilteredFiles() also checks the count on entry, which is
    // the fourth patch there. On x64 it's inlined into Sys_ListFiles() right
    // where the count starts at 0, and the check went with it. Note also that
    // the list holds 8-byte pointers on x64, hence the sizeof.
    //
    Utils::Hook::Set<std::uint32_t>(0x14028C95F + 1, static_cast<std::uint32_t>((NEW_MAX_FILES_LISTED + FILE_COUNT_MULTIPLIER) * sizeof(const char*)));
    Utils::Hook::Set<std::uint32_t>(0x14028CA40 + 3, NEW_MAX_FILES_LISTED);
    Utils::Hook::Set<std::uint32_t>(0x14028CCB7 + 3, NEW_MAX_FILES_LISTED);

    // Sys_ListFiles
    Utils::Hook(0x14028C99C, Hunk_UserCreate_Stub, HOOK_CALL).install()->quick();
    Utils::Hook(0x14028CBE5, Hunk_UserCreate_Stub, HOOK_CALL).install()->quick();

    // FS_ListFilteredFiles
    //
    // There are two count checks here on x64: the one in FS_AddFileToList()
    // and the one in the copy of it that x64 inlines into
    // FS_ListFilteredFiles().
    //
    Utils::Hook(0x140275592, Hunk_UserCreate_Stub, HOOK_CALL).install()->quick();
    Utils::Hook::Set<std::uint32_t>(0x140272DCA + 2, NEW_MAX_FILES_LISTED); // FS_AddFileToList
    Utils::Hook::Set<std::uint32_t>(0x140275810 + 3, NEW_MAX_FILES_LISTED);
    Utils::Hook::Set<std::uint32_t>(0x140275597 + 1, static_cast<std::uint32_t>((NEW_MAX_FILES_LISTED + FILE_COUNT_MULTIPLIER) * sizeof(const char*) + sizeof(const char*)));
  }

  FileSystem::~FileSystem()
  {
    assert(FileSystem::MemAllocator.empty());
  }
}

bool FileSystem_VidRestarted = false;

void FileSystem_RegisterFolders()
{
  Components::FileSystem::RegisterFolders();
}

void FileSystem_AddShippedIwd(const Game::iwd_t* iwd)
{
  Components::add_shipped_iwd(*iwd);
}
