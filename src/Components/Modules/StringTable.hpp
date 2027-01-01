#pragma once

namespace Components
{
  class StringTable : public Component
  {
  public:
    StringTable();

  private:
    static std::unordered_map<std::string, Game::StringTable*> StringTableMap;
    static std::unordered_set<std::string> ModTables;
    static std::string ModFsGame;
    static std::mutex ModTablesMutex;

    static std::mutex FactionMutex;
    static std::vector<const Game::StringTable*> FactionSources;
    static Game::StringTable* FactionTable;

    static Game::StringTable* LoadObject(std::string filename);
    static Game::StringTable* FindFactionTable(const char* filename);
    static void ForgetFactionTable();
  };
}
