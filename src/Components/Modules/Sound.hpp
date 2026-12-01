#pragma once

extern "C"
{
  void Sound_ParseStreamHeaderStub ();

  bool Sound_ParseStreamHeader (void* header, const std::uint8_t* data, std::uint32_t size, const std::uint8_t* stream);
}

namespace Components
{
  class Sound : public Component
  {
  public:
    Sound();

    // Clear the stream cache. Should be called after the file system restart
    // since the same sound name may now refer to a different file.
    //
    static void
    ClearStreamCache ();
  };
}
