# Windows broker image experiment

This standalone test checks the installed service's ability to verify a live
elevated broker. It has no install target and is not part of the Desktop build.
Use only a disposable Windows clone and a paired diagnostic Core. Do not run
the live cases against a workstation service. Never distribute the test MSI.

The limited GUI must authenticate the installed service, lock and hash the
registered broker before UAC, then hold the launch handle and the same repair
connection throughout a single proof request. The positive case requires a
live matching pipe peer, successful image mapping and identical volume and
file IDs. The negative case requires a separately locked, byte-identical copy
with a different file ID and an explicit service image mismatch. A local
refusal, timeout or lost response does not prove a negative case. Neither
case writes a repair frame or authorizes recovery.

## Offline check

Use the reviewed SHA-256 of the paired Windows amd64 Core built with the
`brokerproof` tag. The test target uses a 32-digit hexadecimal request ID
for this strict diagnostic protocol. The ordinary client build is unchanged.

```powershell
cmake -S tests/broker-proof -B build/proof-check -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64 "-DBROKER_SHA256=$pin"
cmake --build build/proof-check --config Release
$env:PATH = "C:/Qt/6.8.3/msvc2022_64/bin;$env:PATH"
ctest --test-dir build/proof-check -C Release --output-on-failure
```

The offline case uses a private socket and temporary copy of its own image.
It never contacts SCM, launches a broker or requests elevation.

## Clone only

Use the test MSI to register the protected installation under Program Files.
Keep the probe with its Qt runtime in a separate protected directory. Prepare
the service owner through the normal installation workflow before measuring.
Do not edit ownership, ACLs or UAC policy. Record the service and network
baseline. Run each authorized case from the limited owner's interactive
session with normal UAC and capture stdout and exit status.

* `broker-proof-test.exe --installed` requires a positive mapping and matching
  IDs for the registered `repair/bimeron-repair.exe`.
* For `broker-proof-test.exe --copy`, the operator first creates a separate
  protected copy named `repair/bimeron-repair-copy.exe` next to the original.
  Keep the registration unchanged. Both files must match the pin. The service
  must reject the different file with `image_mismatch`.

Both require `passed=true`, matching launch, pipe and service PIDs,
`read_only_pipe=true`, `peer_still_live=true` and exit code zero from both
processes. The tagged broker only succeeds after reading EOF without bytes.
Verify that service and network state are unchanged. Record the proof time
separately from UAC and initial hello. Never infer recovery success from this
test. No repair or recovery command is available in this probe.
