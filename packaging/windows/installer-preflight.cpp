#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "installer-preflight-digest.h"
#ifdef BIMERON_HAS_RETAINED_CORE_INVENTORY
#include "retained-core-pin.h"
#endif
#include <msi.h>
#include <msiquery.h>
#include <shlobj.h>
#include "installer-preflight-process.h"

#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace {
struct CloseService {
    void operator()(SC_HANDLE handle) const { CloseServiceHandle(handle); }
};
using ServiceHandle = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, CloseService>;

void log(MSIHANDLE session, INSTALLMESSAGE type, const wchar_t *message) {
    if (const MSIHANDLE record = MsiCreateRecord(0)) {
        if (MsiRecordSetStringW(record, 0, message) == ERROR_SUCCESS)
            MsiProcessMessage(session, type, record);
        MsiCloseHandle(record);
    }
}

// Only bounded labels and raw API result codes enter the MSI log.
struct ActionTrace {
    MSIHANDLE session;
    InstallerPreflight::StageResult desktop, manager, service, status, registered, ui;
    InstallerPreflight::RunningTrace retained;
    wchar_t token[300]{};
    std::wstring summary() const {
        std::wstring summary(token);
        using InstallerPreflight::StageResult;
        const auto emit = [&](const wchar_t *name, StageResult value) {
            wchar_t line[160]{};
            swprintf_s(line, L"VerifyInstallerCore %ls=%ls code=0x%08lX", name, value.stage, value.code);
            summary += L"; ";
            summary += line;
        };
        emit(L"desktop_closed", desktop); emit(L"scm", manager); emit(L"service", service);
        emit(L"initial_status", status); emit(L"registration", registered); emit(L"ui_level", ui);
        emit(L"retained_process", retained.process); emit(L"retained_file", retained.file);
        emit(L"retained_digest", retained.digest); emit(L"retained_mapping", retained.mapping);
        emit(L"retained_liveness", retained.live);
        return summary;
    }
};

void sampleActionToken(wchar_t (&line)[300]) {
    const DWORD saved = GetLastError();
    HANDLE raw = nullptr;
    const wchar_t *source = L"thread";
    DWORD error = ERROR_SUCCESS;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &raw)) {
        error = GetLastError();
        if (error == ERROR_NO_TOKEN) {
            source = L"process_fallback";
            error = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw) ? ERROR_SUCCESS : GetLastError();
        }
    }
    InstallerPreflight::FileHandle token(raw);
    TOKEN_ELEVATION_TYPE type{};
    TOKEN_ELEVATION elevated{};
    alignas(TOKEN_MANDATORY_LABEL) BYTE label[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE]{};
    DWORD size = 0;
    auto query = [&](TOKEN_INFORMATION_CLASS field, void *data, DWORD capacity) -> DWORD {
        if (error) return error;
        return GetTokenInformation(token.get(), field, data, capacity, &size) ? ERROR_SUCCESS : GetLastError();
    };
    const DWORD typeError = query(TokenElevationType, &type, sizeof(type));
    const DWORD elevationError = query(TokenElevation, &elevated, sizeof(elevated));
    const DWORD integrityError = query(TokenIntegrityLevel, label, sizeof(label));
    const wchar_t *integrity = L"unknown";
    if (!integrityError) {
        const auto sid = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(label)->Label.Sid;
        if (IsValidSid(sid) && *GetSidSubAuthorityCount(sid)) {
            const auto rid = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
            integrity = rid >= SECURITY_MANDATORY_SYSTEM_RID ? L"system_or_above"
                      : rid >= SECURITY_MANDATORY_HIGH_RID ? L"high"
                      : rid >= SECURITY_MANDATORY_MEDIUM_RID ? L"medium" : L"below_medium";
        }
    }
    swprintf_s(line, L"VerifyInstallerCore token=%ls open=%lu elevation_type=%d type_error=%lu elevated=%d elevation_error=%lu integrity=%ls integrity_error=%lu",
               source, error, typeError ? -1 : int(type), typeError, elevationError ? -1 : int(elevated.TokenIsElevated),
               elevationError, integrity, integrityError);
    SetLastError(saved);
}

std::wstring standardServicePath() {
    PWSTR root = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, KF_FLAG_DONT_VERIFY, nullptr, &root))) return {};
    std::wstring path(root);
    CoTaskMemFree(root);
    return path + L"\\Bimeron Core\\bimeron.exe";
}

bool registeredImageMatches(SC_HANDLE service, const std::wstring &path, InstallerPreflight::StageResult &result) {
    result = {L"config_refused"};
    DWORD bytes = 0;
    QueryServiceConfigW(service, nullptr, 0, &bytes);
    const DWORD probeError = GetLastError();
    if (probeError != ERROR_INSUFFICIENT_BUFFER) { result = {L"config_probe_error", probeError}; return false; }
    if (bytes > 8192 || bytes < sizeof(QUERY_SERVICE_CONFIGW))
        return false;
    std::vector<BYTE> storage(bytes);
    auto *config = reinterpret_cast<QUERY_SERVICE_CONFIGW *>(storage.data());
    if (!QueryServiceConfigW(service, config, bytes, &bytes)) { result = {L"config_query_error", GetLastError()}; return false; }
    if (!config->lpBinaryPathName
        || !config->lpServiceStartName || _wcsicmp(config->lpServiceStartName, L"LocalSystem") != 0)
        return false;
    const std::wstring command(config->lpBinaryPathName);
    const std::wstring prefix = L"\"" + path + L"\" service run S-1-";
    if (command.size() <= prefix.size() || _wcsnicmp(command.c_str(), prefix.c_str(), prefix.size()) != 0)
        return false;
    return command.find_first_not_of(L"0123456789-", prefix.size()) == std::wstring::npos;
}


}

extern "C" __declspec(dllexport) UINT __stdcall BimeronPreflight(MSIHANDLE session) {
    ActionTrace trace{session};
    sampleActionToken(trace.token);
    const auto report = [&](INSTALLMESSAGE type, const wchar_t *message) {
        log(session, type, (std::wstring(message) + L" | " + trace.summary()).c_str());
    };
    if (!InstallerPreflight::desktopIsClosed()) {
        trace.desktop = {L"refused"};
        report(INSTALLMESSAGE_ERROR,
            L"Bimeron upgrade_deferred: Desktop may still be running. Disconnect the VPN, "
            L"select Quit from the Bimeron tray menu, and run the MSI again.");
        return ERROR_INSTALL_FAILURE;
    }
    trace.desktop = {L"ok"};
    const ServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    trace.manager = manager ? InstallerPreflight::StageResult{L"ok"} : InstallerPreflight::StageResult{L"open_error", GetLastError()};
    if (manager) {
        const ServiceHandle service(OpenServiceW(manager.get(), L"BimeronCore", SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS));
        trace.service = service ? InstallerPreflight::StageResult{L"ok"} : InstallerPreflight::StageResult{L"open_error", GetLastError()};
        if (!service && trace.service.code == ERROR_SERVICE_DOES_NOT_EXIST) {
            log(session, INSTALLMESSAGE_INFO, L"Bimeron preflight: no installed service");
            return ERROR_SUCCESS;
        }
        if (service) {
            SERVICE_STATUS_PROCESS status{};
            DWORD bytes = 0;
            if (QueryServiceStatusEx(service.get(), SC_STATUS_PROCESS_INFO,
                                    reinterpret_cast<BYTE *>(&status), sizeof(status), &bytes)) {
                trace.status = {status.dwProcessId ? L"pid_present" : L"pid_absent", status.dwCurrentState};
                log(session, INSTALLMESSAGE_INFO, status.dwCurrentState == SERVICE_STOPPED
                    ? L"Bimeron preflight: service stopped; VPN cleanup is unverified"
                    : L"Bimeron preflight: service present; VPN idle state is unverified");
                const std::wstring path = standardServicePath();
                trace.registered = {L"path_unavailable"};
                const bool registered = !path.empty() && registeredImageMatches(service.get(), path, trace.registered);
                if (registered) trace.registered = {L"ok"};
                wchar_t level[2]{};
                DWORD length = ARRAYSIZE(level);
                const UINT uiResult = MsiGetPropertyW(session, L"UILevel", level, &length);
                const std::wstring_view uiLevel = uiResult == ERROR_SUCCESS
                    ? std::wstring_view(level, length) : std::wstring_view{};
                trace.ui = {uiLevel == L"2" ? L"2" : uiLevel == L"3" ? L"3" : uiLevel == L"4" ? L"4" :
                            uiLevel == L"5" ? L"5" : L"other_or_unavailable", uiResult};
                const auto readStatus = [&](SERVICE_STATUS_PROCESS &live) {
                    return QueryServiceStatusEx(service.get(), SC_STATUS_PROCESS_INFO,
                        reinterpret_cast<BYTE *>(&live), sizeof(live), &bytes);
                };
#ifdef BIMERON_ACCEPTANCE_RETAINED_SOURCE_SHA256
                if (registered && InstallerPreflight::canRetainRunningCore(path, BIMERON_ACCEPTANCE_RETAINED_SOURCE_SHA256,
                                                                          status, uiLevel, readStatus, uiLevel == L"2" ? L"2" : L"3", &trace.retained)) {
                    report(INSTALLMESSAGE_INFO, L"Bimeron acceptance: verified running SOURCE retained");
                    return ERROR_SUCCESS;
                }
#endif
                if (registered && InstallerPreflight::canRetainBundledCore(path, BIMERON_INSTALLER_CORE_SHA256,
                                                                          status, uiLevel, readStatus)) {
                    log(session, INSTALLMESSAGE_INFO, L"Bimeron preflight: identical Core; retaining the service");
                    return ERROR_SUCCESS;
                }
#ifdef BIMERON_HAS_RETAINED_CORE_INVENTORY
                if (registered && InstallerPreflight::canRetainRunningCore(path, BIMERON_COMPATIBLE_RETAINED_CORE_SHA256,
                                                                           status, uiLevel, readStatus, L"2", &trace.retained)) {
                    log(session, INSTALLMESSAGE_INFO,
                        L"Bimeron core_deferred_admin_required: compatible Core retained; "
                        L"complete Core maintenance separately after the Desktop installation succeeds.");
                    return ERROR_SUCCESS;
                }
#endif
            } else {
                trace.status = {L"query_error", GetLastError()};
            }
        }
    }
    report(INSTALLMESSAGE_ERROR,
        L"Bimeron upgrade_deferred: the installed Core could not be verified as identical. "
        L"Use the approved Core maintenance procedure before retrying this Desktop package.");
    return ERROR_INSTALL_FAILURE;
}

#ifdef BIMERON_MSI_HANDOFF_LAB_ROLLBACK
extern "C" __declspec(dllexport) UINT __stdcall BimeronLabRollback(MSIHANDLE) {
    return ERROR_INSTALL_FAILURE;
}
#endif
