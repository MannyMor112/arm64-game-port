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
    "GetSystemInfo": ("GetSystemInfo", 1), "GetVersion": ("GetVersion", 0),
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
    "MessageBoxA": ("MessageBoxA", 4),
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

