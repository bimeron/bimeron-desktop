#pragma once
#include <windows.h>
#include <evntprov.h>
#include <cwchar>

namespace MsiExitTrace {
// Payload is restricted to a static stage label and two numeric observations.
inline void mark(const wchar_t *stage, long long value, long long detail = 0) {
    static const GUID provider{0x414c105f, 0xf5a1, 0x4d35, {0x94,0x54,0xfb,0xe0,0x00,0x0c,0xe8,0x3a}};
    static const struct Registration {
        REGHANDLE handle{};
        Registration() { EventRegister(&provider, nullptr, nullptr, &handle); }
        ~Registration() { if (handle) EventUnregister(handle); }
    } registration;
    if (!registration.handle || !EventProviderEnabled(registration.handle, 4, 0)) return;
    wchar_t msg[128]{};
    swprintf_s(msg, L"%ls %lld %lld", stage, value, detail);
    EventWriteString(registration.handle, 4, 0, msg);
}
inline DWORD wait(const wchar_t *stage, HANDLE process, DWORD timeout) {
    const DWORD result = WaitForSingleObject(process, timeout);
    const DWORD error = result == WAIT_FAILED ? GetLastError() : ERROR_SUCCESS;
    mark(stage, result, error);
    return result;
}
}
