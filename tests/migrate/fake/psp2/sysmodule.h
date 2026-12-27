#pragma once
#include "../vita.h"
enum SceSysmoduleInternalModuleId : uint32_t { SCE_SYSMODULE_INTERNAL_MUSIC_EXPORT = 0x8000001F };
extern "C" int sceSysmoduleLoadModuleInternal(SceSysmoduleInternalModuleId id);
extern "C" int sceSysmoduleUnloadModuleInternal(SceSysmoduleInternalModuleId id);
