#include "InstallerCore.h"
#include "../packaging/windows/msi-handoff-outcome.h"
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include "../packaging/windows/installer-preflight-digest.h"
#include "../packaging/windows/installer-preflight-process.h"
#include "../packaging/windows/msi-handoff-lab-ack.h"
#include "../packaging/windows/msi-launch.h"
#include <QDir>
#include <QThread>
#include "../src/HeldStagedMsi.h"
#endif
int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
#ifdef Q_OS_WIN
    const QByteArray rename = QStringLiteral("*1\\??\\C:\\Windows\\appcompat\\Programs\\Amcache.hve.tmp").toUtf8()
                            + '\0' + "*1!\\??\\C:\\Windows\\appcompat\\Programs\\Amcache.hve" + QByteArray(2, '\0');
    QByteArray raw;
    for (char c : rename) { raw.append(c); raw.append('\0'); }
    const auto clear = [&](LSTATUS status, DWORD type, DWORD size) {
        return MsiHandoff::managedRenameClear(status, type, reinterpret_cast<const BYTE *>(raw.constData()), size);
    };
    const DWORD size = DWORD(raw.size());
    if (!clear(ERROR_SUCCESS, REG_MULTI_SZ, size) || !clear(ERROR_FILE_NOT_FOUND, 0, 0)
        || clear(ERROR_ACCESS_DENIED, REG_MULTI_SZ, size) || clear(ERROR_MORE_DATA, REG_MULTI_SZ, size)
        || clear(ERROR_SUCCESS, REG_SZ, size) || clear(ERROR_SUCCESS, REG_MULTI_SZ, size - 2)
        || clear(ERROR_SUCCESS, REG_MULTI_SZ, size + 2)) return 90;
    raw[0] = 'x';
    if (clear(ERROR_SUCCESS, REG_MULTI_SZ, size)) return 91;
    if (app.arguments().contains("--fake-delayed-terminal")) {
        const int decision = std::getchar();
        return decision == 'x' ? 0 : decision == 'f' ? 1603 : 1;
    }
    if (app.arguments().contains("--fake-desktop-process")) {
        QThread::sleep(10);
        return 0;
    }
#endif
    if(app.arguments().contains("--fake-failure")) return 7;
    if(app.arguments().contains("--fake-version")) {
        printf("{\"version\":\"0.2.0-beta.1\"}"); return 0;
    }
    using MsiHandoff::Outcome;
    using MsiHandoff::select;
    if (select(std::nullopt, false, true, false, true) != Outcome::Waiting ||
        select(0, false, true, false, true) != Outcome::LaunchNew ||
        select(0, false, true, false, false) != Outcome::Recovery ||
        select(1603, true, false, false, false) != Outcome::LaunchOld ||
        select(1603, false, true, false, true) != Outcome::Recovery ||
        select(0, true, true, false, false) != Outcome::Recovery ||
        select(0, false, true, true, true) != Outcome::Recovery ||
        select(3010, false, true, false, true) != Outcome::WaitForReboot ||
        select(1641, false, true, true, true) != Outcome::WaitForReboot) return 26;
    using MsiHandoff::MsiResult;
    using MsiHandoff::terminalResult;
    if (terminalResult(1603, true, true, false) != MsiResult::Failure ||
        terminalResult(0, true, true, false) != MsiResult::Success ||
        terminalResult(0, false, true, false) != MsiResult::Unverifiable ||
        terminalResult(0, true, true, true) != MsiResult::Unverifiable ||
        terminalResult(3010, true, true, false) != MsiResult::Unverifiable ||
        terminalResult(1641, true, true, false) != MsiResult::Unverifiable ||
        terminalResult(std::nullopt, true, true, false) != MsiResult::Unverifiable) return 27;
    using InstallerCore::older;
    const QString h1(64, 'a'), h2(64, 'b'), r1(40, 'a'), r2(40, 'b');
    const struct {QString a,b,r,s; bool differs;} identities[]={
        {h1,h2,r1,r1,true}, {h1,h1,r1,r2,false},
        {{},h2,r1,r2,true}, {{},h2,r1,r1,false},
        {{},h2,"unknown",r2,false}, {{},h2,r1,{},false},
        {{},h2,"abcdef0",r2,false}, {h1.toUpper(),h1,r1,r2,false}};
    for (const auto &id:identities) {
        const bool differs=InstallerCore::differentBuild(id.a,id.b,id.r,id.s);
        if(differs!=id.differs) return 10;
        for (const auto &v:QStringList{"0.3.0","0.4.0","0.5.0","unknown",""}) {
            int count=0;
            if(InstallerCore::serviceDecision(true,v,"0.4.0",[&]{++count;return false;},differs)!=0)
                return 11;
            if(count!=int(v=="0.3.0" || (v=="0.4.0" && differs))) return 12;
            InstallerCore::serviceDecision(false,v,"0.4.0",[&]{++count;},differs);
            if(count!=int(v=="0.3.0" || (v=="0.4.0" && differs))) return 13;
        }
    }
    if(InstallerCore::shouldUpdate("0.4.0","invalid",true) ||
       !InstallerCore::shouldUpdate("0.4.0-beta.1","0.4.0-beta.1",true) ||
       InstallerCore::shouldUpdate("0.4.0-beta.2","0.4.0-beta.1",true) ||
       !InstallerCore::shouldUpdate("0.4.0+one","0.4.0+two",true)) return 14;
    QTemporaryDir dir;
    QFile fixture(dir.filePath("core"));
    if(!fixture.open(QIODevice::WriteOnly) || fixture.write("abc")!=3) return 15;
    fixture.close();
    if(InstallerCore::digest(fixture.fileName())!="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" ||
       !InstallerCore::digest(dir.filePath("missing")).isEmpty()) return 16;
#ifdef Q_OS_WIN
    // Exercise the actual native preflight digest check without querying or
    // changing any service registration on the test host.
    constexpr auto pinned = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const auto native = QDir::toNativeSeparators(fixture.fileName()).toStdWString();
    {
        const auto pinnedFile = InstallerPreflight::openPinnedFile(native, pinned);
        if (!pinnedFile || fixture.open(QIODevice::Append)) return 17;
    }
    using InstallerPreflight::canRetainRunningCore;
    SERVICE_STATUS_PROCESS live{};
    live.dwProcessId = GetCurrentProcessId();
    live.dwCurrentState = SERVICE_RUNNING;
    const auto self = app.applicationFilePath();
    const auto selfPath = QDir::toNativeSeparators(self).toStdWString();
    const auto selfHash = InstallerCore::digest(self).toStdString();
    const auto stable = [&](SERVICE_STATUS_PROCESS &result) { result = live; return true; };
    const auto changed = [&](SERVICE_STATUS_PROCESS &result) { result = live; ++result.dwProcessId; return true; };
    InstallerPreflight::RunningTrace goodTrace, badTrace;
    if (!canRetainRunningCore(selfPath, selfHash, live, L"3", stable, L"3", &goodTrace)
        || std::wstring_view(goodTrace.mapping.stage) != L"class44" || goodTrace.mapping.code != 0
        || goodTrace.live.code != WAIT_TIMEOUT
        || canRetainRunningCore(selfPath, std::string(64, '0'), live, L"3", stable, L"3", &badTrace)
        || std::wstring_view(badTrace.digest.stage) != L"mismatch"
        || std::wstring_view(badTrace.mapping.stage) != L"not_run"
        || std::wstring_view(badTrace.live.stage) != L"not_run") return 92;
    if (!canRetainRunningCore(selfPath, selfHash, live, L"2", stable)
        || !canRetainRunningCore(selfPath, selfHash, live, L"3", stable, L"3")
        || canRetainRunningCore(selfPath, selfHash, live, L"2", stable, L"3")
        || canRetainRunningCore(native, pinned, live, L"3", stable, L"3")
        || canRetainRunningCore(selfPath, selfHash, live, L"3", changed, L"3")
        || canRetainRunningCore(native, pinned, live, L"2", stable)
        || canRetainRunningCore(selfPath, selfHash, live, L"2", changed)
        || canRetainRunningCore(selfPath, selfHash, live, L"2", [](auto &) { return false; })
        || canRetainRunningCore(selfPath, selfHash, live, L"5", stable)) return 36;
    using InstallerPreflight::canRetainBundledCore;
    if (!canRetainBundledCore(selfPath, selfHash, live, L"2", stable)
        || canRetainBundledCore(native, pinned, live, L"2", stable)
        || canRetainBundledCore(selfPath, selfHash, live, L"", stable)
        || canRetainBundledCore(selfPath, selfHash, live, L"2", changed)) return 46;
    for (const DWORD state : {SERVICE_STOPPED, SERVICE_STOP_PENDING}) {
        live.dwCurrentState = state;
        if (canRetainRunningCore(selfPath, selfHash, live, L"2", stable)) return 45;
    }
    live.dwCurrentState = SERVICE_RUNNING;
    SERVICE_STATUS_PROCESS stopped{};
    stopped.dwCurrentState = SERVICE_STOPPED;
    const auto staysStopped = [&](SERVICE_STATUS_PROCESS &result) { result = stopped; return true; };
    if (!canRetainBundledCore(selfPath, selfHash, stopped, L"2", staysStopped)
        || canRetainBundledCore(selfPath, selfHash, stopped, L"2", stable)
        || canRetainBundledCore(selfPath, selfHash, live, L"2", staysStopped)) return 47;
    for (const DWORD state : {SERVICE_START_PENDING, SERVICE_STOP_PENDING, SERVICE_PAUSED,
                              SERVICE_PAUSE_PENDING, SERVICE_CONTINUE_PENDING}) {
        auto transitional = stopped;
        transitional.dwCurrentState = state;
        if (canRetainBundledCore(selfPath, selfHash, transitional, L"2", stable)) return 48;
    }
    // Replace the name of a hard link to the running image with a byte-identical
    // copy. The configured path and digest stay constant; the file object changes.
    QTemporaryDir links(QFileInfo(self).absolutePath() + "/retained-image-XXXXXX");
    if (!links.isValid() || !QDir(links.path()).mkdir("slot")) return 41;
    const QString replacement = links.filePath("slot/replacement.exe");
    const auto alias = QDir::toNativeSeparators(replacement).toStdWString();
    if (!CreateHardLinkW(alias.c_str(), selfPath.c_str(), nullptr)) return 42;
    if (!canRetainRunningCore(alias, selfHash, live, L"2", stable)) return 43;
    if (!QDir(links.path()).rename("slot", "previous") || !QDir(links.path()).mkdir("slot")) return 44;
    if (!QFile::copy(self, replacement) || canRetainRunningCore(alias, selfHash, live, L"2", stable)
        || canRetainBundledCore(alias, selfHash, live, L"2", stable)) return 37;
    HANDLE restricted = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &restricted,
                         SYNCHRONIZE, FALSE, 0)) return 38;
    InstallerPreflight::FileHandle limited(restricted);
    const auto ownImage = InstallerPreflight::openPinnedFile(selfPath, selfHash, GENERIC_READ | FILE_EXECUTE);
    if (!ownImage || InstallerPreflight::processMapsFile(limited.get(), ownImage.get())) return 39;
    {
        auto source = InstallerPreflight::openPinnedFile(native, pinned);
        if (!source) return 45;
        const auto descriptor = HeldStagedMsi::identity(source.get(), QString::fromLatin1(pinned));
        auto held = HeldStagedMsi::open(QString::fromStdWString(native), descriptor);
        if (!held.file) return 46;
        const QString other = dir.filePath("other.msi");
        if (!QFile::copy(QString::fromStdWString(native), other) ||
            HeldStagedMsi::open(QDir::toNativeSeparators(other), descriptor).file) return 47;
        int launches = 0;
        auto observe = [&](const QString &, HANDLE) {
            QProcess child;
            child.start(app.applicationFilePath(), {"--fake-delayed-terminal"});
            if (!child.waitForStarted(3000)) return false;
            ++launches;
            if (child.write("f", 1) != 1) return false;
            child.closeWriteChannel();
            return child.waitForFinished(3000) && child.exitCode() == 1603;
        };
        if (held.launchOnce(QDir::toNativeSeparators(other), descriptor, observe) || launches ||
            held.launchOnce(QString::fromStdWString(native), descriptor, observe)) return 48;
        auto valid = HeldStagedMsi::open(QString::fromStdWString(native), descriptor);
        if (!valid.launchOnce(QString::fromStdWString(native), descriptor, observe) || launches != 1 ||
            valid.launchOnce(QString::fromStdWString(native), descriptor, observe)) return 49;
    }
    if (!InstallerPreflight::matchesPinnedDigest(native, pinned)) return 30;
    if (InstallerPreflight::matchesPinnedDigest(native, "") ||
        InstallerPreflight::matchesPinnedDigest(native, "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD") ||
        InstallerPreflight::matchesPinnedDigest(QDir::toNativeSeparators(dir.filePath("missing")).toStdWString(), pinned) ||
        InstallerPreflight::matchesPinnedDigest(QDir::toNativeSeparators(dir.path()).toStdWString(), pinned))
        return 18;
    if (!fixture.open(QIODevice::Append) || fixture.write("d") != 1) return 19;
    fixture.close();
    if (InstallerPreflight::matchesPinnedDigest(native, pinned)) return 20;
    if (!fixture.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 21;
    fixture.close();
    if (InstallerPreflight::matchesPinnedDigest(native, pinned)) return 22;
    const QString fakeDesktop = dir.filePath("bimeron-desktop.exe");
    if (!QFile::copy(app.applicationFilePath(), fakeDesktop)) return 23;
    QProcess process;
    process.start(fakeDesktop, {"--fake-desktop-process"});
    if (!process.waitForStarted(3000)) return 24;
    const bool refusedWhileRunning = !InstallerPreflight::desktopIsClosed()
        && process.state() == QProcess::Running;
    live.dwProcessId = static_cast<DWORD>(process.processId());
    const auto childPath = QDir::toNativeSeparators(fakeDesktop).toStdWString();
    if (canRetainRunningCore(childPath, selfHash, live, L"2", [&](SERVICE_STATUS_PROCESS &result) {
            result = live;
            process.kill();
            process.waitForFinished();
            // Even a stale/recycled matching numeric PID cannot revive the original handle.
            return true;
        })) return 40;

    if (!refusedWhileRunning) return 25;

    // A registration that looks ready during an installer invocation must not
    // authorize a launch until the retained client process handle is signaled.
    for (const char decision : {'x', 'f'}) {
        QProcess delayed;
        delayed.start(app.applicationFilePath(), {"--fake-delayed-terminal"});
        if (!delayed.waitForStarted(3000)) return 27;
        const InstallerPreflight::FileHandle client(OpenProcess(
            SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(delayed.processId())));
        if (!client || select(MsiHandoff::observedExit(client.get()), false, true, false, true) != Outcome::Waiting)
            return 28;
        if (delayed.write(&decision, 1) != 1) return 29;
        delayed.closeWriteChannel();
        if (!delayed.waitForFinished(3000)) return 29;
        const auto exit = MsiHandoff::observedExit(client.get());
        const DWORD expectedExit = decision == 'f' ? 1603 : 0;
        if (exit != expectedExit || terminalResult(exit, true, true, false) !=
            (decision == 'f' ? MsiResult::Failure : MsiResult::Success)) return 29;
    }

    const InstallerPreflight::FileHandle ready(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    HANDLE acknowledgement = nullptr;
    if (!ready || WaitForSingleObject(ready.get(), 0) != WAIT_TIMEOUT
        || !DuplicateHandle(GetCurrentProcess(), ready.get(), GetCurrentProcess(), &acknowledgement,
                            0, FALSE, DUPLICATE_SAME_ACCESS))
        return 31;
    if (MsiHandoff::signalLabReady(QString::number(quintptr(acknowledgement))) != 0
        || WaitForSingleObject(ready.get(), 0) != WAIT_OBJECT_0
        || WaitForSingleObject(ready.get(), 0) != WAIT_TIMEOUT)
        return 32;
#endif
    const struct {const char *a,*b;bool want;} cases[]={
        {"0.2.0-beta.1","0.4.0-beta.1",true},
        {"0.4.0-beta.1","0.4.0",true},
        {"0.4.0","0.4.0-beta.1",false},
        {"0.4.0-beta.1","0.4.0-beta.1",false},
        {"unknown","0.4.0",false},{"","0.4.0",false},
        {"1.0.0-beta.2","1.0.0-beta.10",true},
        {"1.0.0-01","1.0.0",false},{"01.0.0","2.0.0",false},
        {"1.0.0+build","1.0.0+other",false},
        {"1.0.0-alpha","1.0.0-alpha.1",true}};
    for(auto c:cases) if(older(c.a,c.b)!=c.want) return 1;
    int calls=0;
    for (auto c:cases) {
        int before=calls;
        if (InstallerCore::serviceDecision(true,c.a,c.b,[&]{++calls; return false;}) != 0) return 2;
        if(calls-before != int(c.want)) return 3;
    }
    int before=calls;
    if(InstallerCore::serviceDecision(false,"0.1.0","0.4.0",[&]{++calls;return true;}) != 0 || calls!=before) return 4;
    QByteArray output;
    if(!InstallerCore::run(app.applicationFilePath(),{"--fake-version"},output) ||
       QJsonDocument::fromJson(output).object().value("version").toString()!="0.2.0-beta.1") return 5;
    bool failed=false;
    if(InstallerCore::serviceDecision(true,"0.2.0","0.4.0",[&]{
        failed=!InstallerCore::run(app.applicationFilePath(),{"--fake-failure"},output);
    })!=0 || !failed) return 6;
    return 0;
}
