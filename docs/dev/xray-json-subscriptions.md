# Xray JSON subscription sources on Desktop

Track this work in [Desktop issue 103](https://github.com/bimeron/bimeron-desktop/issues/103).

- Use the ordinary Add profile field and file picker for Xray JSON files, ordinary configuration files and HTTPS URLs. Evaluate HTTPS URLs with the existing proxy validator and the subscription URL validator. When both accept a URL, require an explicit Subscription or HTTPS proxy choice. Use the same classification for the clipboard. Typing, pasting and choosing a destination never fetch the URL.
- Use the 4 MiB source limit for Xray JSON files and the 64 KiB limit for ordinary configuration files. Name local imports Xray JSON in the dialog. The file picker accepts .json and .jsonc. Keep source URLs and response bodies out of diagnostics.
- Use the XRAY JSON action beside Create in editor to paste and edit multiline JSON. The optional display name is stored separately from the JSON. An object's remarks suggest the name when the name is empty. Validation errors keep the draft open. The same formats are accepted through the ordinary file chooser, a path, or HTTPS. A JSON object is a standalone row with its configured protocols. Every nonempty array goes through group preview, including single-entry arrays. Editor content is stored privately without an external file, and editor groups have no refresh action. Refresh retains the previous group if the response changes from an array to an object.
- The editor and file picker share outbound validation. Local checks require a proxy outbound and the basic endpoint and credentials for known configurations. Utility-only entries, missing protocols and incomplete known outbound settings are rejected. Unknown protocols are left to Core. A legacy v1 CLI validates strict JSON, with an array wrapper for a standalone object. Mixed results retain their original indexes and show rejected entries with safe codes. Sources with zero usable entries are rejected. Previously saved entries keep their original content.
- Show a resizable download dialog with the same progress bar as Core recovery. Use indeterminate progress when the size is unknown and allow cancellation.
- Reject responses over 4 MiB. Allow 20 seconds for the whole HTTPS download, including consent. Follow at most five HTTPS redirects with normal certificate verification, without credentials, fragments, cookies or Referer. Relative redirects resolve against the current response. A different host or effective port requires explicit consent for that hop before contacting it. The prompt displays only the two origins.
- Show one row per source with its selected profile and its flag, when present, on the second line. A single click selects the row. The selected row exposes Open list and Refresh tool buttons using the same style and visibility rules as the local edit button. Both lines elide before the first visible button, and the selection background extends to the list edge beneath the buttons. The bottom Open list action and the arrow open the source list. Double-click and Connect share the connection path, which is gated until Core supports subscription profiles.
- Remove can forget the selected source after the standard confirmation. It does not touch the original file or any active Core session. A running session retains its staged connection record.
- A profile name is display text. The outbound structure supplies the protocol label, and Core must provide the contract for connection eligibility. Selection remains available while the connection interface is unavailable. Show the reason only in the disabled Connect tooltip and preserve the chosen entry when returning to the source row.
- Import confirmation defaults to Yes and Escape cancels. After confirmation, focus the new group in the main profile list and scroll it into view. Open list enters the group. A fixed header inside the list frame shows the group name, eliding it when needed. In the nested list, show the configured outbound protocol or protocols and the intended System VPN mode. Ignore Xray utility outbounds and label unknown protocols. Back restores the source row, scroll position and focus.
- Use the normal row height and font weight throughout. Profile rows, the selected-profile summary and group titles share the embedded 16 × 11 flags. Extract the first emoji only when it is a supported flag, including EU. Profiles also recognize percent-encoded UTF-8 flag tokens. Group titles recognize literal flags. Preserve letters, later emoji and the stored name.
- On Ubuntu Jammy with Qt 6.2.4 and on newer Qt, keycaps and characters with the Unicode Emoji_Presentation or Extended_Pictographic property count when finding the first emoji. A preceding emoji or an unsupported first flag leaves the display name intact.
- The ordinary Bimeron configuration editor renders supported flag emoji inline in the editable name field and shows encoded spaces in that name as spaces. The Raw tab retains the original Name. Saving from the form or Raw puts one blank line between sections and removes blank lines inside sections, preserving nonblank content and an unchanged Name. Flags are editable as a single character and copy as Unicode. The Mode field shows the saved VPN or proxy mode even when unavailable, and only offers supported changes.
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

### Source syntax capability

A CLI that advertises both `xrayJsonSubscription: 1` and `xrayJsonSourceSyntax: 1` accepts the original UTF-8 object or array on stdin for offline `subscription preview` and `subscription import`. Core owns the syntax and accepts comments outside strings and a single trailing comma after a real field or element. The rule is independent of the file extension. The raw input is limited to 4 MiB. Desktop bounds the preview response separately to account for JSON escaping.

Preview v1 provides the original shape, normalized strict JSON and indexed diagnostics. Desktop renders entries from the normalized projection while preserving Core diagnostics such as `duplicate_key`. Original bytes and any normalized projection needed to reopen the source stay in the private store. Start passes the original bytes to the new importer. Legacy v1 retains the strict array contract, so previously stored JSONC needs a syntax-capable CLI to connect. The existing daemon capability and release gates still apply.

Run CTest with `BIMERON_XRAY_JSONC_CORE` set to the checksum-verified syntax-capable CLI to exercise the editor, ordinary file input, duplicate diagnostics and private storage. Optionally set `BIMERON_XRAY_STRICT_CORE` to a verified legacy v1 CLI to exercise the original importer. Run `developer-mode-test --visual-check --xray-jsonc-candidate` for only this offline scenario.

To verify the packaged Core and GeoSite layout against the sanitized 5/40 inputs,
run `developer-mode-test --visual-check --xray-packaged-import` with
`BIMERON_XRAY_JSONC_CORE` pointing to the installed CLI and
`BIMERON_XRAY_BENCHMARK_DIR` pointing to the original fixture files. Set
`BIMERON_XRAY_HTTPS_FIXTURE_URL` to a trusted loopback base URL serving those exact
files at `/five` and `/forty`, and invalid JSON at `/malformed`. The test drives
Desktop's import and selection code with its own Qt widgets and temporary store.
It checks the 5/38 acceptance counts, Profile 122 on reopening, and preservation
of both the model and stored bytes after malformed HTTPS. It does not exercise
an interactive installation or the service data plane.
Use `--xray-packaged-file` in place of `--xray-packaged-import` to check
the files and malformed JSON locally without an HTTPS fixture.

## Desktop adapter acceptance

For Desktop #103 integration, keep the published Core pins in the tracked tree.
Build the local Desktop 0.4.2 qualification packages from a source snapshot
with a recorded version and Core pin diff. Verify the candidate archive and
every extracted file before assembly. Record the exact Desktop and Core source
revisions, build flags, package hashes, extracted payload and repair hashes,
and the running service identity. A local candidate does not establish a
published Core release pin.

For each installed runtime target, exercise a clean install and an upgrade
from the signed Desktop 0.4.1 release with bundled Core v0.4.0. Verify installed
GUI, CLI and broker bytes, repair, private profile and selection persistence,
5-entry and 40-entry file and HTTPS imports, safe errors, and an authenticated
service Hello before Connect. Verify managed TCP, UDP and DNS through the
connected session, then Stop and check restoration against the saved network
state. Test Windows quiet deferral for a distinct running Core with the
existing preflight, service Core separately with the reviewed local payload,
and retry the MSI after verifying the running Core image. Run the Debian 12 ARM64 case in isolation from the host's SSH,
management and default routes and existing server connections.

Release enablement requires both sanitized arrays (5 and 40 entries) to match Xray behavior on Windows and Linux, including HTTP/TLS sniffing with `routeOnly=false`, DNS, routing and balancing. Desktop Connect still requires v1 capability from both the CLI and the live service.

Run `developer-mode-test --xray-candidate` only against an idle, isolated Core test service. Set `BIMERON_XRAY_CANDIDATE_SOURCE` to a synthetic mixed array with a runnable proxy in the first entry. The test imports the file, restores the saved selection, starts from a private record and disconnects. A managed traffic harness can set `BIMERON_XRAY_CANDIDATE_TRAFFIC_DONE` to a fresh marker path. In that case the test disconnects after the harness creates the marker.

For the Linux HTTPS restart check on the same isolated service, use a fresh absolute `XDG_DATA_HOME` and set `BIMERON_XRAY_HTTPS_FIXTURE_URL` to a trusted endpoint serving a mixed array with a runnable second entry. Run `developer-mode-test --xray-candidate-import-https` and let it exit, then run `developer-mode-test --xray-candidate-resume-https` with the same environment. The second process loads the saved source and selection through normal Desktop startup and connects. Count requests on the endpoint to confirm that only the import fetched it.

On Linux and Windows, Connect requires v1 from both the local CLI probe and the authenticated service hello. Core candidate `6842e7effdfaaf9974f867d6f36f4ae3852e4e66` verified protected record access, worker startup, stop and recovery with the Windows LocalSystem service and Linux root daemon. Windows exact-candidate 13-relay balancing and live Linux systemd installer acceptance remain open. Desktop checks mixed input on import and refresh, preserves the saved group on unusable results, reimports the original bytes on Connect, and refuses malformed results. It stages a private content-addressed runnable record before queuing the local-control start. When a session is already running, the subscription controls offer the existing disconnect action before a new start. Source refresh and removal do not replace or delete a staged record.

## Editing imported HTTPS sources

The [first stage of Desktop #112](https://github.com/bimeron/bimeron-desktop/issues/112) adds **Update now** to the HTTPS source editor for objects and arrays. It refreshes the saved URL and is disabled while the URL has unsaved changes. The row refresh button and F5 also support HTTPS objects. A response must preserve the saved shape. Download, validation and write failures preserve the snapshot and selection. Active connections continue using their staged configuration. A clone made after a successful refresh uses the updated snapshot.

The HTTPS editor saves Manual, Every hour, Every 6 hours or Every day. Saving only the interval makes no request. Cancel leaves the saved settings intact. HTTPS sources store the interval, next due time, last successful refresh and retry delay state with the snapshot in the protected index. Timestamps use UTC. Missing or unsupported settings fall back to Manual, preserving the profile. Local sources and clones have no schedule.

Changing the interval starts a new interval from the save time and clears any retry delay. A successful remote refresh or URL replacement, including an identical response, records the success time, clears the retry delay and calculates the next due time from the saved interval. Manual mode has no due time.

While Desktop is running, it refreshes scheduled HTTPS sources in the background, earliest due first and one at a time. A missed deadline is checked on launch and after waking. While waiting for a future deadline, Desktop checks the UTC clock at least once a minute to account for sleep and clock changes. If an update or editor occupies the slot, the scheduler waits for it to become available. A canceled automatic attempt gets a short pause before its due time is checked again. Neither case increases the retry delay.

Automatic failures retain the last valid snapshot and selection. They schedule retries after 5, 15, 30 and then 60 minutes. The next deadline and retry delay are saved together. If the store cannot be written, Desktop keeps the retry deadline in memory for the running process. Manual failures leave the existing schedule intact.

Verify with synthetic HTTPS responses that an overdue source refreshes on launch, overdue sources run in due order, future and manual sources wait, failed responses preserve payload and selection, and success resets the persisted retry. Force a store write failure and check that the running process still waits before retrying.

Desktop issue [113](https://github.com/bimeron/bimeron-desktop/issues/113) extends the existing row pencil to imported HTTPS sources. The URL dialog opens with the saved URL. Cancel and an unchanged trimmed URL leave the store untouched and do not fetch. Save downloads and validates a different URL before committing its location and snapshot together. The original object or array shape is required. For arrays, an exact and unique usable match restores the prior selection. For objects, the standalone entry remains selected. A download, validation or write failure keeps the saved source and URL draft available. Active connections retain their staged configuration.

The icon-only Clone action opens the existing Xray JSON editor with the entire last saved payload. Saving creates an independent local source without fetching either URL and selects the new source. Canceling the editor returns to the URL draft. The left-side Clone button and right-side Save and Cancel buttons support keyboard navigation and translated labels. Tests cover HTTPS replacement, invalid input, cancellation and local clone independence with synthetic sources. The managed loopback HTTPS fixture also checks shape mismatch, a locked store and byte-for-byte cloning of a group.

The clone editor uses a dedicated localized title and Clone button. Local Xray JSON sources without an external location expose the pencil for both objects and groups. Editing preloads the saved name and original JSON. Save validates any changed JSON and updates the same record atomically without fetching a URL. Objects select their one entry. Groups retain an exact, unique usable selection after a payload change. Validation and store failures keep the saved record and leave the draft open. Regression tests reopen the edited clone and verify its name and payload in a freshly loaded store without adding another source.

Run `developer-mode-test --visual-check --xray-subscription-edit` with the native Windows Qt platform to exercise the edit and clone dialogs and check the rendered icon at its normal size. With the managed loopback HTTPS fixture configured, this also checks group editing and selection after reordering.

### Asynchronous refresh acceptance

Manual refresh and URL replacement use a shared cancellable operation for HTTPS and Core validation. Waiting for either stage keeps the Qt event loop free. A background caller uses the same operation without opening dialogs or changing focus. Cancellation, timeouts, shape mismatches, unusable responses and failed writes leave the previous snapshot intact. A successful update matches the current selection against the new entries and saves the URL and snapshot together. Refresh preserves active VPN records. Redirects preserve the configured source URL. A scheduled refresh that encounters a different origin waits for manual refresh without writing retry or schedule state. Restarting Desktop can check the original URL once more. A validated single-object snapshot can replace the upstream server without prompting. An array retains the selection only for a unique usable exact match. Core input and output stay off logs.

Only one refresh or URL replacement can run at a time. A manual refresh for the same saved source can join the running operation and show its progress. Automatic dispatch waits for the HTTPS editor to close so that Update now and URL replacement remain available. Opening an editor for a source being refreshed in the background cancels that attempt. A reply for a removed source or one whose saved URL or refresh settings changed is discarded, including failures from a stale attempt.

An update uses the entry selected at commit time, including a selection made while the request was running. If the group is open, it stays open with its focus and scroll position. The refresh caller can distinguish a deferred start and a canceled completion from a failure, and can reevaluate work when the operation or editor releases its slot. Shutdown cancels pending work without showing a dialog.

### Real VPN refresh acceptance

Run `developer-mode-test --visual-check --xray-candidate` on an isolated Windows or Linux VM with its real, idle Core service. Place the matching Core CLI beside the test executable as `bimeron-core.exe` on Windows or `bimeron-core` on Linux. Both must advertise Xray subscription v1. Provide a dedicated synthetic peer reachable from the VM and two strict JSON objects with runnable VPN outbounds against that peer. Use distinct effective configurations, such as two synthetic user IDs configured on the peer.

Serve snapshot A from a disposable writable file over HTTPS at `localhost` using a certificate valid for that name. Set `BIMERON_XRAY_HTTPS_FIXTURE_URL` to the endpoint, `BIMERON_XRAY_HTTPS_FIXTURE_BODY` to the served file, and `BIMERON_VISUAL_CHECK_LOCAL_CA` to the local CA. Set `BIMERON_XRAY_CANDIDATE_REFRESH_SOURCE` to the separate snapshot B file to select this scenario. The test creates an isolated profile store, uses the fixture CA for the loopback request, and uses the real authenticated control endpoint. Every run starts with the served file reset to A.

The test connects A, replaces the served file with B, and saves an already due schedule so Desktop's timer fetches B. It checks a fresh Core status for the same active VPN session and profile identity and verifies that the staged A record still has its original bytes. It stops A, connects again, and checks that a new session uses the new B record, then stops B. Setting `BIMERON_XRAY_CANDIDATE_TRAFFIC_DONE` to a fresh marker path holds A after the refresh so a peer-side traffic check can run before disconnection. Create that marker only after the check succeeds.

With Python and the OpenSSL command-line tool available at configure time, run
`ctest -R xray-redirect-test --output-on-failure` against the developer-mode-test build.
The fixture creates three loopback HTTPS origins and a temporary certificate.
