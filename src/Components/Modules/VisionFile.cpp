#include "VisionFile.hpp"

#include "Compatibility/IW5/Saturation.hpp"

namespace Components
{
  std::vector<std::string> VisionFile::DvarExceptions =
  {
    "r_pretess",
  };

  std::unordered_map<std::string, std::string> VisionFile::VisionReplacements
  {
    {"511", "r_glow"},
    {"516", "r_glowRadius0"},
    {"512", "r_glowBloomCutoff"},
    {"513", "r_glowBloomDesaturation"},
    {"514", "r_glowBloomIntensity0"},
    {"520", "r_filmEnable"},
    {"522", "r_filmContrast"},
    {"521", "r_filmBrightness"},
    {"523", "r_filmDesaturation"},
    {"524", "r_filmDesaturationDark"},
    {"525", "r_filmInvert"},
    {"526", "r_filmLightTint"},
    {"527", "r_filmMediumTint"},
    {"528", "r_filmDarkTint"},
    {"529", "r_primaryLightUseTweaks"},
    {"530", "r_primaryLightTweakDiffuseStrength"},
    {"531", "r_primaryLightTweakSpecularStrength"},
  };

  bool VisionFile::ApplyExemptDvar(const char* dvarName, const char** buffer, const char* filename)
  {
    for (auto& exceptions : DvarExceptions)
    {
      if (!_stricmp(dvarName, exceptions.data()))
      {
        const auto* dvar = Game::Dvar_FindVar(dvarName);
        const auto* parsedValue = Game::Com_ParseOnLine(buffer);

        assert(dvar);
        assert(parsedValue);

        Game::Dvar_SetFromStringFromSource(dvar, parsedValue, Game::DVAR_SOURCE_INTERNAL);
        Logger::Print("Overriding '{}' from '{}'\n", dvar->name, filename);

        // Successfully found and tried to apply the string value to the dvar
        return true;
      }
    }

    return false;
  }

  bool VisionFile::LoadVisionSettingsFromBuffer(const char* buffer, const char* filename, Game::visionSetVars_t* settings)
  {
    assert(settings);

    bool wasRead[21]{};
    std::optional<float> heroSaturation;
    Game::Com_BeginParseSession(filename);

    while (true)
    {
      auto* token = Game::Com_Parse(&buffer);

      if (!*token)
      {
        break;
      }

      // IW5 has a separate saturation value for the hero lighting which
      // we cannot store in the IW4 vision settings (there is no
      // corresponding member in the structure). Our IW5 saturation
      // component maintains this value separately, so intercept it here
      // before the usual vision settings parsing machinery gets to it.
      //
      // @@ We should probably move this bit to the compatibility component.
      //
      if (!_stricmp(token, "r_filmHeroSaturation"))
      {
        heroSaturation = std::strtof(Game::Com_ParseOnLine(&buffer), nullptr);
        continue;
      }

      auto found = false;
      auto fieldNum = 0;

      const auto it = VisionReplacements.find(token);
      for (fieldNum = 0; fieldNum < 21; ++fieldNum)
      {
        if (!wasRead[fieldNum] && !_stricmp((it == VisionReplacements.end()) ? token : it->second.data(), Game::visionDefFields[fieldNum].name))
        {
          found = true;
          break;
        }
      }

      if (!found)
      {
        if (!ApplyExemptDvar(token, &buffer, filename))
        {
          Logger::Warning(Game::CON_CHANNEL_SYSTEM, "WARNING: unknown dvar '{}' in file '{}'\n", token, filename);
          Game::Com_SkipRestOfLine(&buffer);
        }
        continue;
      }

      token = Game::Com_ParseOnLine(&buffer);
      if (Game::ApplyTokenToField(fieldNum, token, settings))
      {
        wasRead[fieldNum] = true;
      }
      else
      {
        Logger::Warning(Game::CON_CHANNEL_SYSTEM, "WARNING: malformed dvar '{}' in file '{}'\n", token, filename);
        Game::Com_SkipRestOfLine(&buffer);
      }
    }

    Game::Com_EndParseSession();
    IW5::Saturation::Parse(*settings, heroSaturation);
    return true;
  }

  VisionFile::VisionFile()
  {
    // Note that the field's name pointer makes it 16 bytes on x64, where it's
    // 12 on x86.
    //
    AssertSize(Game::visField_t, 16);

    // Place hook in LoadVisionFile function
    //
    // Note that x64 inlines LoadVisionSettingsFromBuffer() into it, so we
    // jump over its parse.
    //
    Utils::Hook(0x1400BFD82, VisionFile_LoadVisionSettingsFromBuffer_Stub, HOOK_JUMP).install()->quick();
  }
}

bool VisionFile_LoadVisionSettingsFromBuffer(const char* buffer, const char* filename, Game::visionSetVars_t* settings)
{
  return Components::VisionFile::LoadVisionSettingsFromBuffer(buffer, filename, settings);
}
