#pragma once

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <memory>
#include <string>
#include <string_view>

namespace InstallerPreflight {
struct CloseFile {
    void operator()(HANDLE handle) const { CloseHandle(handle); }
};
using FileHandle = std::unique_ptr<void, CloseFile>;

struct CloseAlgorithm {
    void operator()(BCRYPT_ALG_HANDLE handle) const { BCryptCloseAlgorithmProvider(handle, 0); }
};
using AlgorithmHandle = std::unique_ptr<void, CloseAlgorithm>;

struct CloseHash {
    void operator()(BCRYPT_HASH_HANDLE handle) const { BCryptDestroyHash(handle); }
};
using HashHandle = std::unique_ptr<void, CloseHash>;

struct StageResult {
    const wchar_t *stage = L"not_run";
    DWORD code = 0;
};

struct RunningTrace {
    StageResult process, file, digest, mapping, live;
};

inline void mark(StageResult *result, const wchar_t *stage, DWORD code = 0) {
    if (result) *result = {stage, code};
}

inline FileHandle openPinnedFile(const std::wstring &path, std::string_view expected, DWORD access = GENERIC_READ, DWORD flags = 0, RunningTrace *trace = nullptr) {
    auto fileStage = trace ? &trace->file : nullptr;
    auto digestStage = trace ? &trace->digest : nullptr;
    if (expected.size() != 64) { mark(fileStage, L"invalid_pin"); return {}; }
    const HANDLE raw = CreateFileW(path.c_str(), access, FILE_SHARE_READ, nullptr,
                                   OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN | flags, nullptr);
    if (raw == INVALID_HANDLE_VALUE) { mark(fileStage, L"open_error", GetLastError()); return {}; }
    FileHandle file(raw);
    std::array<wchar_t, 1024> resolved{};
    const DWORD length = GetFinalPathNameByHandleW(file.get(), resolved.data(), static_cast<DWORD>(resolved.size()), 0);
    if (!length || length >= resolved.size() || _wcsicmp(resolved.data(), (L"\\\\?\\" + path).c_str()) != 0)
        { mark(fileStage, L"path_check", length ? 0 : GetLastError()); return {}; }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.get(), &size)) { mark(fileStage, L"size_error", GetLastError()); return {}; }
    if (size.QuadPart <= 0 || size.QuadPart > 64 * 1024 * 1024) { mark(fileStage, L"size_refused"); return {}; }
    mark(fileStage, L"ok");

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (const auto status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) { mark(digestStage, L"algorithm", DWORD(status)); return {}; }
    const AlgorithmHandle provider(algorithm);
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (const auto status = BCryptCreateHash(provider.get(), &hash, nullptr, 0, nullptr, 0, 0)) { mark(digestStage, L"create_hash", DWORD(status)); return {}; }
    const HashHandle reader(hash);
    std::array<BYTE, 16384> buffer{};
    DWORD count = 0;
    do {
        if (!ReadFile(file.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) { mark(digestStage, L"read_error", GetLastError()); return {}; }
        if (count) {
            if (const auto status = BCryptHashData(reader.get(), buffer.data(), count, 0)) { mark(digestStage, L"hash_data", DWORD(status)); return {}; }
        }
    } while (count);
    std::array<BYTE, 32> digest{};
    if (const auto status = BCryptFinishHash(reader.get(), digest.data(), static_cast<ULONG>(digest.size()), 0)) { mark(digestStage, L"finish_hash", DWORD(status)); return {}; }
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < digest.size(); ++i) {
        if (expected[i * 2] != hex[digest[i] >> 4] || expected[i * 2 + 1] != hex[digest[i] & 15]) { mark(digestStage, L"mismatch"); return {}; }
    }
    mark(digestStage, L"ok");
    return file;
}

inline bool matchesPinnedDigest(const std::wstring &path, std::string_view expected) {
    return bool(openPinnedFile(path, expected));
}

// ProcessImageFileMapping compares the kernel image file object with the
// supplied file handle. Reopening a process image path cannot prove this.
inline bool processMapsFile(HANDLE process, HANDLE file, StageResult *result = nullptr) {
    using Query = LONG (NTAPI *)(HANDLE, ULONG, void *, ULONG, ULONG *);
    const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),
                                                               "NtQueryInformationProcess"));
    constexpr ULONG processImageFileMapping = 44;
    if (!query) { mark(result, L"resolve_error", GetLastError()); return false; }
    const auto status = query(process, processImageFileMapping, &file, sizeof(file), nullptr);
    mark(result, L"class44", DWORD(status));
    return status == 0;
}

template<class ReadStatus>
bool canRetainRunningCore(const std::wstring &path, std::string_view digest,
                           const SERVICE_STATUS_PROCESS &initial, std::wstring_view uiLevel,
                           ReadStatus readStatus, std::wstring_view requiredLevel = L"2", RunningTrace *trace = nullptr) {
    if (uiLevel != requiredLevel || initial.dwCurrentState != SERVICE_RUNNING || !initial.dwProcessId) return false;
    FileHandle process(OpenProcess(PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, initial.dwProcessId));
    if (!process) { if (trace) trace->process = {L"open_error", GetLastError()}; return false; }
    if (trace) trace->process = {L"ok"};
    const auto image = openPinnedFile(path, digest, GENERIC_READ | FILE_EXECUTE, 0, trace);
    if (!image || !processMapsFile(process.get(), image.get(), trace ? &trace->mapping : nullptr)) return false;
    SERVICE_STATUS_PROCESS current{};
    auto live = trace ? &trace->live : nullptr;
    if (!readStatus(current)) { mark(live, L"status_error", GetLastError()); return false; }
    if (current.dwCurrentState != SERVICE_RUNNING) { mark(live, L"state_changed"); return false; }
    if (current.dwProcessId != initial.dwProcessId) { mark(live, L"pid_changed"); return false; }
    const DWORD wait = WaitForSingleObject(process.get(), 0);
    if (wait == WAIT_FAILED) mark(live, L"wait_failed", GetLastError());
    else mark(live, L"wait", wait);
    return wait == WAIT_TIMEOUT;
}

template<class ReadStatus>
bool canRetainBundledCore(const std::wstring &path, std::string_view bundledDigest,
                          const SERVICE_STATUS_PROCESS &initial, std::wstring_view uiLevel,
                          ReadStatus readStatus) {
    if (uiLevel == L"3" || uiLevel == L"4" || uiLevel == L"5")
        return matchesPinnedDigest(path, bundledDigest);
    if (uiLevel != L"2") return false;
    if (initial.dwCurrentState == SERVICE_RUNNING)
        return canRetainRunningCore(path, bundledDigest, initial, uiLevel, readStatus);
    if (initial.dwCurrentState != SERVICE_STOPPED || initial.dwProcessId) return false;
    const auto image = openPinnedFile(path, bundledDigest);
    SERVICE_STATUS_PROCESS current{};
    return image && readStatus(current) && current.dwCurrentState == SERVICE_STOPPED && !current.dwProcessId;
}
}
