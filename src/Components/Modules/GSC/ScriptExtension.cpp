#include <Components/Modules/Debug.hpp>
#include <Components/Modules/Events.hpp>

#include "ScriptExtension.hpp"
#include "Script.hpp"

extern "C"
{
  const char* ScriptExtension_ReplacedPos = nullptr;
}

namespace Components::GSC
{
  std::unordered_map<const char*, const char*> ScriptExtension::ReplacedFunctions;

  const char* ScriptExtension::GetCodePosForParam(int index)
  {
    if (static_cast<unsigned int>(index) >= Game::scrVmPub->outparamcount)
    {
      Game::Scr_ParamError(static_cast<unsigned int>(index), "GetCodePosForParam: Index is out of range!");
      return "";
    }

    const auto* value = &Game::scrVmPub->top[-index];

    if (value->type != Game::VAR_FUNCTION)
    {
      Game::Scr_ParamError(static_cast<unsigned int>(index), "GetCodePosForParam: Expects a function as parameter!");
      return "";
    }

    return value->u.codePosValue;
  }

  void ScriptExtension::GetReplacedPos(const char* pos)
  {
    if (!pos)
    {
      // This seems to happen often and there should not be pointers to NULL in our map
      return;
    }

    if (const auto itr = ReplacedFunctions.find(pos); itr != ReplacedFunctions.end())
    {
      ScriptExtension_ReplacedPos = itr->second;
    }
  }

  void ScriptExtension::SetReplacedPos(const char* what, const char* with)
  {
    if (!*what || !*with)
    {
      Logger::Warning(Game::CON_CHANNEL_SCRIPT, "Invalid parameters passed to ReplacedFunctions\n");
      return;
    }

    if (ReplacedFunctions.contains(what))
    {
      Logger::Warning(Game::CON_CHANNEL_SCRIPT, "ReplacedFunctions already contains codePosValue for a function\n");
    }

    ReplacedFunctions[what] = with;
  }

  void ScriptExtension::AddFunctions()
  {
    Script::AddFunction("IsArray", [] // gsc: IsArray(<object>)
    {
      auto type = Game::Scr_GetType(0);

      bool result;
      if (type == Game::VAR_POINTER)
      {
        type = Game::Scr_GetPointerType(0);
        assert(type >= Game::FIRST_OBJECT);
        result = (type == Game::VAR_ARRAY);
      }
      else
      {
        assert(type < Game::FIRST_OBJECT);
        result = false;
      }

      Game::Scr_AddBool(result);
    });

    Script::AddFunction("ReplaceFunc", [] // gsc: ReplaceFunc(<function>, <function>)
    {
      if (Game::Scr_GetNumParam() != 2)
      {
        Game::Scr_Error("ReplaceFunc: Needs two parameters!");
        return;
      }

      const auto what = GetCodePosForParam(0);
      const auto with = GetCodePosForParam(1);

      SetReplacedPos(what, with);
    });

    Script::AddFunction("GetSystemMilliseconds", [] // gsc: GetSystemMilliseconds()
    {
      SYSTEMTIME time;
      GetSystemTime(&time);

      Game::Scr_AddInt(time.wMilliseconds);
    });

    Script::AddFunction("Exec", [] // gsc: Exec(<string>)
    {
      const auto* str = Game::Scr_GetString(0);
      if (!str)
      {
        Game::Scr_ParamError(0, "Exec: Illegal parameter!");
        return;
      }

      Command::Execute(str, false);
    });

    // Allow printing to the console even when developer is 0
    Script::AddFunction("PrintConsole", [] // gsc: PrintConsole(<string>)
    {
      for (unsigned int i = 0; i < Game::Scr_GetNumParam(); ++i)
      {
        const auto* str = Game::Scr_GetString(i);
        if (!str)
        {
          Game::Scr_ParamError(i, "PrintConsole: Illegal parameter!");
          return;
        }

        Logger::Print(Game::level->scriptPrintChannel, "{}", str);
      }
    });

  }

  void ScriptExtension::AddDebugFunctions()
  {
    // x64 has both of these compiled out (they point at an empty stub),
    // so we put them back as x86 has them, together with the pipeline
    // that draws what they queue (see Debug). Note that, like x86, we
    // read the parameters from the last one and that print3d() takes
    // numbers and vectors as well as strings since Scr_GetString()
    // converts them (Bot Warfare passes waypoint numbers, for example).
    //
    Script::AddFunction("print3d", [] // gsc: print3d(<origin>, <text>, [color], [alpha], [scale], [duration])
    {
      float origin[3];
      float color[4] {1.0f, 1.0f, 1.0f, 1.0f};
      float scale (1.0f);
      int duration (1);

      const auto n (Game::Scr_GetNumParam());
      if (n < 2 || n > 6)
      {
        Game::Scr_Error("illegal call to print3d()");
        return;
      }

      if (n > 5)
        duration = Game::Scr_GetInt(5);
      if (n > 4)
        scale = Game::Scr_GetFloat(4);
      if (n > 3)
        color[3] = Game::Scr_GetFloat(3);
      if (n > 2)
        Game::Scr_GetVector(2, color);

      const char* text (Game::Scr_GetString(1));
      Game::Scr_GetVector(0, origin);

      Debug::G_AddDebugString(origin, color, scale, text, duration);
    }, true, true);

    Script::AddFunction("line", [] // gsc: line(<start>, <end>, [color], [alpha], [depthTest], [duration])
    {
      float start[3];
      float end[3];
      float color[4] {1.0f, 1.0f, 1.0f, 1.0f};
      int depthTest (0);
      int duration (0);

      const auto n (Game::Scr_GetNumParam());
      if (n < 2 || n > 6)
      {
        Game::Scr_Error("illegal call to line()");
        return;
      }

      if (n > 5)
        duration = Game::Scr_GetInt(5);
      if (n > 4)
        depthTest = Game::Scr_GetInt(4);
      if (n > 3)
        color[3] = Game::Scr_GetFloat(3);
      if (n > 2)
        Game::Scr_GetVector(2, color);

      Game::Scr_GetVector(1, end);
      Game::Scr_GetVector(0, start);

      Debug::G_DebugLine(start, end, color, depthTest != 0, duration);
    }, true, true);
  }

  ScriptExtension::ScriptExtension()
  {
    AddFunctions();
    AddDebugFunctions();

    // Note that on x64 the code position is in rcx at this point, and we
    // replace the fetch of the opcode and of the next position, which the
    // stub then redoes.
    //
    Utils::Hook(0x140229FAB, ScriptExtension_VMExecuteInternalStub, HOOK_JUMP).install()->quick();

    Events::OnVMShutdown([]
    {
      ReplacedFunctions.clear();
    });
  }
}

void ScriptExtension_GetReplacedPos(const char* pos)
{
  Components::GSC::ScriptExtension::GetReplacedPos(pos);
}
