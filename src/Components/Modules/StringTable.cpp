#include "StringTable.hpp"
#include "AssetHandler.hpp"
#include "Events.hpp"
#include "FastFiles.hpp"

namespace Components
{
  std::unordered_map<std::string, Game::StringTable*> StringTable::StringTableMap;
  std::unordered_set<std::string> StringTable::ModTables;
  std::string StringTable::ModFsGame;
  std::mutex StringTable::ModTablesMutex;

  std::mutex StringTable::FactionMutex;
  std::vector<const Game::StringTable*> StringTable::FactionSources;
  Game::StringTable* StringTable::FactionTable = nullptr;

  Game::StringTable* StringTable::LoadObject(std::string filename)
  {
    Utils::Memory::Allocator* allocator = Utils::Memory::GetAllocator();

    filename = Utils::String::ToLower(filename);

    Game::StringTable* table = nullptr;
    FileSystem::File rawTable(filename);

    if (rawTable.exists())
    {
      Utils::CSV parsedTable(rawTable.getBuffer(), false, false);

      table = allocator->allocate<Game::StringTable>();

      if (table)
      {
        table->name = allocator->duplicateString(filename);
        table->columnCount = static_cast<int>(parsedTable.getColumns());
        table->rowCount = static_cast<int>(parsedTable.getRows());

        table->values = allocator->allocateArray<Game::StringTableCell>(table->columnCount * table->rowCount);

        if (!table->values)
        {
          return nullptr;
        }

        for (int i = 0; i < table->rowCount; ++i)
        {
          for (int j = 0; j < table->columnCount; ++j)
          {
            std::string value = parsedTable.getElementAt(i, j);

            Game::StringTableCell* cell = &table->values[i * table->columnCount + j];
            cell->hash = Game::StringTable_HashString(value.data());
            cell->string = allocator->duplicateString(value);
            //if (!cell->string) cell->string = ""; // We have to assume it allocated successfully
          }
        }

        StringTableMap[filename] = table;
      }
    }
    else
    {
      StringTableMap[filename] = nullptr;
    }

    return table;
  }

  Game::StringTable* StringTable::FindFactionTable(const char* filename)
  {
    std::vector<const Game::StringTable*> tables;

    Game::Sys_LockRead(Game::db_hashCritSect);

    for (auto* entry = Game::DB_FindXAssetEntry(Game::ASSET_TYPE_STRINGTABLE, filename); entry;
      entry = entry->nextOverride ? &Game::g_assetEntryPool[entry->nextOverride] : nullptr)
    {
      if (entry->asset.header.stringTable)
        tables.push_back(entry->asset.header.stringTable);
    }

    Game::Sys_UnlockRead(Game::db_hashCritSect);

    if (tables.size() < 2)
      return nullptr;

    std::scoped_lock lock(FactionMutex);

    if (FactionTable && tables == FactionSources)
      return FactionTable;

    const auto* first = tables.back();
    std::vector<const Game::StringTableCell*> rows;

    for (auto i = tables.rbegin(); i != tables.rend(); ++i)
    {
      const auto* table = *i;

      if (table->columnCount != first->columnCount)
      {
        Logger::PrintError(Game::CON_CHANNEL_ERROR, "Ignoring a {} with {} columns instead of {}\n", filename, table->columnCount, first->columnCount);
        continue;
      }

      for (int r = 0; r < table->rowCount; ++r)
      {
        const auto* row = &table->values[r * table->columnCount];
        const std::string_view name = row->string ? row->string : "";

        const auto j = std::ranges::find_if(rows, [name](const Game::StringTableCell* x)
        {
          return std::string_view(x->string ? x->string : "") == name;
        });

        if (j != rows.end())
          *j = row;
        else
          rows.push_back(row);
      }
    }

    auto* allocator = Utils::Memory::GetAllocator();
    auto* table = allocator->allocate<Game::StringTable>();

    table->name = first->name;
    table->columnCount = first->columnCount;
    table->rowCount = static_cast<int>(rows.size());
    table->values = allocator->allocateArray<Game::StringTableCell>(rows.size() * table->columnCount);

    for (std::size_t r = 0; r < rows.size(); ++r)
    {
      std::ranges::copy_n(rows[r], table->columnCount, &table->values[r * table->columnCount]);
    }

    if (FactionTable)
    {
      allocator->free(FactionTable->values);
      allocator->free(FactionTable);
    }

    FactionTable = table;
    FactionSources = std::move(tables);

    return FactionTable;
  }

  void StringTable::ForgetFactionTable()
  {
    std::scoped_lock lock(FactionMutex);

    if (FactionTable)
    {
      auto* allocator = Utils::Memory::GetAllocator();

      allocator->free(FactionTable->values);
      allocator->free(FactionTable);
    }

    FactionTable = nullptr;
    FactionSources.clear();
  }

  StringTable::StringTable()
  {
    // The game registers stringtable_debug in UI_Init(). Starting with +map
    // makes CL_GetRankForXP() search the rank table before that, and
    // StringTable_GetColumnValueForRow() reads this dvar unchecked on every
    // empty cell it hits. So we register it here, with the same arguments,
    // and UI_Init() picks up the existing one.
    //
    Events::OnDvarInit([]
    {
      *Game::stringtable_debug = Game::Dvar_RegisterInt("stringtable_debug", 0, 0, 2, Game::DVAR_NONE, "spam debug info for stringtable lookups");
    });

    AssetHandler::OnFind(Game::XAssetType::ASSET_TYPE_STRINGTABLE, [](Game::XAssetType, const std::string& _filename)
    {
      Game::XAssetHeader header = { nullptr };

      std::string filename = Utils::String::ToLower(_filename);

      if (auto* table = filename == "mp/factiontable.csv" ? FindFactionTable(filename.data()) : nullptr)
      {
        header.stringTable = table;
        return header;
      }

      std::scoped_lock lock(ModTablesMutex);
      if (ModTables.contains(filename) && ModFsGame == (*Game::fs_gameDirVar)->current.string)
      {
        return header;
      }

      if (StringTableMap.contains(filename))
      {
        header.stringTable = StringTableMap[filename];
      }
      else
      {
        header.stringTable = LoadObject(filename);
      }

      return header;
    });

    Events::OnZoneUnload([] (unsigned int)
    {
      ForgetFactionTable();
    });

    AssetHandler::OnLoad([](Game::XAssetType type, Game::XAssetHeader /*asset*/, const std::string& name, bool* /*restrict*/)
    {
      if (type == Game::XAssetType::ASSET_TYPE_STRINGTABLE && FastFiles::Current() == "mod")
      {
        std::scoped_lock lock(ModTablesMutex);
        if (ModFsGame != (*Game::fs_gameDirVar)->current.string)
        {
          ModTables.clear();
          ModFsGame = (*Game::fs_gameDirVar)->current.string;
        }

        ModTables.insert(Utils::String::ToLower(name));
      }
    });
  }
}
