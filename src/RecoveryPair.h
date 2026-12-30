#pragma once

#include "ControlServerIdentity.h"
#include "PinnedRepairImage.h"
#include "RegisteredBroker.h"

namespace BrokerProof {
// This pin is intentionally independent of the embedded fallback and of
// diagnostic builds. No recovery-capable pair is approved by default.
inline QByteArray recoveryPairPin() {
#if defined(BIMERON_EXPERIMENTAL_RECOVERY_PROOF) && defined(BIMERON_RECOVERY_PAIR_SHA256) && defined(BIMERON_GUARDED_BROKER_SHA256)
    const QByteArray pin(BIMERON_RECOVERY_PAIR_SHA256);
    if (ControlServerIdentity::lowerHex(QString::fromLatin1(pin), 64)
        && pin == QByteArray(BIMERON_GUARDED_BROKER_SHA256).toLower()) return pin;
#endif
    return {};
}

inline bool matchesRegistration(const QUERY_SERVICE_CONFIGW &config, const QString &path, const QString &owner) {
    return config.dwServiceType == SERVICE_WIN32_OWN_PROCESS && config.dwStartType != SERVICE_DISABLED
        && config.lpServiceStartName && !_wcsicmp(config.lpServiceStartName, L"LocalSystem")
        && config.lpBinaryPathName && !owner.isEmpty()
        && QString::fromWCharArray(config.lpBinaryPathName).compare(
            '"' + QDir::toNativeSeparators(path) + "\" service run " + owner, Qt::CaseInsensitive) == 0;
}

inline PinnedRepairImage::Handle verifiedService(ControlServerIdentity::PipeObservation service) {
    const auto pin = recoveryPairPin();
    if (pin.isEmpty()) return {};
    wchar_t *root = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &root))) return {};
    const auto path = QDir::fromNativeSeparators(QString::fromWCharArray(root)) + "/Bimeron Core/bimeron.exe";
    CoTaskMemFree(root);
    if (!TrustedCore::protectedExecutable(path)) return {};
    auto locked = PinnedRepairImage::open(path, pin);
    if (!locked) return {};
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return {};
    SC_HANDLE handle = OpenServiceW(manager, L"BimeronCore", SERVICE_QUERY_CONFIG);
    CloseServiceHandle(manager);
    if (!handle) return {};
    alignas(QUERY_SERVICE_CONFIGW) BYTE buffer[8192]{};
    auto config = reinterpret_cast<QUERY_SERVICE_CONFIGW *>(buffer);
    DWORD size = 0;
    const bool ok = QueryServiceConfigW(handle, config, sizeof(buffer), &size);
    CloseServiceHandle(handle);
    if (!ok || !matchesRegistration(*config, path, ControlServerIdentity::currentUserSid())) return {};
    const auto expected = service.serviceProcess;
    ControlServerIdentity::queryService(&service);
    if (!expected || ControlServerIdentity::serviceTrust(service, expected) != ControlServerIdentity::ServiceTrust::Trusted)
        return {};
    return locked;
}
}
