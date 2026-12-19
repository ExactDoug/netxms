# Native external authentication

Tracking: [external authentication proposal](https://github.com/ExactDoug/netxms/issues/15)
and [upstream Azure authentication request](https://github.com/netxms/netxms/issues/2600).

## Scope of this change

This is the first, deliberately non-activating implementation slice. It
implements the provider-neutral identity result, immutable provider-scoped
binding snapshot, exact resolution, and a read-only native account eligibility
gate. It does **not** introduce a login endpoint, configuration schema, provider
validator, or a session issuance path. Nothing in this change can log a user
in, alter account state, grant permissions, or bypass second factors.

The implementation is based on the published 7.0.6 revision. The integration
points in upstream master and stable-7.0 were rechecked on 2026-12-18; the
planned session split had not yet produced a separate session_auth.cpp at
those revisions. Keep this contribution independent of the NXCP session
refactor and port it to the maintainer-selected upstream target before
submission.

## Identity and authorization boundary

A trusted, server-side protocol validator returns a status, opaque canonical
subject, and minimal authentication context. The server dispatcher selects an
immutable provider instance UUID; a provider response does not select its own
instance. Only a validated result can be resolved. The exact key is:

    (provider instance UUID, canonical subject)

The OIDC mechanism will implement generic issuer-scoped sub and a specific
Entra tid:oid profile, after issuer, audience, signature, nonce, and other
protocol requirements are verified. Those profiles belong to the OIDC
mechanism, not the core mapping or authorization code.

The explicit mapping target is a native user ID **and native user GUID**.
NetXMS's user ID allocator can derive its starting point from the current
maximum stored ID. A deleted numeric ID may therefore be reused after a
restart. Retaining the GUID prevents a stale record from binding a replacement
account. Renames do not change the binding.

The resolver compares opaque subject bytes exactly; it does not trim, case
fold, normalize Unicode, search by partial match, or fall back to username,
email, UPN, or display name. It rejects empty, embedded-NUL and oversized
subjects (1024 bytes is a core storage/input bound, not an OIDC claim policy).
Unknown/disabled providers, rejected/unavailable validation, absent mappings,
and malformed or duplicate configuration deny. A snapshot with any duplicate
key or provider, dangling provider reference, or invalid identity record is
invalid as a whole. Disabled providers may retain their mappings without
allowing use.

The read-only native gate checks the ID and GUID together under the existing
user database lock. System account ID 0, groups, deleted/disabled users,
service accounts and token-only accounts are ineligible for this new
interactive path. Keep the independently usable local break-glass path.
Existing login mechanisms, including CAS, retain their current behavior.

### Multiple organizations

Provider identity is not an organization or authorization boundary.
Authentication establishes identity only. All authorization is still native
NetXMS account, group, object ACL, system access, and resource-specific policy.
For example, the same subject from two provider instances may map to two
different native accounts; one deliberately linked native account can belong
to more than one customer group. Do not automatically create users or infer
membership from issuer, tenant, claims, email domain, or external MFA.
Explicit membership and access policies must be tested independently of login.

### Concurrency and persistence

The mapping snapshot has no mutating API and is safe for concurrent const
readers. It is not a runtime provider registry or persistent store yet.
The next slice must add administrator-managed, audited, durable provider and
binding records with uniqueness, immutable provider UUIDs (never recycled),
native GUID and ID validation, and atomic publication of complete snapshots.
Reject invalid updates rather than silently keeping a first or last duplicate.
An old snapshot is not proof of current mapping or authorization: generation
or equivalent synchronization must serialize revalidation and revocation
against native login completion and token issuance.

No raw subject, credential, assertion, or token is logged by this slice.
Later auditing should use provider instance and native account IDs and
generic failure categories, not raw claims or protocol secrets.

## Follow-on implementation gates

These are not completed by this change. The original issue remains open.

1. **Persistence/administration and account convergence:** implement the
   dedicated binding model with exact unique provider/subject constraints,
   authorization and audit for administrative changes, and mapping removal/
   provider disablement revocation. Integrate validated external logins with
   native account policy by immutable ID/GUID (never pass a client-provided
   username to AuthenticateUser). Revalidate the binding and account under
   appropriate synchronization during completion; the point-in-time
   read-only gate in this change is insufficient on its own.
2. **OIDC validator:** evaluate a maintained OIDC/JWT dependency, upstream
   packaging/licensing and Linux/Windows portability. Use authorization code
   with PKCE S256, verified TLS, configured issuer/audience and algorithm
   policy, discovery/JWKS with rotation, nonce/state and strict claims. Do not
   implement ad-hoc signature or JWT verification. Provider credentials and
   tokens remain server-side and are not retained after validation.
3. **Native WebAPI:** narrowly scoped login initiation, callback and
   same-origin completion, server-owned bounded single-use transactions
   that expire on consumption, browser binding, CSRF/replay/open-redirect
   protections, and fail-closed HA interruption. No native or provider token
   in URL redirects; no reverse-proxy identity-header trust. Use existing
   WebAPI account/2FA/token behavior and native login response contract, but
   verify audit, hooks, close-other-sessions and revocation semantics against
   NXCP rather than assuming equivalence. Do not use NXCP single-use tokens
   as REST bearer credentials. Keep native password, CAS, certificate,
   LDAP, and RADIUS flows unchanged.
4. **New web console:** separate Vue repository integration, preserving
   ordinary login/logout and native 2FA. Use existing native session contract;
   do not store provider tokens in browser storage. No legacy RWT or desktop
   change in the initial web implementation.
5. **Acceptance:** full native test suite, Linux and Windows build checks,
   controlled generic OIDC and Entra provider tests, concurrent callback and
   2FA/mapping/account/provider invalidation tests, expiry and revocation,
   provider outage/HA fail-closed, password/CAS/native regression. In a
   controlled multi-customer fixture, verify external and local logins reach
   identical effective permissions for single- and multi-organization users,
   including direct object IDs/API requests, cross-customer denial and
   cached session/scope invalidation. No external login rollout before those
   checks pass.

## Tests in this change

- test-libnxcore: exact provider scope (including the same subject across
  instances), opaque subject handling, trust/validation denial, cleared output
  on failure, conflicting or malformed snapshots, mapping removal and
  disabled-provider snapshots.
- test-server: real native user database lookup and GUID mismatch, rename,
  groups, system account, disabled/deleted/service/token-only users, missing
  account, and preservation of native membership and effective system access.
  This is an eligibility test, not an OIDC session or object ACL test.

Both suites are wired into existing Autotools and Windows/MinGW test targets.
