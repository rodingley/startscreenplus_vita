// The few of the Vita's calls migrate.cpp, home_picture_file.cpp, settings.cpp,
// m4a.cpp and music_import.cpp make, for their tests: the files are in memory
// (test_power_cut.cpp, tests/home_picture/test_home_file.cpp, tests/settings/test_follow.cpp,
// tests/music_import/test_music_import.cpp), and the power can go, or another
// program come between, at any of them.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

typedef int SceUID;
typedef int SceInt32;
typedef unsigned SceSize;
typedef long long SceInt64;
typedef long long SceOff;
struct SceDateTime {
    unsigned short year, month, day, hour, minute, second;
    unsigned microsecond;
};
struct SceIoStat {
    int st_mode;
    SceOff st_size;
    SceDateTime st_mtime;
};
struct SceIoDirent {
    SceIoStat d_stat;
    char d_name[256];
};
struct SceKernelModuleInfo {
    SceSize size;
    char path[256];
};
struct tai_module_info_t {
    size_t size;
    SceUID modid;
};
#define SCE_S_ISDIR(m) ((m) == 1)
enum { SCE_O_RDONLY = 1, SCE_O_WRONLY = 2, SCE_O_RDWR = 3, SCE_O_CREAT = 0x200, SCE_O_TRUNC = 0x400, SCE_O_EXCL = 0x800, SCE_SEEK_SET = 0, SCE_SEEK_END = 2 };

SceUID sceIoOpen(const char* path, int flags, int mode);
int sceIoRead(SceUID fd, void* p, SceSize n);
int sceIoWrite(SceUID fd, const void* p, SceSize n);
SceOff sceIoLseek(SceUID fd, SceOff at, int from);
int sceIoPread(SceUID fd, void* p, SceSize n, SceOff at);
int sceIoPwrite(SceUID fd, const void* p, SceSize n, SceOff at);
int sceIoClose(SceUID fd);
int sceIoSyncByFd(SceUID fd, int flag);
int sceIoMkdir(const char* path, int mode);
int sceIoRemove(const char* path);
int sceIoRename(const char* from, const char* to);
int sceIoGetstat(const char* path, SceIoStat* st);
SceUID sceIoDopen(const char* path);
int sceIoDread(SceUID d, SceIoDirent* e);
int sceIoDclose(SceUID d);
int sceKernelGetModuleIdByAddr(void* p);
int sceKernelGetModuleInfo(SceUID id, SceKernelModuleInfo* mi);
inline int taiGetModuleInfo(const char*, tai_module_info_t*) { return -1; }
int taiGetModuleExportFunc(const char* module, uint32_t lib, uint32_t nid, uintptr_t* fn);
int sceAppMgrGetRunningAppIdListForShell(SceInt32* ids, int n);
SceUID sceAppMgrGetProcessIdByAppIdForShell(SceInt32 id);
int sceAppMgrGetNameById(SceUID pid, char* name);
int sceAppMgrGetDevInfo(const char* dev, uint64_t* size, uint64_t* left);
enum { SCE_APPMGR_APP_PARAM_CATEGORY = 8 };
int sceAppMgrAppParamGetString(int pid, int param, char* s, SceSize n);
int scePowerIsLowBattery();
int scePowerIsPowerOnline();
inline SceInt64 sceKernelGetProcessTimeWide() { return 0; }
inline int sceKernelDelayThread(SceUID) { return 0; }
inline SceUID sceKernelCreateSema(const char*, int, int, int, void*) { return -1; }
inline int sceKernelSignalSema(SceUID, int) { return 0; }
inline int sceKernelWaitSema(SceUID, int, void*) { return 0; }
inline SceUID sceKernelCreateThread(const char*, int (*)(SceSize, void*), int, int, int, int, void*) { return -1; }
inline int sceKernelStartThread(SceUID, SceSize, void*) { return 0; }
inline int sceKernelDeleteThread(SceUID) { return 0; }
inline int sceKernelExitDeleteThread(int) { return 0; }
#define sceClibMemset memset
#define sceClibMemcpy memcpy
#define sceClibMemmove memmove
#define sceClibMemcmp memcmp
int sceRegMgrGetKeyInt(const char* where, const char* name, int* value);
int sceRegMgrGetKeyStr(const char* where, const char* name, char* value, SceSize size);
#define sceClibStrcmp strcmp
#define sceClibStrncmp strncmp
#define sceClibStrnlen strnlen
inline int sceClibSnprintf(char* out, size_t cap, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return n;
}
