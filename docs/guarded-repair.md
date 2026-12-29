# Windows guarded repair integration

Desktop #90 and #154 must coexist with Core #269 and #365. Accept only one
explicit, consented repair per attempt. Keep the stopped-service fallback and
ordinary v1 repair, the opt-in v2 update hold journal and conditional v3 cleanup.
Require current authenticated system ownership and matching instance and
generation for v3. A changed identity or missing proof must block dispatch.
A lost reply must never trigger automatic replay. Unconfirmed DNS restoration
must not report success. Verify these cases with inert fixtures and repeat on
the isolated Windows host with a pinned broker and independent network checks.
