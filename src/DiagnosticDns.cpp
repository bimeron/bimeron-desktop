#include "DiagnosticDns.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <windows.h>
#include <windns.h>
#include <wbemidl.h>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;

struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};

struct BStr {
    explicit BStr(const wchar_t *text) : value(SysAllocString(text)) {}
    ~BStr() { SysFreeString(value); }
    BSTR value;
};

// Only return cache hits for this slot. Positive, negative and alias entries count.
bool cachedNames(const QSet<QString> &wanted, QSet<QString> &found, qint64 deadline) {
    Apartment apartment;
    if (FAILED(apartment.result)) return false;
    ComPtr<IWbemLocator> locator;
    if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(locator.GetAddressOf())))) return false;
    const BStr path(L"ROOT\\StandardCimv2");
    ComPtr<IWbemServices> service;
    if (FAILED(locator->ConnectServer(path.value, nullptr, nullptr, nullptr, 0, nullptr, nullptr,
                                      service.GetAddressOf()))) return false;
    if (FAILED(CoSetProxyBlanket(service.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                 RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE))) return false;
    const BStr language(L"WQL"), query(L"SELECT Entry,Name FROM MSFT_DNSClientCache");
    ComPtr<IEnumWbemClassObject> rows;
    if (FAILED(service->ExecQuery(language.value, query.value, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                  nullptr, rows.GetAddressOf()))) return false;
    for (;;) {
        const auto remaining = deadline - QDateTime::currentMSecsSinceEpoch();
        if (remaining <= 0) return false;
        ULONG count = 0;
        ComPtr<IWbemClassObject> row;
        const HRESULT hr = rows->Next(static_cast<LONG>(qMin<qint64>(remaining, 1000)), 1, row.GetAddressOf(), &count);
        if (FAILED(hr) || hr == WBEM_S_TIMEDOUT) return false;
        if (!count) return hr == WBEM_S_FALSE;
        for (const auto *field : {L"Entry", L"Name"}) {
            VARIANT value;
            VariantInit(&value);
            const HRESULT read = row->Get(field, 0, &value, nullptr, nullptr);
            if (SUCCEEDED(read) && value.vt == VT_BSTR) {
                auto name = QString::fromWCharArray(value.bstrVal).toLower();
                if (name.endsWith('.')) name.chop(1);
                if (wanted.contains(name)) found.insert(name);
            }
            VariantClear(&value);
            if (FAILED(read)) return false;
        }
    }
}
}
#endif

QJsonObject DiagnosticDns::measure(const QJsonObject &slot, const QStringList &used) {
    const auto primary = slot.value("catalogue_id").toString();
    QJsonObject result{{"slot_id", slot.value("slot_id")}, {"catalogue_id", primary},
                       {"record_type", "A"}, {"outcome", "missed"}, {"reason", "pool_exhausted"}};
#ifdef Q_OS_WIN
    if (slot.value("record_type") != QJsonValue(QStringLiteral("A"))) return result;
    const auto deadline = QDateTime::fromString(slot.value("deadline").toString(), Qt::ISODateWithMs).toMSecsSinceEpoch();
    QFile file(":/diagnostics/windows-vpn-dns-catalogue-v1.json");
    if (!file.open(QIODevice::ReadOnly)) return result;
    QJsonArray candidates;
    const auto series = QJsonDocument::fromJson(file.readAll()).object().value("slots").toArray();
    for (const auto &entry : series) {
        const auto pair = entry.toObject().value("candidates").toArray();
        if (!pair.isEmpty() && pair.first().toObject().value("id").toString() == primary) {
            candidates = pair;
            break;
        }
    }
    QSet<QString> wanted, cached;
    for (const auto &candidate : candidates) {
        const auto item = candidate.toObject();
        if (!used.contains(item.value("id").toString())) wanted.insert(item.value("name").toString());
    }
    if (wanted.isEmpty()) return result;
    if (!cachedNames(wanted, cached, deadline)) {
        result.insert("reason", "cache_unknown");
        return result;
    }
    for (const auto &candidate : candidates) {
        const auto item = candidate.toObject();
        const QString name = item.value("name").toString();
        if (!wanted.contains(name) || cached.contains(name)) continue;
        if (QDateTime::currentMSecsSinceEpoch() >= deadline) return result;
        result.insert("catalogue_id", item.value("id"));
        QElapsedTimer timer;
        timer.start();
        DNS_RECORDW *records = nullptr;
        const auto fqdn = (name + '.').toStdWString();
        const DNS_STATUS status = DnsQuery_W(fqdn.c_str(), DNS_TYPE_A, DNS_QUERY_STANDARD, nullptr, &records, nullptr);
        QString outcome;
        if (status == ERROR_SUCCESS) {
            outcome = "nodata";
            for (auto *r = records; r; r = r->pNext)
                if (r->wType == DNS_TYPE_A && r->Flags.S.Section == DnsSectionAnswer) outcome = "address";
        } else if (status == DNS_INFO_NO_RECORDS) outcome = "nodata";
        else if (status == DNS_ERROR_RCODE_NAME_ERROR) outcome = "nxdomain";
        else if (status == ERROR_TIMEOUT || status == WSAETIMEDOUT) outcome = "timeout";
        else outcome = "error";
        if (records) DnsRecordListFree(records, DnsFreeRecordList);
        result.remove("reason");
        result.insert("outcome", outcome);
        result.insert("elapsed_ms", timer.elapsed());
        return result;
    }
    if (cached.size() == candidates.size()) result.insert("reason", "all_cached");
#else
    Q_UNUSED(used);
#endif
    return result;
}
