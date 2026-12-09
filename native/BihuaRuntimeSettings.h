#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <BihuaPhysicalKey.h>
#include <WeaselUI.h>

#pragma pack(push,1)
struct BihuaSettingsRequest {
  uint32_t magic=0x42535231,version=1;
  uint64_t revision=0;
  wchar_t stage[768]{};
  char source_hash[65]{},compiled_hash[65]{};
};
#pragma pack(pop)
static_assert(sizeof(BihuaSettingsRequest)==1682,"Settings ABI must match Python in both bitnesses");

struct BihuaPreparedSettings {
  uint64_t revision=0,prepared_at=0;
  DWORD owner=0;
  std::filesystem::path stage;
  std::string source_hash,compiled_hash,projection;
  BihuaPhysicalBindings keys;
  weasel::UIStyle style;
  bool keypad_center_start=false;
  bool mouse=false,info=true,arrows=true,copy=true,selection=false;
};
