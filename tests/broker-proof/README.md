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

## Offline full-contract acceptance

The separate contract test never launches a broker, connects to a service
or sends a recovery command. Use simulated SCM observations and a private
read-only repair connection. Both fresh hellos must agree with the consent
and advertise both contracts. Accept one bounded reply for the original
request, process, open file, uninterrupted channel and unchanged identity
only while the journal is clear and claimed. Refuse stale, malformed,
duplicate, missing, expired or incompatible evidence without retry.
Exercise a Go-serialized success frame independently of the OS fixture.
Do not enable the capability in the installed application.

The `verify_recovery_broker` request includes the system recovery identity,
instance, fresh nonce and request ID. The reply binds these to the launch
PID, volume and file ID. Both frames use version 1 and one terminating LF.
Limits including LF are 1024 bytes for the request and 256 KiB for the reply.
The six-second deadline covers one attempt. A failed or lost reply consumes it.

To compare against the synthetic Go serializer fixtures, pass the two files
to the standalone test. This compares the request as a JSON object and
checks the unmodified success frame against the fixture's known process,
file and consent. The fixture uses PID 4321 and synthetic data only.

```powershell
build/proof-check/Release/proof-contract-test.exe "$fixtures/request.jsonl" "$fixtures/success.jsonl"
```

## Installed read-only verification

Use only the opt-in Core that accepts EOF and no repair data in its v3 mode.
Run the separate GUI with `--verify` from the limited owner's session. The
default answer is No. Verify the fresh system identity before and after the
dialog. If the generation changes while the dialog is open, Yes must result
in `generation_changed`, exit 1 and no UAC or broker launch. Cancellation
must also stop before UAC. For an unchanged generation, require the same
installed SCM service and file, valid owner proof, one read-only repair
connection and a successful broker exit after EOF. The probe never requests
removal of protection. Compare independent network observations before and
after each run.
