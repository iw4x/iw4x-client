#include <Utils/InfoString.hpp>

#include "Loader.hpp"

#include "Modules/Auth.hpp"
#include "Modules/Exception.hpp"
#include "Modules/IPCPipe.hpp"
#include "Modules/Network.hpp"
#include "Modules/Compatibility.hpp"
#include "Modules/Logger.hpp"
#include "Modules/Sentry.hpp"
#include "Modules/UIScript.hpp"
#include "Modules/ConfigStrings.hpp"
#include "Modules/Arena.hpp"
#include "Modules/AssetHandler.hpp"
#include "Modules/Bans.hpp"
#include "Modules/Bindings.hpp"
#include "Modules/Buttons.hpp"
#include "Modules/Bots.hpp"
#include "Modules/Branding.hpp"
#include "Modules/Bullet.hpp"
#include "Modules/CardTitles.hpp"
#include "Modules/Ceg.hpp"
#include "Modules/Changelog.hpp"
#include "Modules/Chat.hpp"
#include "Modules/ClanTags.hpp"
#include "Modules/ClientCommand.hpp"
#include "Modules/ConnectProtocol.hpp"
#include "Modules/Console.hpp"
#include "Modules/Controller.hpp"
#include "Modules/D3D9Ex.hpp"
#include "Modules/Debug.hpp"
#include "Modules/Dedicated.hpp"
#include "Modules/Discord.hpp"
#include "Modules/Discovery.hpp"
#include "Modules/Download.hpp"
#include "Modules/Compatibility/IW3/DroppedAmmo.hpp"
#include "Modules/Compatibility/IW3/Sound.hpp"
#include "Modules/Compatibility/IW3/Weapon.hpp"
#include "Modules/Elevators.hpp"
#include "Modules/Events.hpp"
#include "Modules/FastFiles.hpp"
#include "Modules/Fonts.hpp"
#include "Modules/ForceUAV.hpp"
#include "Modules/Friends.hpp"
#include "Modules/Gamma.hpp"
#include "Modules/HudElemStrings.hpp"
#include "Modules/Huffman.hpp"
#include "Modules/Lean.hpp"
#include "Modules/Localization.hpp"
#include "Modules/MapDump.hpp"
#include "Modules/MapRotation.hpp"
#include "Modules/Maps.hpp"
#include "Modules/Materials.hpp"
#include "Modules/Missile.hpp"
#include "Modules/ModList.hpp"
#include "Modules/ModelCache.hpp"
#include "Modules/NetworkDebug.hpp"
#include "Modules/News.hpp"
#include "Modules/Node.hpp"
#include "Modules/Operator.hpp"
#include "Modules/Party.hpp"
#include "Modules/PlayerCommands.hpp"
#include "Modules/PlayerMovement.hpp"
#include "Modules/PlayerName.hpp"
#include "Modules/Playlist.hpp"
#include "Modules/PortMapping.hpp"
#include "Modules/Profiler.hpp"
#include "Modules/QuickPatch.hpp"
#include "Modules/RawFiles.hpp"
#include "Modules/RawMouse.hpp"
#include "Modules/RCon.hpp"
#include "Modules/RemoteControl.hpp"
#include "Modules/Rumble.hpp"
#include "Modules/Security.hpp"
#include "Modules/ServerCommands.hpp"
#include "Modules/ServerDemo.hpp"
#include "Modules/ServerInfo.hpp"
#include "Modules/ServerList.hpp"
#include "Modules/Session.hpp"
#include "Modules/Compatibility/IW3/SkinTechnique.hpp"
#include "Modules/Compatibility/Common/World.hpp"
#include "Modules/Compatibility/IW3/World.hpp"
#include "Modules/Compatibility/IW3/MaterialSort.hpp"
#include "Modules/Compatibility/IW5/Saturation.hpp"
#include "Modules/Compatibility/IW5/DynamicSpecular.hpp"
#include "Modules/Compatibility/IW5/Thermal.hpp"
#include "Modules/Compatibility/IW5/World.hpp"
#include "Modules/Compatibility/IW3/Script.hpp"
#include "Modules/SlowMotion.hpp"
#include "Modules/StartupMessages.hpp"
#include "Modules/Stats.hpp"
#include "Modules/Streaming.hpp"
#include "Modules/StringTable.hpp"
#include "Modules/StructuredData.hpp"
#include "Modules/TextRenderer.hpp"
#include "Modules/Theatre.hpp"
#include "Modules/Threading.hpp"
#include "Modules/Toast.hpp"
#include "Modules/UIFeeder.hpp"
#include "Modules/Upscale.hpp"
#include "Modules/Updater.hpp"
#include "Modules/VisionFile.hpp"
#include "Modules/Voice.hpp"
#include "Modules/Vote.hpp"
#include "Modules/Weapon.hpp"
#include "Modules/Window.hpp"
#include "Modules/Renderer.hpp"
#include "Modules/Sound.hpp"

namespace Components
{
  bool Loader::Pregame = true;
  std::vector<Component*> Loader::Components;

  bool Loader::IsPregame()
  {
    return Pregame;
  }

  void Loader::Initialize()
  {
    Pregame = true;
    Utils::Memory::GetAllocator()->clear();

    // Before anything else.
    //
    Register(new ZoneConvert());

    // High priority
    //
    Register(new Singleton());

    // Note that Dvar has to come before any component that registers a dvar
    // (Auth does), so that the dvar keeps its description (see
    // Dvar::Dvar()).
    //
    Register(new Dvar());
    Register(new Auth());
    Register(new Command());
    Register(new Exception());
    Register(new IPCPipe());
    Register(new Network());
    Register(new Compatibility());
    Register(new Logger());
    Register(new Sentry());
    Register(new UIScript());
    Register(new ConfigStrings());
    Register(new arena());
    Register(new AssetHandler());
    Register(new Bans());
    Register(new Bindings());
    Register(new Buttons());
    Register(new Bots());
    Register(new Branding());
    Register(new Bullet());
    Register(new CardTitles());
    Register(new Ceg());
    Register(new Changelog());
    Register(new Chat());
    Register(new ClanTags());
    Register(new ClientCommand());
    Register(new ConnectProtocol());
    Register(new Console());
    Register(new Controller());
    Register(new D3D9Ex());
    Register(new Debug());
    Register(new Dedicated());
    Register(new Discord());
    Register(new Discovery());
    Register(new Download());
    Register(new IW3::Weapon());
    Register(new IW3::DroppedAmmo());
    Register(new IW3::Sound());
    Register(new Elevators());
    Register(new Events());
    Register(new FastFiles());
    Register(new FileSystem());
    Register(new Fonts());
    Register(new ForceUAV());
    Register(new Friends());
    Register(new Gamma());
    Register(new Rumble());
    Register(new hud_elem_strings());
    Register(new Huffman());
    Register(new Lean());
    Register(new Localization());
    Register(new MapDump());
    Register(new MapRotation());
    Register(new Maps());
    Register(new Materials());
    Register(new Menus());
    Register(new Missile());
    Register(new ModList());
    Register(new ModelCache());
    Register(new NetworkDebug());
    Register(new News());
    Register(new Node());
    Register(new Operator());
    Register(new Party());
    Register(new player_commands());
    Register(new PlayerMovement());
    Register(new PlayerName());
    Register(new Playlist());
    Register(new PortMapping());
    Register(new Profiler());
    Register(new QuickPatch());
    Register(new RawFiles());
    Register(new RawMouse());
    Register(new RCon());
    Register(new RemoteControl());
    Register(new Renderer());
    Register(new Scheduler());
    Register(new Security());
    Register(new ServerCommands());
    Register(new ServerDemo());
    Register(new ServerInfo());
    Register(new ServerList());
    Register(new Session());
    Register(new IW3::SkinTechnique());
    Register(new Common::World());
    Register(new IW3::World());
    Register(new IW3::MaterialSort());
    Register(new IW5::Saturation());
    Register(new IW5::DynamicSpecular());
    Register(new IW5::Thermal());
    Register(new IW5::World());
    Register(new IW3::Script());
    Register(new SlowMotion());
    Register(new Sound());
    Register(new StartupMessages());
    Register(new Stats());
    Register(new streaming());
    Register(new StringTable());
    Register(new StructuredData());
    Register(new TextRenderer());
    Register(new Theatre());
    Register(new Threading());
    Register(new Toast());
    Register(new UIFeeder());
    Register(new Upscale());
    Register(new Updater());
    Register(new VisionFile());
    Register(new Voice());
    Register(new Vote());
    Register(new Weapon());
    Register(new Window());

    Register(new GSC::GSC());
    Register(new ViewModelFxSetup::Setup());

    Pregame = false;
  }

  void Loader::Register(Component* component)
  {
    if (component)
    {
#if defined(DEBUG)
      Logger::Print("Component registered: {}\n", component->getName());
#endif
      Components.push_back(component);
    }
  }
}
