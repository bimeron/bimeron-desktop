#pragma once

#include <optional>

#ifdef _WIN32
#include <windows.h>
#endif

namespace MsiHandoff {
enum class Outcome { Waiting, LaunchNew, LaunchOld, WaitForReboot, Recovery };

#ifdef _WIN32
inline std::optional<unsigned long> observedExit(HANDLE process) {
    DWORD code = 0;
    if (!process || WaitForSingleObject(process, 0) != WAIT_OBJECT_0 || !GetExitCodeProcess(process, &code))
        return std::nullopt;
    return code;
}
#endif

enum class MsiResult { Success, Failure, Unverifiable };

inline MsiResult terminalResult(std::optional<unsigned long> exit, bool oldAbsent, bool newVerified, bool rebootPending) {
    if (!exit || *exit == 1641 || *exit == 3010) return MsiResult::Unverifiable;
    if (*exit != 0) return MsiResult::Failure;
    return !rebootPending && oldAbsent && newVerified ? MsiResult::Success : MsiResult::Unverifiable;
}

inline Outcome select(std::optional<unsigned long> terminalExit, bool oldVerified, bool newVerified, bool rebootPending, bool oldAbsent) {
    if (!terminalExit) return Outcome::Waiting;
    if (*terminalExit == 3010 || *terminalExit == 1641) return Outcome::WaitForReboot;
    if (rebootPending || oldVerified == newVerified) return Outcome::Recovery;
    if (terminalResult(terminalExit, oldAbsent, newVerified, rebootPending) == MsiResult::Success) return Outcome::LaunchNew;
    if (*terminalExit != 0 && oldVerified) return Outcome::LaunchOld;
    return Outcome::Recovery;
}
}
