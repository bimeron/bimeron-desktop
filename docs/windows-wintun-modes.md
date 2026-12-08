# Windows VPN adapter modes

The **TUN adapter creation** setting applies to profiles that use Wintun on Windows.

| Mode | When Core creates the adapter | What happens on disconnect |
| --- | --- | --- |
| At service startup | When the service starts | Core keeps it until the service stops |
| On first connection | When a connection first needs it | Core keeps it until the service stops |
| On every connection | When each tunnel starts | Core releases it |

An updated Core with no saved choice uses **At service startup**, including
after an upgrade. Core saves the choice, so it survives a service restart. A change
during an active tunnel applies to the next connection. An older Core shows
its effective mode, **On every connection**, as read-only.

The radio buttons live in the **Bimeron service** card in Settings. The first
two modes reuse the adapter when switching Wintun profiles. The last mode
removes it on disconnect. Desktop reads
the saved mode with `get_wintun_adapter_mode` after `hello` advertises
`capabilities.wintun_adapter_modes: 1`. It sends `set_wintun_adapter_mode`
only on explicit selection. Both commands use the standard response envelope
and return `wintun_adapter_mode` on success. A rejected or ambiguous save is
reported and followed by a fresh read. Desktop keeps no local copy of the
preference across restarts.

## Resetting the adapter

The service card shows whether the TUN adapter is absent, idle, active, or
busy. **Reset TUN adapter…** is available when Core reports an idle or active
adapter. Both states require confirmation. Resetting an active adapter also
disconnects the VPN. Cancel is the default and
Escape closes the confirmation without sending a reset. Core creates a new
adapter at the next connection and preserves the selected creation mode.

Desktop reads adapter state through `get_wintun_adapter_status` after Core
advertises `capabilities.wintun_adapter_reset: 1`. It sends the token observed
before confirmation in `reset_wintun_adapter`. If the adapter or session has
changed, Core rejects the token. Desktop rereads the adapter state after a
reset. A single line shows the current state, progress, or the last error.
The error stays visible after a refresh. The full text is available to
assistive technology and in the tooltip. Regular VPN status continues on
its own control connection.

## Build and package

Run the Windows x64 development build and tests from PowerShell.

```powershell
cmake --preset windows-amd64-release -DBIMERON_REQUIRE_CORE=OFF -DBIMERON_REQUIRE_PYTHON_TESTS=ON
cmake --build --preset windows-amd64-release
ctest --test-dir build/windows-amd64 -C Release --output-on-failure --timeout 60
```

Use the `windows-arm64-release` preset and `build/windows-arm64` for the ARM64
build. Run its tests on ARM64 Windows. `./scripts/package-all.ps1 -WindowsOnly`
builds both MSI packages with the pinned release Core. For an integration MSI
with an unpublished Core, follow the verified candidate procedure in
[Building one configuration](build-and-packaging.md#building-one-configuration).
Use the complete target Core payload and pass its reviewed `bimeron.exe` and
SHA-256 as the repair broker inputs. The release MSI preflight uses the pinned
Core executable hash. Installer upgrade acceptance requires an MSI built with
the final reviewed release pins.

## Windows acceptance checks

1. Upgrade from a build without the setting. Check that a compatible Core
   displays **At service startup** and that an older Core shows its read-only mode.
   Stop the service and check that all three options are disabled and unselected.
2. Select each mode in turn. Restart Desktop and then Core to verify that the
   selected mode persists. Repeat with both English and Russian UI text and
   verify at the minimum supported window size that Tab enters and exits the
   group, the arrow keys move between modes, and Space selects the focused mode.
3. Start a Wintun tunnel and select a different mode. Check that the active
   tunnel remains connected and that the next connection uses the new mode.
4. Reject a save or interrupt its reply using a test Core. Check that Desktop
   reports the failure and recovers the mode reported by Core on refresh.
5. For each mode, check first connection, switching between profiles A and B,
   disconnect, connection failure, and service restart. Use profiles with
   different interface names and MTUs. Check adapter reuse or release, cleanup
   of VPN addresses, DNS and routes, and kill switch behavior. Measure first
   connection and profile switching from activation to the first successful
   request through the VPN on the same profiles.
