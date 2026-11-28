# Xray JSON subscription sources on Desktop

Track this work in [Desktop issue 103](https://github.com/bimeron/bimeron-desktop/issues/103).

- Use the ordinary Add profile field and file picker for Xray JSON files, ordinary configuration files and HTTPS URLs. Evaluate HTTPS URLs with the existing proxy validator and the subscription URL validator. When both accept a URL, require an explicit Subscription or HTTPS proxy choice. Use the same classification for the clipboard. Typing, pasting and choosing a destination never fetch the URL.
- Use the 4 MiB source limit for Xray JSON files and the 64 KiB limit for ordinary configuration files. Name local imports Xray JSON in the dialog. Keep source URLs and response bodies out of diagnostics.
- Use the XRAY JSON action beside Create in editor to paste and edit multiline JSON. The optional display name is stored separately from the JSON. An object's remarks suggest the name when the name is empty. Validation errors keep the draft open. The same formats are accepted through the ordinary file chooser, a path, or HTTPS. A JSON object is a standalone row with its configured protocols. Every nonempty array goes through group preview, including single-entry arrays. Editor content is stored privately without an external file, and editor groups have no refresh action. Refresh retains the previous group if the response changes from an array to an object.
- With dual Core v1 capability, Core validates entries in mixed arrays. Desktop wraps an object's original UTF-8 bytes in a one-entry array for the Core request, preserving duplicate-key diagnostics. The preview path uses a local outbound shape check. A profile name uses the entry's remarks, with a numbered fallback.
- Show a resizable download dialog with the same progress bar as Core recovery. Use indeterminate progress when the size is unknown and allow cancellation.
- Reject responses over 4 MiB. Allow at most 20 seconds for an HTTPS request. Retain normal TLS verification and reject redirects.
- Show one row per source with its selected profile and its flag, when present, on the second line. A single click selects the row. The selected row exposes Open list and Refresh tool buttons using the same style and visibility rules as the local edit button. Its selection background extends to the list edge beneath both buttons. The bottom Open list action and the arrow open the source list. Double-click and Connect share the connection path, which is gated until Core supports subscription profiles.
- Remove can forget the selected source after the standard confirmation. It does not touch the original file or any active Core session. A running session retains its staged connection record.
- A profile name is display text. The outbound structure supplies the protocol label, and Core must provide the contract for connection eligibility. Selection remains available while the connection interface is unavailable. Show the reason only in the disabled Connect tooltip and preserve the chosen entry when returning to the source row.
- Import confirmation defaults to Yes and Escape cancels. In the nested list, show the configured outbound protocol or protocols and the intended System VPN mode. Ignore Xray utility outbounds and label unknown protocols. Back restores the source row, scroll position and focus.
- Use the normal row height and font weight throughout. Local and nested profiles share an embedded 16 × 11 flag drawn before the title. Recognize leading regional-indicator emoji and two-letter codes with a separator, including EU. Bare whitespace separates uppercase codes only. Suppress matching duplicate prefixes in the displayed name while preserving the original name.
- Refresh validates the response before replacing the in-memory list without a confirmation prompt. A failed read or invalid response preserves the list and selection. Refresh restores the selection only when exactly one entry equals the previously chosen JSON object, including remarks. A missing or ambiguous match clears the selection and prompts the user to choose a profile. Refresh never modifies an active session.

Desktop saves source locations, original payload bytes and explicit selections in a protected versioned index separate from ordinary profiles. Each change commits atomically before it is applied to the UI. A stale writer or failed save preserves existing data. Core validates entries for connection. Use synthetic data for repeatable tests and the two sanitized arrays for local acceptance and import timing.

## Local verification

Run the standard Desktop build and CTest suite. Set `BIMERON_XRAY_BENCHMARK_DIR` to a local directory containing the sanitized `profiles-5.json` and `profiles-40.json` files and run the profile test with verbose output. On Windows, set `QT_FORCE_STDERR_LOGGING=1` to see timing output. Each reported value is the mean of 200 parses from memory and excludes file I/O and UI work.

| Host | 5 entries, 41,824 bytes | 40 entries, 254,378 bytes |
| --- | ---: | ---: |
| Windows x64, Qt 6.8.3 | 199 µs | 1,129 µs |
| Linux amd64 (WSL), Qt 6.4.2 | 136 µs | 690 µs |

The test suite uses synthetic data by default. Set `BIMERON_XRAY_LIST_SCREENSHOT` to a writable PNG path to capture the synthetic nested list from `developer-mode-test`. The embedded atlas uses [flag-icons 7.3.2](https://github.com/lipis/flag-icons/tree/fe15c16e7463d0c66d6c5730e9d0e832438d98e1), rasterized from its 4:3 artwork at 2×. The original MIT license is included in the PNG metadata and in the [asset directory](../../assets/icons/flag-icons.LICENSE).

For a visible Windows comparison, launch with `--visual-check` and set `BIMERON_VISUAL_CHECK_PROFILE_ROOT` to an isolated profiles directory. Place its `profiles.json` index in the parent directory. Distinct preview roots can run side by side.

For a managed loopback HTTPS check, serve a replaceable response file at a `localhost` HTTPS endpoint with a certificate for that hostname. Set `BIMERON_VISUAL_CHECK_LOCAL_CA` to its CA, `BIMERON_XRAY_HTTPS_FIXTURE_URL` to the URL and `BIMERON_XRAY_HTTPS_FIXTURE_BODY` to the served file. Run `developer-mode-test` through CTest. The test changes the response file to check import, refresh, persistence, invalid responses and ambiguous selection. Certificate and hostname verification still apply.

## Core v1 integration gate

The Core v1 coordination contract is `docs/XRAY_JSON.MD` at local Core revision `4bc51ec79b3e8a7a1222f2a6e6952def8fe96887`. That revision supplies the specification. The importer limits the source to 4 MiB, 256 entries and 64 levels of nesting. Enabling Desktop activation requires both the CLI and daemon or service to advertise `xrayJsonSubscription: 1`. The offline `subscription import` command reads the raw array from stdin and returns ordered entries by zero-based index, each carrying either a private runnable record or a stable diagnostic. Desktop consumes runnable records only after validating this response. Local-control v1 `start` takes the absolute record path in `config`. Observe `status.State` and `status.LastError` for the asynchronous result. A started session retains that record across refresh, removal and reconnect. Confirm capability discovery, record access under the service identity, status association, stop and recovery against the Core revision before enabling connection.

For the v1 importer, exit 0 returns a versioned result even when every entry is rejected. Entry diagnostics are `entry_invalid`, `duplicate_key`, `unsupported_xray_feature`, `unresolved_outbound_tag`, and `missing_geodata`. Exit 1 returns a versioned source error: `invalid_arguments`, `source_read_failed`, `invalid_json`, `invalid_source_shape`, `empty_source`, or `source_limit_exceeded`. A diagnostic path is an optional safe JSON pointer relative to the entry. Process failure, unexpected indexes, a malformed response, or an unsupported version must never activate a profile.

The testable Core candidate must route DNS and connectivity probes through the system dial broker, or reject affected configurations before advertising the capability. The WFP fix at `e6f08397` is separate from that candidate.

Preserve the saved group after any source failure or an update with zero usable entries.

## Desktop adapter acceptance

Run `developer-mode-test --xray-candidate` only against an idle, isolated Core test service. It imports a synthetic file, restores the saved selection, starts from a private record and disconnects. A managed traffic harness can set `BIMERON_XRAY_CANDIDATE_SOURCE` to its synthetic mixed array and `BIMERON_XRAY_CANDIDATE_TRAFFIC_DONE` to a fresh marker path. The test disconnects after the harness creates the marker.

For the Linux HTTPS restart check on the same isolated service, use a fresh absolute `XDG_DATA_HOME` and set `BIMERON_XRAY_HTTPS_FIXTURE_URL` to a trusted endpoint serving a mixed array with a runnable second entry. Run `developer-mode-test --xray-candidate-import-https` and let it exit, then run `developer-mode-test --xray-candidate-resume-https` with the same environment. The second process loads the saved source and selection through normal Desktop startup and connects. Count requests on the endpoint to confirm that only the import fetched it.

On Linux and Windows, Connect requires v1 from both the local CLI probe and the authenticated service hello. Core candidate `6842e7effdfaaf9974f867d6f36f4ae3852e4e66` verified protected record access, worker startup, stop and recovery with the Windows LocalSystem service and Linux root daemon. Windows exact-candidate 13-relay balancing and live Linux systemd installer acceptance remain open. Desktop checks mixed input on import and refresh, preserves the saved group on unusable results, reimports the original bytes on Connect, and refuses malformed results. It stages a private content-addressed runnable record before queuing the local-control start. When a session is already running, the subscription controls offer the existing disconnect action before a new start. Source refresh and removal do not replace or delete a staged record.
