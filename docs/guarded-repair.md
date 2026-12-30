# Windows guarded repair integration

Desktop #90 and #154 must coexist with Core #269 and #365. Accept only one
explicit, consented repair per attempt. Keep the stopped-service fallback and
ordinary v1 repair, the opt-in v2 update hold journal and conditional v3 cleanup.
Require current authenticated system ownership and matching instance and
generation for v3. A changed identity or missing proof must block dispatch.
A lost reply must never trigger automatic replay. Unconfirmed DNS restoration
must not report success. Verify these cases with inert fixtures and repeat on
the isolated Windows host with a pinned broker and independent network checks.

For the paired Core, an ordinary owner start uses the Desktop token. Exit 78
must offer explicit grant migration without automatically invoking elevation.
Allow legacy inspection of a stopped or missing service without a live owner.
Recheck eligibility when consent returns. Never convert a known residual or
update hold to legacy consent on identity loss. A conditional hello must show
residual protection without an active session or unconfirmed DNS restoration.
A disconnected status carrying dns_restore_unconfirmed cannot verify repair.
The distinct dns_journal_pending_run_recover status means a confirmed adapter
DNS journal still needs ordinary network recovery. Even without an NRPT rule,
it blocks conditional WFP removal and a successful repair result. Do not stop
the service or switch protocols automatically. A separate stopped-service
repair with explicit consent remains available when no live residual or
update identity is pending. An unconfirmed DNS change still requires manual
inspection of the adapter settings.
For v2 require `commit_verified` with restored/clear or `hold_verified` with
held/held. Any other proof leaves the journal pending.

Windows GUI fixtures use a private default pipe even when switching back to
the system backend. A running service on the build host must not receive their
automatic hello or status requests. The explicit manual control probe keeps its
normal service endpoint.

## Windows service-assisted v3 experiment

The ordinary build keeps the existing broker verification. The local
`BIMERON_EXPERIMENTAL_RECOVERY_PROOF` compile gate selects service-assisted
verification only for conditional recovery. Do not select the mode from
service capabilities alone. The running service must be authenticated by
SCM and the SYSTEM pipe owner. Clear the last SCM result before each
query. Failure to open SCM or read service status invalidates prior trust. Both the protected registered service image
and the MSI broker must match a separate, reviewed recovery-pair pin before
UAC. No recovery pair is currently approved. A missing pin must stop this
path before elevation. The diagnostic Core and its EOF broker are ineligible.

Keep experimental Restore visible but disabled while either the control
client or Wintun client has an outstanding request. Recheck availability
after both are idle, including cancellation and endpoint replacement.
For a visible residual Restore, allow two polling ticks (500 ms) before
the next optional batch. Never queue a click, consent or recovery. Keep
mandatory requests, ordinary actions and the final busy check unchanged.
During consent and both system hellos defer optional GUI polling. Even an
ordinary status read can hold the engine lifecycle lock for a residual probe.
Keep explicit operations and incoming invalidations active. Reject a busy
client, missing identity, changed generation or invalidated local state
without another read. The lab GUI journal records stage, fixed reason code
and elapsed milliseconds only. Do not log IPC, instance, generation or nonce.
Retain two matching system hellos around consent. Reject a changed instance,
generation, owner, incompatible capability, update hold, active session,
pending operation or unconfirmed DNS restoration. For the new mode use
`repair-session-v3`, a fresh nonce, GUI PID and instance. Hold both pinned
files and the original broker process. Verify the same pipe, live process,
file IDs and full consent once more through the service. Require the journal
claim and no prior writes. Only a successful proof permits one v3 frame.
Keep the approved instance separate from the normal GUI cache cleared
before elevation. Any subsequent connection reset invalidates that attempt.
Latch the attempt before writing and count only full frames. A short write
or missing result is unknown. Log only the attempt count, full frame count
and validated disposition, never the request or reply.
A recovered terminal and a zero broker exit do not prove service readiness.
Within the existing 30-second readiness check, require a new hello and a
clean disconnected status from the approved instance. An inactive historical
session is allowed. A transient cleanup report remains blocking until that
status. Events, a different instance, missing fields, pending DNS work and
failed states never confirm recovery. Distinguish an unready status from no
status at the deadline. Never send another recovery request.
After a proof starts, any error is terminal for this attempt. Never reconnect
or downgrade. A lost terminal reply remains unknown. Preserve the independent
v1, v2, stopped-service and Linux paths. Test only with inert peers.
