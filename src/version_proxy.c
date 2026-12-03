#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "mew_overlay.h"

static HMODULE g_real_version = NULL;

static void ensure_real_version(void) {
    if (g_real_version) return;
    wchar_t sysdir[MAX_PATH];
    UINT n = GetSystemDirectoryW(sysdir, MAX_PATH - 20);
    if (n == 0 || n >= MAX_PATH - 20) return;
    lstrcatW(sysdir, L"\\version.dll");
    g_real_version = LoadLibraryW(sysdir);
}

#define VFWD(name) \
    typedef void* (WINAPI *fn_##name)(void*, void*, void*, void*, void*, void*, void*, void*); \
    static fn_##name p_##name = NULL; \
    __declspec(dllexport) void* WINAPI _fw_##name(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) { \
        ensure_real_version(); \
        if (!p_##name && g_real_version) p_##name = (fn_##name)(void*)GetProcAddress(g_real_version, #name); \
        if (!p_##name) return NULL; \
        return p_##name(a, b, c, d, e, f, g, h); \
    }

VFWD(GetFileVersionInfoA)
VFWD(GetFileVersionInfoByHandle)
VFWD(GetFileVersionInfoExA)
VFWD(GetFileVersionInfoExW)
VFWD(GetFileVersionInfoSizeA)
VFWD(GetFileVersionInfoSizeExA)
VFWD(GetFileVersionInfoSizeExW)
VFWD(GetFileVersionInfoSizeW)
VFWD(GetFileVersionInfoW)
VFWD(VerFindFileA)
VFWD(VerFindFileW)
VFWD(VerInstallFileA)
VFWD(VerInstallFileW)
VFWD(VerLanguageNameA)
VFWD(VerLanguageNameW)
VFWD(VerQueryValueA)
VFWD(VerQueryValueW)

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        ensure_real_version();
        mew_overlay_start();
    }
    return TRUE;
}
