#ifndef NEORU_FULLSCREEN_GUARD_H
#define NEORU_FULLSCREEN_GUARD_H

/*
 * neoru_fullscreen_guard.h - Reusable C99/C++17 header for switching games out of
 * Exclusive Fullscreen into Borderless Window before displaying WS_EX_LAYERED /
 * UpdateLayeredWindow native overlays.
 *
 * Zero external library dependencies (Win32 user32 only, standard MinGW-w64 compatible).
 *
 * Supported paths:
 * 1. Unity IL2CPP / Mono (game-thread callback): NeoruFsEnsureBorderlessUnity
 *    Queries Screen.fullScreenMode (0 = ExclusiveFullScreen) and switches to
 *    FullScreenMode.FullScreenWindow (1) via Screen.SetResolution(w, h, 1) or
 *    Screen.set_fullScreenMode(1).
 * 2. Native / DX11 / DX12 / KEX / Unreal Engine 5: NeoruFsEnsureBorderlessWin32
 *    Detects exclusive display mode changes or exclusive fullscreen window flags,
 *    optionally invokes a DXGI SetFullscreenState(FALSE, NULL) callback, restores
 *    the desktop display mode if changed, and converts the game window to a borderless
 *    monitor-sized popup so WS_EX_LAYERED overlays stay visible on top.
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NeoruFsSwitchResult {
    NEORU_FS_FAILED = -1,
    NEORU_FS_NOOP = 0,
    NEORU_FS_SWITCHED_UNITY = 1,
    NEORU_FS_SWITCHED_DXGI = 2,
    NEORU_FS_SWITCHED_WIN32 = 3
} NeoruFsSwitchResult;

typedef struct NeoruFullscreenGuard {
    int32_t lastMode;      /* -1 unknown, 0 exclusive, 1 borderless, 2 maximized, 3 windowed */
    int32_t autoSwitched;  /* 1 after an automatic switch succeeded */
    volatile LONG resyncTicks; /* overlay geometry resync countdown after mode change */
    int32_t lastWidth;
    int32_t lastHeight;
} NeoruFullscreenGuard;

typedef int (*NeoruUnityGetIntFn)(void *userCtx, int32_t *outValue);
typedef int (*NeoruUnitySetResFn)(void *userCtx, int32_t width, int32_t height, int32_t fullScreenMode);
typedef int (*NeoruUnitySetModeFn)(void *userCtx, int32_t fullScreenMode);
typedef int (*NeoruDxgiExitFullscreenFn)(void *userCtx);

static inline void NeoruFsGuardInit(NeoruFullscreenGuard *guard) {
    if (!guard) return;
    guard->lastMode = -1;
    guard->autoSwitched = 0;
    guard->resyncTicks = 0;
    guard->lastWidth = 0;
    guard->lastHeight = 0;
}

static inline int NeoruFsConsumeResyncTick(NeoruFullscreenGuard *guard) {
    LONG cur;
    if (!guard) return 0;
    cur = InterlockedCompareExchange(&guard->resyncTicks, 0, 0);
    if (cur <= 0) return 0;
    InterlockedDecrement(&guard->resyncTicks);
    return 1;
}

static inline const WCHAR *NeoruFsStatusText(int isEn) {
    return isEn
        ? L"Switched to Borderless Window so the overlay stays visible."
        : L"\x042d\x043a\x0440\x0430\x043d \x043f\x0435\x0440\x0435\x0432\x0435\x0434\x0451\x043d \x0432 \x00ab\x041e\x043a\x043d\x043e \x0431\x0435\x0437 \x0440\x0430\x043c\x043a\x0438\x00bb \x0434\x043b\x044f \x043f\x043e\x043a\x0430\x0437\x0430 \x043e\x0432\x0435\x0440\x043b\x0435\x044f.";
}

static inline int NeoruFsGetMonitorRect(HWND hwnd, RECT *outRect, WCHAR deviceName[CCHDEVICENAME]) {
    HMONITOR mon;
    MONITORINFOEXW mi;
    if (!outRect) return 0;
    mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!mon) return 0;
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, (LPMONITORINFO)&mi)) return 0;
    *outRect = mi.rcMonitor;
    if (deviceName) {
        size_t i;
        for (i = 0; i + 1 < CCHDEVICENAME && mi.szDevice[i] != L'\0'; ++i) {
            deviceName[i] = mi.szDevice[i];
        }
        deviceName[i] = L'\0';
    }
    return 1;
}

static inline int NeoruFsDisplayModeChanged(const WCHAR *deviceName) {
    DEVMODEW curMode;
    DEVMODEW regMode;
    const WCHAR *dev = (deviceName && deviceName[0] != L'\0') ? deviceName : NULL;
    ZeroMemory(&curMode, sizeof(curMode));
    ZeroMemory(&regMode, sizeof(regMode));
    curMode.dmSize = sizeof(curMode);
    regMode.dmSize = sizeof(regMode);
    if (!EnumDisplaySettingsW(dev, ENUM_CURRENT_SETTINGS, &curMode)) return 0;
    if (!EnumDisplaySettingsW(dev, ENUM_REGISTRY_SETTINGS, &regMode)) return 0;
    /* Never downgrade a larger active desktop mode to a smaller fallback registry mode (e.g. headless 1024x768). */
    if (regMode.dmPelsWidth < curMode.dmPelsWidth || regMode.dmPelsHeight < curMode.dmPelsHeight) return 0;
    return (curMode.dmPelsWidth < regMode.dmPelsWidth ||
            curMode.dmPelsHeight < regMode.dmPelsHeight) ? 1 : 0;
}

static inline int NeoruFsIsExclusiveWin32(HWND gameHwnd) {
    RECT wr;
    RECT mr;
    WCHAR devName[CCHDEVICENAME];
    LONG_PTR style;
    LONG_PTR exStyle;
    int coversMonitor;
    int isPopupNoCaption;

    if (!gameHwnd || !IsWindow(gameHwnd)) return 0;
    if (!GetWindowRect(gameHwnd, &wr)) return 0;
    if (!NeoruFsGetMonitorRect(gameHwnd, &mr, devName)) return 0;

    coversMonitor = (wr.left <= mr.left && wr.top <= mr.top &&
                     wr.right >= mr.right && wr.bottom >= mr.bottom) ? 1 : 0;
    if (!coversMonitor) return 0;

    if (NeoruFsDisplayModeChanged(devName)) return 1;

    style = GetWindowLongPtrW(gameHwnd, GWL_STYLE);
    exStyle = GetWindowLongPtrW(gameHwnd, GWL_EXSTYLE);
    isPopupNoCaption = ((style & WS_CAPTION) == 0) ? 1 : 0;
    if (isPopupNoCaption && ((exStyle & WS_EX_TOPMOST) != 0)) {
        return 1;
    }
    return 0;
}

static inline NeoruFsSwitchResult NeoruFsEnsureBorderlessWin32(
    NeoruFullscreenGuard *guard,
    HWND gameHwnd,
    NeoruDxgiExitFullscreenFn dxgiExitFn,
    void *dxgiCtx
) {
    RECT mr;
    WCHAR devName[CCHDEVICENAME];
    int modeChanged;
    int exclusiveDetected;
    int switched = 0;
    LONG_PTR style;
    LONG_PTR exStyle;
    LONG_PTR newStyle;
    LONG_PTR newExStyle;
    int width;
    int height;

    if (!gameHwnd || !IsWindow(gameHwnd)) return NEORU_FS_NOOP;
    if (!NeoruFsGetMonitorRect(gameHwnd, &mr, devName)) return NEORU_FS_NOOP;

    modeChanged = NeoruFsDisplayModeChanged(devName);
    exclusiveDetected = modeChanged ? 1 : NeoruFsIsExclusiveWin32(gameHwnd);
    if (!exclusiveDetected) {
        if (guard && guard->lastMode < 0) guard->lastMode = 1;
        return NEORU_FS_NOOP;
    }

    if (guard) guard->lastMode = 0;

    if (dxgiExitFn && dxgiExitFn(dxgiCtx)) {
        switched = NEORU_FS_SWITCHED_DXGI;
    }

    if (modeChanged) {
        ChangeDisplaySettingsExW(devName[0] ? devName : NULL, NULL, NULL, 0, NULL);
        NeoruFsGetMonitorRect(gameHwnd, &mr, devName);
    }

    style = GetWindowLongPtrW(gameHwnd, GWL_STYLE);
    exStyle = GetWindowLongPtrW(gameHwnd, GWL_EXSTYLE);
    newStyle = (style & ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU))
               | WS_POPUP | WS_VISIBLE;
    newExStyle = exStyle & ~(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE);

    if (newStyle != style) {
        SetWindowLongPtrW(gameHwnd, GWL_STYLE, newStyle);
    }
    if (newExStyle != exStyle) {
        SetWindowLongPtrW(gameHwnd, GWL_EXSTYLE, newExStyle);
    }

    width = (int)(mr.right - mr.left);
    height = (int)(mr.bottom - mr.top);
    if (width >= 640 && height >= 400) {
        SetWindowPos(
            gameHwnd,
            HWND_NOTOPMOST,
            mr.left,
            mr.top,
            width,
            height,
            SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_SHOWWINDOW
        );
        if (!switched) switched = NEORU_FS_SWITCHED_WIN32;
    }

    if (switched) {
        if (guard) {
            guard->autoSwitched = 1;
            guard->lastMode = 1;
            guard->lastWidth = width;
            guard->lastHeight = height;
            InterlockedExchange(&guard->resyncTicks, 6);
        }
        return (NeoruFsSwitchResult)switched;
    }
    return NEORU_FS_FAILED;
}

static inline NeoruFsSwitchResult NeoruFsEnsureBorderlessUnity(
    NeoruFullscreenGuard *guard,
    NeoruUnityGetIntFn getModeFn,
    NeoruUnityGetIntFn getWidthFn,
    NeoruUnityGetIntFn getHeightFn,
    NeoruUnitySetResFn setResFn,
    NeoruUnitySetModeFn setModeFn,
    void *userCtx
) {
    int32_t mode = -1;
    int32_t width = 0;
    int32_t height = 0;
    int ok = 0;

    if (!getModeFn || !getModeFn(userCtx, &mode)) return NEORU_FS_NOOP;
    if (guard) guard->lastMode = mode;
    if (mode != 0) return NEORU_FS_NOOP; /* 0 = FullScreenMode.ExclusiveFullScreen */

    if (getWidthFn) getWidthFn(userCtx, &width);
    if (getHeightFn) getHeightFn(userCtx, &height);
    if (width < 640 || height < 400) {
        width = (int32_t)GetSystemMetrics(SM_CXSCREEN);
        height = (int32_t)GetSystemMetrics(SM_CYSCREEN);
    }
    if (width < 640) width = 1920;
    if (height < 400) height = 1080;

    if (setResFn) {
        ok = setResFn(userCtx, width, height, 1); /* 1 = FullScreenMode.FullScreenWindow */
    }
    if (!ok && setModeFn) {
        ok = setModeFn(userCtx, 1);
    }
    if (!ok) return NEORU_FS_FAILED;

    if (guard) {
        guard->autoSwitched = 1;
        guard->lastMode = 1;
        guard->lastWidth = width;
        guard->lastHeight = height;
        InterlockedExchange(&guard->resyncTicks, 6);
    }
    return NEORU_FS_SWITCHED_UNITY;
}

#ifdef __cplusplus
}
#endif

#endif /* NEORU_FULLSCREEN_GUARD_H */
