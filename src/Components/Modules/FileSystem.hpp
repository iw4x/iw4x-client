#pragma once

extern "C"
{
  void FileSystem_StartupStub();
  void FileSystem_VidRestartedStub();

  // Call FileSystem_AddShippedIwd() with the iwd, which IW4 has in rsi, where
  // FS_AddIwdFilesForGameDirectory() would look it up in its shipped iwd
  // table. Then continue with the code that adds the iwd to the search path,
  // which reads no volatile register before writing it.
  //
  void FileSystem_AddShippedIwdStub();

  void FileSystem_RegisterFolders();
  void FileSystem_AddShippedIwd(const Game::iwd_t* iwd);

  // Whether CL_Vid_Restart_f() restarted the file system this time, which
  // the stub then decides on reloading the stats by (see
  // Components::FileSystem::CL_Vid_Restart_f_UpdateLanguageInfo_Hk()).
  //
  extern bool FileSystem_VidRestarted;
}

namespace Components
{
  class FileSystem : public Component
  {
  public:
    class AbstractFile
    {
    public:
      virtual ~AbstractFile() = default;

      [[nodiscard]] virtual bool exists() const noexcept = 0;
      [[nodiscard]] virtual std::string getName() const = 0;
      [[nodiscard]] virtual std::string& getBuffer() = 0;

      virtual explicit operator bool()
      {
        return this->exists();
      }
    };

    class File : public AbstractFile
    {
    public:
      File() = default;
      File(std::string file) : filePath{std::move(file)} { this->read(); }
      File(std::string file, Game::FsThread thread) : filePath{std::move(file)} { this->read(thread); }

      [[nodiscard]] bool exists() const noexcept override { return !this->buffer.empty(); }
      [[nodiscard]] std::string getName() const override { return this->filePath; }
      [[nodiscard]] std::string& getBuffer() override { return this->buffer; }

    private:
      std::string filePath;
      std::string buffer;

      void read(Game::FsThread thread = Game::FS_THREAD_MAIN);
    };

    class RawFile : public AbstractFile
    {
    public:
      RawFile() = default;
      RawFile(std::string file) : filePath(std::move(file)) { this->read(); }

      [[nodiscard]] bool exists() const noexcept override { return !this->buffer.empty(); }
      [[nodiscard]] std::string getName() const override { return this->filePath; }
      [[nodiscard]] std::string& getBuffer() override { return this->buffer; }

    private:
      std::string filePath;
      std::string buffer;

      void read();
    };

    class FileReader
    {
    public:
      FileReader() : handle(0), size(-1) {}
      FileReader(std::string file);
      ~FileReader();

      [[nodiscard]] bool exists() const noexcept;
      [[nodiscard]] std::string getName() const;
      [[nodiscard]] std::string getBuffer() const;
      [[nodiscard]] int getSize() const noexcept;
      bool read(void* buffer, std::size_t size) const noexcept;
      void seek(int offset, int origin) const;

    private:
      // Held for as long as the file is open through the database thread's
      // only file handle (see FSMutex).
      //
      std::unique_lock<std::recursive_mutex> lock;

      Game::fileHandle_t handle;
      int size;
      std::string name;
    };

    class FileWriter
    {
    public:
      FileWriter(std::string file, bool append = false) : handle(0), filePath(std::move(file)) { this->open(append); }
      ~FileWriter() { this->close(); }

      void write(const std::string& data) const;

    private:
      Game::fileHandle_t handle;
      std::string filePath;

      void open(bool append = false);
      void close();
    };

    FileSystem();
    ~FileSystem();

    static std::filesystem::path GetAppdataPath();
    static std::vector<std::string> GetFileList(const std::string& path, const std::string& extension,  Game::FsListBehavior_e behaviour =  Game::FsListBehavior_e::FS_LIST_PURE_ONLY);
    static std::vector<std::string> GetSysFileList(const std::string& path, const std::string& extension, bool folders = false);
    static bool _DeleteFile(const std::string& folder, const std::string& file);

    // Return true if this is one of the iwds that the game (including its
    // DLC) or IW4x ships, such as iw_00, iw_dlc5_01, localized_english_iw00,
    // or iw4x_00. The name is the file name without the extension (see
    // Game::iwd_t::iwdBasename), and its case doesn't matter.
    //
    static bool IsShippedIwd(std::string_view name);

    static void Com_StartupVariable(const char* match);

    /**
     * The game will check in FS_Startup if homepath != default(base) path
     * If they differ which will happen when IW4x is containerized it will register two brand new search paths:
     * one for the container and one where the game files are. Pretty cool!
    */
    static const char* Sys_DefaultInstallPath_Hk();
    static const char* Sys_DefaultCDPath_Hk();
    static const char* Sys_HomePath_Hk();
    static const char* Sys_Cwd_Hk();

    static bool FileWrapper_Rotate(const char* ospath);
    static bool FileRotate(const std::string& filename);

    // Held while IW4 reads images (see LoadTextureSync()) and while the
    // file system changes under it (see FsRestartSync()). Note that the
    // image reads go through the database thread's only file handle, so
    // whoever else reads through that handle has to hold this as well
    // (texture streaming does).
    //
    static std::recursive_mutex FSMutex;

  private:
    friend void (::FileSystem_RegisterFolders)();

    static std::mutex Mutex;
    static Utils::Memory::Allocator MemAllocator;

    static int ReadFile(const char* path, char** buffer);
    static char* AllocateFile(int size);
    static void FreeFile(void* buffer);

    static void RegisterFolder(const char* folder);

    static void RegisterFolders();
    static int Cmd_Exec_f_Stub(const char* s0, const char* s1);

    static void FS_InitFilesystem_SEH_InitLanguage_Hk();
    static void Com_Init_Live_Init_Hk();
    static void Com_Init_SND_InitDriver_Hk();
    static void FsStartupSync(const char* a1);
    static void FsRestartSync(int localClientNum, int checksumFeed);
    static bool FS_ConditionalRestart(int localClientNum, int checksumFeed);
    static void CL_Vid_Restart_f_UpdateLanguageInfo_Hk();
    static void FsShutdownSync();
    static void DelayLoadImagesSync();
    static int LoadTextureSync(Game::GfxImageLoadDef** loadDef, Game::GfxImage* image);

    static void IwdFreeStub(Game::iwd_t* iwd);

    static Game::iwd_t* (*FS_IsShippedIWD_Original) (const char* path, const char* name);

    // Load an iwd and fail if IW4 could not read all its entries.
    //
    // IW4 takes the number of files from zip's end record and then reads
    // their entries one by one. If it cannot read one (most likely because
    // the iwd is damaged), then it stops there but still returns the iwd with
    // the original count. The names of remaining files are left NULL, and
    // IW4 crashes once it lists files, which can be long after the load.
    //
    // We could return NULL instead, in which case IW4 skips the iwd. But then
    // its files would be missing with nothing to tell the player why, so
    // let's fail and name the iwd.
    //
    static Game::iwd_t* FS_IsShippedIWD_Hk (const char* path, const char* name);

    static FILE* FS_FileOpenReadText_Hk(const char* file);

    static int (*FS_FOpenFileReadForThread_Original) (const char* filename, Game::fileHandle_t* file, int thread);

    static int FS_FOpenFileReadForThread_Hk (const char* filename, Game::fileHandle_t* file, int thread);
    static int SEH_GetCurrentLanguage_Hk ();
    static void Image_LoadError (Game::errorParm_t error, const char* fmt, const char* name);

    // Copy server's referenced iwd names in FS_CompareIwds() without
    // overrunning its buffers.
    //
    // The names come from the server and IW4 never checks their length, yet
    // it copies each one whole into a MAX_QPATH buffer on the stack (with
    // strcpy() that x64 inlines). So a name of 64 characters and up, which
    // a mod's iwd under usermaps/ can easily have, overwrites the stack. The
    // client then crashes while it connects. The same goes for the usermap's
    // directory, which IW4 copies with I_strncpyz() into a MAX_OSPATH buffer
    // but with the name length as the buffer size.
    //
    // So we copy them the same way but truncate to the buffer size. Note
    // that IW4 only uses these copies to recognize the iwds that it ships (by
    // name parts like '_svr_' and 'localized_'), while the search for the iwd
    // and the list of missing ones use the server's name as is. Shipped names
    // are all well within MAX_QPATH, so the truncation should change nothing
    // beyond the crash.
    //
    // Note that the arguments follow the registers that IW4 has them in at
    // the copies, which is why the order differs between the hooks.
    //
    static void FS_CompareIwds_strcpy_Hk (const char* name, char* dest);
    static void FS_CompareIwds_Localized_Hk (void*, const char* name, char* dest);
    static void FS_CompareIwds_I_strncpyz_Hk (char* dest, const char* name, int size);
  };
}
