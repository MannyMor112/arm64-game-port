import os
import sys

"""w32_shims.py - Windows API surface of the port: (dll, name) -> (C function, stack words the callee pops).

kernel32/user32/d3d9/... are stdcall: the callee pops its arguments, so `arity` = number of arguments.
The MSVC runtime DLLs (msvcr*, msvcp*) are cdecl: arity = 0 (the lifted caller pops).
Unlisted imports bind to w32_missing_import (logs once, returns 0, pops nothing).
"""

K = {
    "GetLastError": ("GetLastError", 0), "SetLastError": ("SetLastError", 1),
    "GetCurrentProcessId": ("GetCurrentProcessId", 0), "GetCurrentThreadId": ("GetCurrentThreadId", 0),
    "GetCurrentProcess": ("GetCurrentProcess", 0), "GetProcessHeap": ("GetProcessHeap", 0),
    "QueryPerformanceCounter": ("QueryPerformanceCounter", 1),
    "QueryPerformanceFrequency": ("QueryPerformanceFrequency", 1),
    "GetTickCount": ("GetTickCount", 0), "Sleep": ("Sleep", 1),
    "GetSystemTimeAsFileTime": ("GetSystemTimeAsFileTime", 1),
    "HeapCreate": ("HeapCreate", 3), "HeapAlloc": ("HeapAlloc", 3), "HeapReAlloc": ("HeapReAlloc", 4),
    "HeapFree": ("HeapFree", 3), "HeapDestroy": ("HeapDestroy", 1), "HeapSize": ("HeapSize", 3),
    "HeapSetInformation": ("HeapSetInformation", 4), "GetProcessHeaps": ("GetProcessHeaps", 2),
    "VirtualAlloc": ("VirtualAlloc", 4), "VirtualFree": ("VirtualFree", 3), "VirtualProtect": ("VirtualProtect", 4),
    "VirtualQuery": ("VirtualQuery", 3), "IsBadReadPtr": ("IsBadReadPtr", 2), "IsBadWritePtr": ("IsBadWritePtr", 2),
    "TlsAlloc": ("TlsAlloc", 0), "TlsFree": ("TlsFree", 1), "TlsGetValue": ("TlsGetValue", 1),
    "TlsSetValue": ("TlsSetValue", 2),
    "CreateFileA": ("CreateFileA", 7), "CreateFileW": ("CreateFileW", 7),
    "ReadFile": ("ReadFile", 5), "WriteFile": ("WriteFile", 5), "SetFilePointer": ("SetFilePointer", 4),
    "GetFileSize": ("GetFileSize", 2), "SetEndOfFile": ("SetEndOfFile", 1), "SetFileTime": ("SetFileTime", 4),
    "FlushFileBuffers": ("FlushFileBuffers", 1), "CloseHandle": ("CloseHandle", 1), "GetFileType": ("GetFileType", 1),
    "GetStdHandle": ("GetStdHandle", 1), "GetFileAttributesA": ("GetFileAttributesA", 1),
    "SetFileAttributesA": ("SetFileAttributesA", 2), "DeleteFileA": ("DeleteFileA", 1),
    "CreateDirectoryA": ("CreateDirectoryA", 2), "FindFirstFileA": ("FindFirstFileA", 2),
    "FindNextFileA": ("FindNextFileA", 2), "FindClose": ("FindClose", 1),
    "GetModuleHandleA": ("GetModuleHandleA", 1), "GetModuleHandleW": ("GetModuleHandleW", 1),
    "GetModuleFileNameA": ("GetModuleFileNameA", 3), "GetModuleFileNameW": ("GetModuleFileNameW", 3),
    "GetProcAddress": ("GetProcAddress", 2), "LoadLibraryA": ("LoadLibraryA", 1),
    "LoadLibraryW": ("LoadLibraryW", 1), "FreeLibrary": ("FreeLibrary", 1),
    "DisableThreadLibraryCalls": ("DisableThreadLibraryCalls", 1),
    "MultiByteToWideChar": ("MultiByteToWideChar", 6), "WideCharToMultiByte": ("WideCharToMultiByte", 8),
    "GetACP": ("GetACP", 0), "GetOEMCP": ("GetOEMCP", 0), "IsValidCodePage": ("IsValidCodePage", 1),
    "GetCPInfo": ("GetCPInfo", 2), "GetStringTypeW": ("GetStringTypeW", 4), "GetStringTypeA": ("GetStringTypeA", 5),
    "LCMapStringW": ("LCMapStringW", 6), "LCMapStringA": ("LCMapStringA", 6),
    "GetLocaleInfoW": ("GetLocaleInfoW", 4), "GetLocaleInfoA": ("GetLocaleInfoA", 4),
    "GetUserDefaultLCID": ("GetUserDefaultLCID", 0), "CompareStringW": ("CompareStringW", 6),
    "GetCommandLineA": ("GetCommandLineA", 0), "GetCommandLineW": ("GetCommandLineW", 0),
    "GetEnvironmentVariableA": ("GetEnvironmentVariableA", 3), "GetTempPathA": ("GetTempPathA", 2),
    "GetCurrentDirectoryA": ("GetCurrentDirectoryA", 2), "SetCurrentDirectoryA": ("SetCurrentDirectoryA", 1),
    "GetFullPathNameA": ("GetFullPathNameA", 4),
    "GetSystemInfo": ("GetSystemInfo", 1), "GetLogicalProcessorInformation": ("GetLogicalProcessorInformation", 2),
    "GetVersion": ("GetVersion", 0),
    "GetVersionExA": ("GetVersionExA", 1), "IsProcessorFeaturePresent": ("IsProcessorFeaturePresent", 1),
    "GetSystemTime": ("GetSystemTime", 1), "GetLocalTime": ("GetLocalTime", 1),
    "IsDebuggerPresent": ("IsDebuggerPresent", 0), "OutputDebugStringA": ("OutputDebugStringA", 1),
    "SetUnhandledExceptionFilter": ("SetUnhandledExceptionFilter", 1),
    "UnhandledExceptionFilter": ("UnhandledExceptionFilter", 1), "RaiseException": ("RaiseException", 4),
    "RtlUnwind": ("RtlUnwind", 4), "SetConsoleCtrlHandler": ("SetConsoleCtrlHandler", 2),
    "TerminateProcess": ("TerminateProcess", 2), "ExitProcess": ("ExitProcess", 1),
    "SwitchToThread": ("SwitchToThread", 0),
    "GetStartupInfoA": ("GetStartupInfoA", 1), "GetStartupInfoW": ("GetStartupInfoW", 1),
    "InterlockedIncrement": ("InterlockedIncrement", 1), "InterlockedDecrement": ("InterlockedDecrement", 1),
    "InterlockedExchange": ("InterlockedExchange", 2),
    "InterlockedCompareExchange": ("InterlockedCompareExchange", 3),
    "InterlockedExchangeAdd": ("InterlockedExchangeAdd", 2),
    "InitializeCriticalSection": ("InitializeCriticalSection", 1),
    "InitializeCriticalSectionEx": ("InitializeCriticalSectionEx", 3),
    "InitializeCriticalSectionAndSpinCount": ("InitializeCriticalSectionAndSpinCount", 2),
    "DeleteCriticalSection": ("DeleteCriticalSection", 1),
    "EnterCriticalSection": ("EnterCriticalSection", 1),
    "LeaveCriticalSection": ("LeaveCriticalSection", 1),
    "TryEnterCriticalSection": ("TryEnterCriticalSection", 1),
    "SetCriticalSectionSpinCount": ("SetCriticalSectionSpinCount", 2),
    "EncodePointer": ("EncodePointer", 1), "DecodePointer": ("DecodePointer", 1),
    "EncodeSystemPointer": ("EncodeSystemPointer", 1), "DecodeSystemPointer": ("DecodeSystemPointer", 1),
    "FlsAlloc": ("FlsAlloc", 1), "FlsFree": ("FlsFree", 1), "FlsGetValue": ("FlsGetValue", 1),
    "FlsSetValue": ("FlsSetValue", 2), "GetCurrentThread": ("GetCurrentThread", 0),
    "GetThreadId": ("GetThreadId", 1),
    "RegOpenKeyExA": ("RegOpenKeyExA", 5), "RegCreateKeyExA": ("RegCreateKeyExA", 9),
    "RegSetValueExA": ("RegSetValueExA", 6), "RegQueryValueExA": ("RegQueryValueExA", 6),
    "RegCloseKey": ("RegCloseKey", 1), "RegDeleteValueA": ("RegDeleteValueA", 2),
}

U = {
    "RegisterClassA": ("RegisterClassA", 1), "RegisterClassExA": ("RegisterClassExA", 1),
    "UnregisterClassA": ("UnregisterClassA", 2), "LoadCursorA": ("LoadCursorA", 2),
    "LoadIconA": ("LoadIconA", 2), "SetCursor": ("SetCursor", 1),
    "CreateWindowExA": ("CreateWindowExA", 12), "CreateWindowExW": ("CreateWindowExW", 12),
    "DestroyWindow": ("DestroyWindow", 1), "ShowWindow": ("ShowWindow", 2), "UpdateWindow": ("UpdateWindow", 1),
    "SetWindowPos": ("SetWindowPos", 7), "MoveWindow": ("MoveWindow", 6),
    "GetClientRect": ("GetClientRect", 2), "GetWindowRect": ("GetWindowRect", 2),
    "ScreenToClient": ("ScreenToClient", 2), "ClientToScreen": ("ClientToScreen", 2),
    "GetDC": ("GetDC", 1), "ReleaseDC": ("ReleaseDC", 2), "SetWindowLongA": ("SetWindowLongA", 3),
    "GetWindowLongA": ("GetWindowLongA", 2), "SetWindowTextA": ("SetWindowTextA", 2),
    "GetFocus": ("GetFocus", 0), "SetFocus": ("SetFocus", 1),
    "SetForegroundWindow": ("SetForegroundWindow", 1), "SetActiveWindow": ("SetActiveWindow", 1),
    "SetCapture": ("SetCapture", 1), "ReleaseCapture": ("ReleaseCapture", 0),
    "ClipCursor": ("ClipCursor", 1), "SetCursorPos": ("SetCursorPos", 2), "GetCursorPos": ("GetCursorPos", 1),
    "GetSystemMetrics": ("GetSystemMetrics", 1), "GetKeyState": ("GetKeyState", 1),
    "GetAsyncKeyState": ("GetAsyncKeyState", 1), "MapVirtualKeyA": ("MapVirtualKeyA", 2),
    "TranslateMessage": ("TranslateMessage", 1), "DispatchMessageA": ("DispatchMessageA", 1),
    "PostQuitMessage": ("PostQuitMessage", 1), "PostMessageA": ("PostMessageA", 4),
    "SendMessageA": ("SendMessageA", 4), "DefWindowProcA": ("DefWindowProcA", 4),
    "PeekMessageA": ("PeekMessageA", 5), "GetMessageA": ("GetMessageA", 4),
    "MsgWaitForMultipleObjects": ("MsgWaitForMultipleObjects", 5), "WaitMessage": ("WaitMessage", 0),
    "MonitorFromWindow": ("MonitorFromWindow", 2), "GetMonitorInfoA": ("GetMonitorInfoA", 2),
    "ChangeDisplaySettingsA": ("ChangeDisplaySettingsA", 2), "EnumDisplaySettingsA": ("EnumDisplaySettingsA", 3),
    "SystemParametersInfoA": ("SystemParametersInfoA", 4), "GetKeyboardLayout": ("GetKeyboardLayout", 1),
    "ActivateKeyboardLayout": ("ActivateKeyboardLayout", 2), "GetKeyboardState": ("GetKeyboardState", 1),
    "ToUnicodeEx": ("ToUnicodeEx", 7), "MapVirtualKeyExA": ("MapVirtualKeyExA", 3),
    "GetForegroundWindow": ("GetForegroundWindow", 0), "IsIconic": ("IsIconic", 1),
    "IsWindowVisible": ("IsWindowVisible", 1), "BringWindowToTop": ("BringWindowToTop", 1),
    "FlashWindow": ("FlashWindow", 2), "SetTimer": ("SetTimer", 4), "KillTimer": ("KillTimer", 2),
    "MessageBoxA": ("MessageBoxA", 4), "MessageBoxW": ("MessageBoxW", 4),
}

SHIMS = {}
for _name, _v in K.items():
    SHIMS[("kernel32.dll", _name.lower())] = _v
for _name, _v in U.items():
    SHIMS[("user32.dll", _name.lower())] = _v
SHIMS[("winmm.dll", "timegettime")] = ("timeGetTime", 0)
for _n, _v in {"PathCanonicalizeA": 2, "PathCanonicalizeW": 2, "PathCombineW": 3, "PathRemoveFileSpecW": 1,
               "PathFindFileNameW": 1, "PathAppendW": 2, "PathFileExistsA": 1}.items():
    SHIMS[("shlwapi.dll", _n.lower())] = (_n, _v)

# Ubisoft Orbit loader (thiscall: `this` in ecx, stack args popped by callee)
for _n, _f, _a in [
    ("?GetSize@SavegameInfo@orbitclient@mg@@QAEIXZ", "orbit_get_size", 0),
    ("?GetSavegameId@SavegameInfo@orbitclient@mg@@QAEIXZ", "orbit_get_savegame_id", 0),
    ("?GetName@SavegameInfo@orbitclient@mg@@QAEPBGXZ", "orbit_get_name", 0),
    ("?StartLauncher@OrbitClient@orbitclient@mg@@QAE_NIIPBD0@Z", "orbit_start_launcher", 4),
    ("?GetInstallationErrorString@OrbitClient@orbitclient@mg@@QAEPAGPBD@Z", "orbit_get_install_error_string", 1),
    ("?GetInstallationErrorNum@OrbitClient@orbitclient@mg@@QAEIXZ", "orbit_get_install_error_num", 0),
    ("??0OrbitClient@orbitclient@mg@@QAE@XZ", "orbit_ctor", 0),
    ("?Write@SavegameWriter@orbitclient@mg@@QAEXIPAVISavegameWriteListener@23@PAXI@Z", "orbit_savegame_write", 4),
    ("?SetName@SavegameWriter@orbitclient@mg@@QAE_NPAG@Z", "orbit_savegame_set_name", 1),
    ("??1OrbitClient@orbitclient@mg@@QAE@XZ", "orbit_dtor", 0),
    ("?GetSavegameList@OrbitClient@orbitclient@mg@@QAEXIPAVIGetSavegameListListener@23@I@Z", "orbit_get_savegame_list", 3),
    ("?GetSavegameWriter@OrbitClient@orbitclient@mg@@QAEXIPAVIGetSavegameWriterListener@23@II_N@Z", "orbit_get_savegame_writer", 5),
    ("?GetSavegameReader@OrbitClient@orbitclient@mg@@QAEXIPAVIGetSavegameReaderListener@23@II@Z", "orbit_get_savegame_reader", 4),
    ("?Close@SavegameReader@orbitclient@mg@@QAEXXZ", "orbit_nop", 0),
    ("?Read@SavegameReader@orbitclient@mg@@QAEXIPAVISavegameReadListener@23@IPAXI@Z", "orbit_savegame_read", 5),
    ("?Close@SavegameWriter@orbitclient@mg@@QAEX_N@Z", "orbit_nop", 1),
    ("?Update@OrbitClient@orbitclient@mg@@QAEXXZ", "orbit_update", 0),
]:
    SHIMS[("ubiorbitapi_r2_loader.dll", _n.lower())] = (_f, _a)

# generated MSVC runtime shims (cdecl, arity 0)
try:
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "gen"))
    import crt_map
    SHIMS.update(crt_map.MAP)
except ImportError:
    pass

# synthetic test objects (tests/i386/win32.c) import stdcall-decorated names
for _n, _v in K.items():
    SHIMS[("kernel32.dll", (("_" + _n + "@%d") % (4 * _v[1])).lower())] = _v

# additional kernel32 / gdi / user32 / gdiplus / ole / system shims (boot path)
_K2 = {
    "GetFileAttributesW": ("GetFileAttributesW", 1), "GetModuleHandleExA": ("GetModuleHandleExA", 3),
    "FindResourceA": ("FindResourceA", 3), "SizeofResource": ("SizeofResource", 2),
    "LoadResource": ("LoadResource", 2), "LockResource": ("LockResource", 1),
    "GlobalAlloc": ("GlobalAlloc", 2), "GlobalLock": ("GlobalLock", 1), "GlobalUnlock": ("GlobalUnlock", 1),
    "GlobalFree": ("GlobalFree", 1),
    "WaitForSingleObject": ("WaitForSingleObject", 2), "WaitForMultipleObjects": ("WaitForMultipleObjects", 4),
    "CreateEventA": ("CreateEventA", 4), "SetEvent": ("SetEvent", 1), "ResetEvent": ("ResetEvent", 1),
    "PulseEvent": ("PulseEvent", 1), "CreateMutexA": ("CreateMutexA", 3), "OpenMutexA": ("OpenMutexA", 3),
    "CreateSemaphoreA": ("CreateSemaphoreA", 4), "ReleaseSemaphore": ("ReleaseSemaphore", 3),
    "CreateThread": ("CreateThread", 6), "ExitThread": ("ExitThread", 1), "GetExitCodeThread": ("GetExitCodeThread", 2),
    "OpenThread": ("OpenThread", 3), "GetThreadContext": ("GetThreadContext", 2), "SetThreadContext": ("SetThreadContext", 2),
    "SuspendThread": ("SuspendThread", 1), "ResumeThread": ("ResumeThread", 1),
    "SetProcessAffinityMask": ("SetProcessAffinityMask", 2), "GetProcessAffinityMask": ("GetProcessAffinityMask", 3),
    "SetThreadAffinityMask": ("SetThreadAffinityMask", 2), "SetThreadPriority": ("SetThreadPriority", 2),
    "SetThreadPriorityBoost": ("SetThreadPriorityBoost", 2), "SetThreadIdealProcessor": ("SetThreadIdealProcessor", 2),
    "CreateFiber": ("CreateFiber", 3), "ConvertThreadToFiber": ("ConvertThreadToFiber", 1),
    "ConvertFiberToThread": ("ConvertFiberToThread", 0), "DeleteFiber": ("DeleteFiber", 1),
    "SwitchToFiber": ("SwitchToFiber", 1),
    "SetFileAttributesW": ("SetFileAttributesW", 2), "DeleteFileW": ("DeleteFileW", 1),
    "CreateDirectoryW": ("CreateDirectoryW", 2), "RemoveDirectoryA": ("RemoveDirectoryA", 1),
    "RemoveDirectoryW": ("RemoveDirectoryW", 1), "MoveFileA": ("MoveFileA", 2), "MoveFileW": ("MoveFileW", 2),
    "CopyFileA": ("CopyFileA", 3), "CopyFileW": ("CopyFileW", 3),
    "GetFileSizeEx": ("GetFileSizeEx", 2), "SetFilePointerEx": ("SetFilePointerEx", 5),
    "GetFileTime": ("GetFileTime", 4), "GetFileInformationByHandle": ("GetFileInformationByHandle", 2),
    "GetFileAttributesExW": ("GetFileAttributesExW", 3), "FindFirstFileW": ("FindFirstFileW", 2),
    "FindNextFileW": ("FindNextFileW", 2),
    "GetPrivateProfileStringA": ("GetPrivateProfileStringA", 6),
    "GetPrivateProfileStringW": ("GetPrivateProfileStringW", 6),
    "GetLogicalDriveStringsA": ("GetLogicalDriveStringsA", 2), "GetDiskFreeSpaceExA": ("GetDiskFreeSpaceExA", 4),
    "GetSystemPowerStatus": ("GetSystemPowerStatus", 1), "SleepEx": ("SleepEx", 2),
    "ExpandEnvironmentStringsA": ("ExpandEnvironmentStringsA", 3), "GlobalMemoryStatus": ("GlobalMemoryStatus", 1),
    "FlushConsoleInputBuffer": ("FlushConsoleInputBuffer", 1), "SetEnvironmentVariableW": ("SetEnvironmentVariableW", 2),
    "GetTimeZoneInformation": ("GetTimeZoneInformation", 1), "GetComputerNameExA": ("GetComputerNameExA", 3),
    "LocalFree": ("LocalFree", 1), "lstrlenW": ("lstrlenW", 1), "DebugBreak": ("DebugBreak", 0),
    "FileTimeToLocalFileTime": ("FileTimeToLocalFileTime", 2), "FileTimeToSystemTime": ("FileTimeToSystemTime", 2),
    "SystemTimeToFileTime": ("SystemTimeToFileTime", 2), "DeviceIoControl": ("DeviceIoControl", 8),
    "ReadDirectoryChangesW": ("ReadDirectoryChangesW", 8), "CreateNamedPipeA": ("CreateNamedPipeA", 8),
    "ConnectNamedPipe": ("ConnectNamedPipe", 2), "DisconnectNamedPipe": ("DisconnectNamedPipe", 1),
    "PeekNamedPipe": ("PeekNamedPipe", 6), "GetNamedPipeHandleStateA": ("GetNamedPipeHandleStateA", 7),
    "SetNamedPipeHandleState": ("SetNamedPipeHandleState", 4), "GetOverlappedResult": ("GetOverlappedResult", 4),
    "GetUserDefaultLangID": ("GetUserDefaultLangID", 0),
}
for _n, _v in _K2.items():
    SHIMS[("kernel32.dll", _n.lower())] = _v

_U2 = {
    "AdjustWindowRectEx": ("AdjustWindowRectEx", 4), "GetWindowThreadProcessId": ("GetWindowThreadProcessId", 2),
    "OpenClipboard": ("OpenClipboard", 1), "EmptyClipboard": ("EmptyClipboard", 0),
    "CloseClipboard": ("CloseClipboard", 0), "SetClipboardData": ("SetClipboardData", 2),
    "GetClipboardData": ("GetClipboardData", 1), "IsClipboardFormatAvailable": ("IsClipboardFormatAvailable", 1),
    "UpdateLayeredWindow": ("UpdateLayeredWindow", 9), "GetDesktopWindow": ("GetDesktopWindow", 0),
    "GetProcessWindowStation": ("GetProcessWindowStation", 0),
    "GetUserObjectInformationW": ("GetUserObjectInformationW", 5), "LockWorkStation": ("LockWorkStation", 0),
    "EnumDisplayDevicesA": ("EnumDisplayDevicesA", 4), "RegisterDeviceNotificationA": ("RegisterDeviceNotificationA", 3),
    "ShowCursor": ("ShowCursor", 1), "LoadImageA": ("LoadImageA", 6),
    "wsprintfA": ("wsprintfA", 0),
}
for _n, _v in _U2.items():
    SHIMS[("user32.dll", _n.lower())] = _v

for _n, _v in {"GetStockObject": 1, "SelectObject": 2, "DeleteObject": 1, "CreateCompatibleDC": 1,
               "DeleteDC": 1, "CreateDCA": 4, "ExtEscape": 6, "CreateSolidBrush": 1,
               "D3DKMTEscape": 1, "D3DKMTOpenAdapterFromHdc": 1}.items():
    if not any(k == ("gdi32.dll", _n.lower()) for k in SHIMS):
        SHIMS[("gdi32.dll", _n.lower())] = (_n, _v)

for _n, _v in {"CreateStreamOnHGlobal": 3, "CoInitializeEx": 2, "CoInitialize": 1, "CoUninitialize": 0,
               "CoTaskMemAlloc": 1, "CoTaskMemFree": 1, "CoCreateInstance": 5, "CoSetProxyBlanket": 8}.items():
    SHIMS[("ole32.dll", _n.lower())] = (_n, _v)
for _n, _v in {"SysAllocString": 1, "SysFreeString": 1, "VariantInit": 1, "VariantClear": 1}.items():
    SHIMS[("oleaut32.dll", _n.lower())] = (_n, _v)
for _n, _v in {"GdiplusStartup": 3, "GdiplusShutdown": 1, "GdipAlloc": 1, "GdipFree": 1,
               "GdipCreateBitmapFromStream": 2, "GdipCreateBitmapFromStreamICM": 2,
               "GdipDisposeImage": 1, "GdipCloneImage": 2, "GdipCreateHBITMAPFromBitmap": 3}.items():
    SHIMS[("gdiplus.dll", _n.lower())] = (_n, _v)
for _n, _v in {"GetFileVersionInfoSizeA": 2, "GetFileVersionInfoA": 4, "VerQueryValueA": 4}.items():
    SHIMS[("version.dll", _n.lower())] = (_n, _v)
for _n, _v in {"SHGetFolderPathW": 5, "ShellExecuteA": 6}.items():
    SHIMS[("shell32.dll", _n.lower())] = (_n, _v)
for _n, _v in {"RegOpenKeyExA": ("RegOpenKeyExA", 5), "RegQueryValueExA": ("RegQueryValueExA", 6),
               "RegCloseKey": ("RegCloseKey", 1), "RegisterEventSourceA": ("RegisterEventSourceA", 2),
               "DeregisterEventSource": ("DeregisterEventSource", 1), "ReportEventA": ("ReportEventA", 9)}.items():
    SHIMS[("advapi32.dll", _n.lower())] = _v
SHIMS[("psapi.dll", "getperformanceinfo")] = ("GetPerformanceInfo", 2)
for _n, _v in {"GetAdaptersAddresses": 5, "GetIfEntry": 1, "GetBestInterface": 2, "GetIpAddrTable": 3,
               "GetBestRoute": 3, "GetBestInterfaceEx": 2, "GetAdaptersInfo": 2}.items():
    SHIMS[("iphlpapi.dll", _n.lower())] = (_n, _v)
for _n, _v in {"InternetSetCookieExA": 5, "InternetGetCookieExA": 6}.items():
    SHIMS[("wininet.dll", _n.lower())] = (_n, _v)
SHIMS[("xinput1_3.dll", "#2")] = ("XInputGetState", 2)
SHIMS[("xinput1_3.dll", "#3")] = ("XInputSetState", 2)
SHIMS[("dinput8.dll", "directinput8create")] = ("DirectInput8Create", 5)
SHIMS[("d3d9.dll", "direct3dcreate9")] = ("Direct3DCreate9", 1)

# D3DX9 helpers (stdcall)
for _n, _a in {"D3DXMatrixTranspose": 2, "D3DXMatrixInverse": 3, "D3DXPlaneNormalize": 2,
               "D3DXPlaneTransform": 3, "D3DXGetPixelShaderProfile": 1,
               "D3DXGetVertexShaderProfile": 1,
               "D3DXGetImageInfoFromFileInMemory": 3, "D3DXFillTexture": 3,
               "D3DXGetShaderInputSemantics": 3, "D3DXSaveTextureToFileInMemory": 4,
               "D3DXFilterTexture": 4, "D3DXSHProjectCubeMap": 5,
               "D3DXLoadSurfaceFromSurface": 8, "D3DXSaveTextureToFileW": 4,
               "D3DXCreateTextureFromFileInMemoryEx": 15,
               "D3DXCreateCubeTextureFromFileInMemoryEx": 14,
               "D3DXCreateVolumeTextureFromFileInMemoryEx": 16,
               "D3DXLoadSurfaceFromMemory": 10}.items():
    SHIMS[("d3dx9_43.dll", _n.lower())] = (_n, _a)

# Bink video: minimal stateful shim (src/w32/bink.c).  Stdlib names carry byte arity as @N.
for _n, _fn in {
    "_BinkClose@4": "bink_Close",
    "_BinkControlBackgroundIO@8": "bink_ControlBackgroundIO",
    "_BinkDoFrame@4": "bink_DoFrame",
    "_BinkGetFrameBuffersInfo@8": "bink_GetFrameBuffersInfo",
    "_BinkGetRealtime@12": "bink_GetRealtime",
    "_BinkGoto@12": "bink_Goto",
    "_BinkNextFrame@4": "bink_NextFrame",
    "_BinkOpen@8": "bink_Open",
    "_BinkOpenDirectSound@4": "bink_OpenDirectSound",
    "_BinkPause@8": "bink_Pause",
    "_BinkRegisterFrameBuffers@8": "bink_RegisterFrameBuffers",
    "_BinkSetMemory@8": "bink_SetMemory",
    "_BinkSetSoundSystem@8": "bink_SetSoundSystem",
    "_BinkSetSoundTrack@8": "bink_SetSoundTrack",
    "_BinkSetVolume@12": "bink_SetVolume",
    "_BinkSetWillLoop@8": "bink_SetWillLoop",
    "_BinkShouldSkip@4": "bink_ShouldSkip",
    "_BinkWait@4": "bink_Wait",
}.items():
    SHIMS[("binkw32.dll", _n.lower())] = (_fn, int(_n.rsplit("@", 1)[1]) // 4)

# uplay_r1_loader: offline responses; the FC3 call sites are cdecl (caller does `add esp, 4*N`), so arity 0
for _n in ("UPLAY_Init", "UPLAY_Update", "UPLAY_Quit", "UPLAY_Release", "UPLAY_GetLastError",
           "UPLAY_GetNextEvent", "UPLAY_ClearGameSession", "UPLAY_SetGameSession",
           "UPLAY_HasOverlappedOperationCompleted", "UPLAY_GetOverlappedOperationResult",
           "UPLAY_ACH_EarnAchievement", "UPLAY_ACH_GetAchievements", "UPLAY_USER_GetCredentials",
           "UPLAY_AVATAR_GetBitmap", "UPLAY_AVATAR_GetAvatarIdForCurrentUser", "UPLAY_FRIENDS_GetFriendList",
           "UPLAY_FRIENDS_Init", "UPLAY_OVERLAY_Show", "UPLAY_PARTY_GetFullMemberList", "UPLAY_PARTY_Init",
           "UPLAY_PARTY_InvitePartyToGame", "UPLAY_PARTY_IsPartyLeader", "UPLAY_PARTY_SetGuest",
           "UPLAY_PARTY_SetUserData"):
    SHIMS[("uplay_r1_loader.dll", _n.lower())] = ("w32_ret_zero", 0)

# Winsock 2 / wsock32 (stdcall)
_W2 = {
    "WSAStartup": 2, "WSACleanup": 0, "WSAGetLastError": 0, "WSASetLastError": 1,
    "gethostname": 2, "gethostbyname": 1, "inet_ntoa": 1, "inet_addr": 1,
    "htonl": 1, "htons": 1, "ntohl": 1, "ntohs": 1,
    "socket": 3, "WSASocketA": 6, "closesocket": 1, "bind": 3, "listen": 2, "accept": 3,
    "connect": 3, "send": 4, "recv": 4, "sendto": 6, "recvfrom": 6, "select": 5,
    "ioctlsocket": 3, "setsockopt": 5, "getsockopt": 5, "getsockname": 3, "getpeername": 3,
    "shutdown": 2, "WSAAsyncSelect": 4, "__WSAFDIsSet": 2, "WSACreateEvent": 0, "WSACloseEvent": 1,
    "WSAResetEvent": 1, "WSASetEvent": 1, "WSAWaitForMultipleEvents": 5, "WSAGetOverlappedResult": 5,
    "WSASendTo": 9, "WSARecvFrom": 9, "WSAIoctl": 9, "getaddrinfo": 4, "freeaddrinfo": 1, "getnameinfo": 7,
}
for _n, _v in _W2.items():
    SHIMS[("ws2_32.dll", _n.lower())] = (_n, _v)
    if _n in ("WSASetLastError", "getpeername", "WSAAsyncSelect", "shutdown"):
        SHIMS[("wsock32.dll", _n.lower())] = (_n, _v)
SHIMS[("kernel32.dll", "formatmessagea")] = ("FormatMessageA", 7)
SHIMS[("kernel32.dll", "duplicatehandle")] = ("DuplicateHandle", 7)

# systemdetection.dll surface (console/env/version/GL probes/crypto)
for _n, _a in {
    "CreateEventW": 4, "EnumSystemLocalesA": 2, "FreeEnvironmentStringsA": 1, "FreeEnvironmentStringsW": 1,
    "GetConsoleCP": 0, "GetConsoleMode": 2, "GetConsoleOutputCP": 0, "GetEnvironmentStrings": 0,
    "GetEnvironmentStringsW": 0, "GetEnvironmentVariableW": 3, "GetVersionExW": 1, "GlobalMemoryStatusEx": 1,
    "IsValidLocale": 2, "IsWow64Process": 2, "SetHandleCount": 1, "SetStdHandle": 2,
    "WriteConsoleA": 5, "WriteConsoleW": 5, "lstrlenA": 1,
}.items():
    SHIMS[("kernel32.dll", _n.lower())] = (_n, _a)
for _n, _a in {"DefWindowProcW": 4, "LoadStringA": 4, "RegisterClassW": 1, "UnregisterClassW": 2}.items():
    SHIMS[("user32.dll", _n.lower())] = (_n, _a)
for _n, _a in {"ChoosePixelFormat": 2, "SetPixelFormat": 3}.items():
    SHIMS[("gdi32.dll", _n.lower())] = (_n, _a)
for _n, _a in {"glGetString": 1, "wglCreateContext": 1, "wglDeleteContext": 1, "wglMakeCurrent": 2}.items():
    SHIMS[("opengl32.dll", _n.lower())] = (_n, _a)
for _n, _a in {"CryptAcquireContextW": 5, "CryptReleaseContext": 2, "CryptGenKey": 4, "CryptDestroyKey": 1,
               "CryptEncrypt": 7, "CryptDecrypt": 6}.items():
    SHIMS[("advapi32.dll", _n.lower())] = (_n, _a)

# Hamsterball extra surface (Win32 gaps, D3D8, BASS, eSellerate, DSOUND)
_K3 = {
    "GetWindowsDirectoryA": ("GetWindowsDirectoryA", 2), "FreeResource": ("FreeResource", 1),
    "SetErrorMode": ("SetErrorMode", 1), "HeapValidate": ("HeapValidate", 3),
    "CreateFileMappingA": ("CreateFileMappingA", 6), "MapViewOfFile": ("MapViewOfFile", 5),
    "UnmapViewOfFile": ("UnmapViewOfFile", 1), "IsBadCodePtr": ("IsBadCodePtr", 1),
}
for _n, _v in _K3.items():
    SHIMS[("kernel32.dll", _n.lower())] = _v
_U3 = {
    "MessageBeep": ("MessageBeep", 1), "AdjustWindowRect": ("AdjustWindowRect", 3),
    "WindowFromPoint": ("WindowFromPoint", 2), "InvalidateRect": ("InvalidateRect", 3),
    "EnableWindow": ("EnableWindow", 2), "GetDlgCtrlID": ("GetDlgCtrlID", 1),
    "EndPaint": ("EndPaint", 2), "DrawTextA": ("DrawTextA", 5), "FillRect": ("FillRect", 3),
    "BeginPaint": ("BeginPaint", 2), "GetSysColorBrush": ("GetSysColorBrush", 1),
}
for _n, _v in _U3.items():
    SHIMS[("user32.dll", _n.lower())] = _v
for _n, _v in {"SetTextColor": ("SetTextColor", 2), "SetBkColor": ("SetBkColor", 2)}.items():
    SHIMS[("gdi32.dll", _n.lower())] = _v
for _n, _v in {"RegOpenKeyA": ("RegOpenKeyA", 3), "RegCreateKeyA": ("RegCreateKeyA", 3),
               "RegSetValueExA": ("RegSetValueExA", 6)}.items():
    SHIMS[("advapi32.dll", _n.lower())] = _v
SHIMS[("ole32.dll", "clsidfromstring")] = ("CLSIDFromString", 2)
SHIMS[("ws2_32.dll", "wsacancelasyncrequest")] = ("WSACancelAsyncRequest", 1)
SHIMS[("ws2_32.dll", "wsaasyncgethostbyname")] = ("WSAAsyncGetHostByName", 5)
SHIMS[("d3d8.dll", "direct3dcreate8")] = ("Direct3DCreate8", 1)
SHIMS[("dsound.dll", "#1")] = ("DirectSoundCreate", 3)
for _n, _f, _a in [
    ("BASS_Init", "BASS_Init", 5), ("BASS_Free", "BASS_Free", 0),
    ("BASS_Start", "BASS_Start", 0), ("BASS_Stop", "BASS_Stop", 0),
    ("BASS_SetConfig", "BASS_SetConfig", 2), ("BASS_ErrorGetCode", "BASS_ErrorGetCode", 0),
    ("BASS_MusicLoad", "BASS_MusicLoad", 6), ("BASS_MusicPlayEx", "BASS_MusicPlayEx", 4),
    ("BASS_ChannelSetAttributes", "BASS_ChannelSetAttributes", 4),
    ("BASS_ChannelStop", "BASS_ChannelStop", 1),
]:
    SHIMS[("bass.dll", _n.lower())] = (_f, _a)
SHIMS[("esellerateengine.dll", "mvesd_entry2")] = ("MVESD_Entry2", 1)

# Battle Nexus extra surface (src/w32/tmnt_extra.c)
for _d, _m in {"winmm.dll": {"timeSetEvent": 5, "timeKillEvent": 1, "timeBeginPeriod": 1, "timeEndPeriod": 1},
               "kernel32.dll": {"GetPrivateProfileStringA": 6, "WritePrivateProfileStringA": 4, "GetThreadPriority": 1,
                                "lstrcmpiA": 2, "GetDiskFreeSpaceA": 5},
               "user32.dll": {"GetMenu": 1, "FindWindowA": 2, "SetRect": 5}}.items():
    for _n, _a in _m.items():
        SHIMS[(_d, _n.lower())] = (_n, _a)

# case-insensitive lookup: gen_img32 builds lower-case keys
SHIMS = {(d.lower(), n.lower()): v for (d, n), v in SHIMS.items()}

