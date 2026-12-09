# Header extended compiler (02D)

One native Header compiler; no V4 runtime dependency. Methods are opaque and set the existing polymorphic flag. Indexed attributes store signed 24-bit origins in existing member metadata. Narrow strings use type-owned byte overrides or one Project-owned canonical char backing per exact byte sequence. V4 rejects character literals as scalar initializers; preserve that rejection.

Relative/address rules retain logical spelling, type WHO, source location and optional static WHO. Successful local canonicalization uses the existing typed path arena. A missing or incompatible path must NOT make an unused Header type fail early; final endpoint/link validation belongs to Source. Paths are candidates, not validated link programs. No instance expansion. Preserve rule order; no deduplication that could change last-wins behavior.

Header-only differential compares native and frozen V4 type/object/constructor/byte/origin projections. Relative rule storage is checked separately by native contract because V4's Header-only graph does not expose the deferred parser table. Real Project smoke is read-only and does not imply V4 differential, diagnostic precedence, ABI, full Header or Source parity. No performance claim before real measurements.

## FIX1
Relative endpoint rules are checked in original emission order after all Header roots, including types with no instances. The Source endpoint lookup contract differs from constructor lookup (first inherited member, reference dereference, unique inherited indexed rule). Local paths take precedence over captured static fallback; a static backing uses an empty typed root path. Compatibility and public base conversion are checked here; instance Links still belong to Source. The cold failure report for define_record is optional and does not change the diagnostic code or relax validation. It identifies candidate and previous fields, shape, defaults and location; it is not a claim that the UnitPro failure has already been diagnosed.

## FIX2: Header semantic reuse (V4 contract)
The original contextual pass already owns macro/once decisions. It now emits
an ordered operation-local tape of begin/end/include/active-define events,
indexed into its existing run/occurrence arrays. No second file catalog.
The semantic cursor dispatches events at run boundaries, with consumed-token
brace depth and global-declaration boundary tracked by the existing parser.
An eligible entry requires empty incoming macros, global boundary, eligible
parent; capture requires active pragma once, empty ending macros and boundary.
Active defines and consumed namespace tokens invalidate all enclosing frames.
An ineligible child invalidates its enclosing capture. Before skipping a file,
preflight matches every direct include in its cached tape to the current
contextual include events and recursively verifies every currently entered
child; already-once-suppressed children contribute no replay. The two-pass
preflight/replay is fail-closed; original WHO values and source locations
remain unchanged, only the consuming root changes. The semantic cursor jumps
past the matched occurrence's run interval before decoding/interning tokens.
Only a contribution index (or include File ID) is retained per eight-byte tape
entry. Cache is operation-local and discarded when Header compilation ends.
No suppression of Graph/Prepared Type conflicts; different static objects
remain distinct. The V4 diagnostic spelling for conflicting definitions is
preserved. Full Source Map, eager PP diagnostic precedence, Windows UnitPro
qualification and timing comparison are not claimed by local tests.
