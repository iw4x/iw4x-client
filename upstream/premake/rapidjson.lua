-- RapidJSON.
--
-- Note that each consumer decides whether to enable the std::string
-- support (RAPIDJSON_HAS_STDSTRING).
--
local targets = ...

targets:binless_library ("rapidjson",
{
  directory = "rapidjson",

  export =
  {
    includedirs = {"include"}
  }
})
