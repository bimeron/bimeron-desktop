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
For v2 require `commit_verified` with restored/clear or `hold_verified` with
held/held. Any other proof leaves the journal pending.

Windows GUI fixtures use a private default pipe even when switching back to
the system backend. A running service on the build host must not receive their
automatic hello or status requests. The explicit manual control probe keeps its
normal service endpoint.
