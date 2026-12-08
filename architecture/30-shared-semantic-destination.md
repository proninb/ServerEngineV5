# Header semantic destination 01B (scoped candidate)

Extends 01A in place. The existing `prepared_types` owns enum definitions and
normalized enumerator values; an enum is a named type, not a parallel type
catalog. Forward fixed declarations can be completed; completed definitions
are immutable. Enum lookup returns the owner WHO separately from the numeric
value (the old parser used the operand temporarily). Scoped, unscoped and
ambiguous lookup and underlying bounds follow frozen V4 enum helpers.

`semantic_objects` is intended as the single object/path destination shared by
Header and Source. The same identity space and prepared types are referenced;
no second parser, runtime ABI, V4 adapter or dense default-link expansion.
Object WHERE is the insertion slot; exact repeated declaration keeps WHERE.
Object-level explicit default values have sparse storage. A path key is the
root semantic type and exact normalized steps; canonical hits reuse resolved
value type. Steps encode base/member/array/dereference, not byte offsets.
Inherited virtual base traversal is rejected by the checked resolver as in
V4. Array steps carry zero-based offsets; logical `cw::index` normalization
and name-to-path resolution remain parser responsibilities.

The initialization destination accepts already type-compatible construction
values, as in the V4 resolved producer API, and additionally checks valid
encoding and endpoint/target shape. It preserves the first target slot on
replacement; byte patches merge and report overlap. It does not replace the
full V4 construction compatibility validator. Object declaration rejects
unsupported construction payloads instead of storing an invalid normalized
value. Producer spans must not alias storage in the destination. Views are
invalidated by mutation. Single ordered writer, fresh PUBLISH only. No
extern completion, arbitrary link binding, incremental BUILD/REBUILD,
qualified/static scope generation, provenance, parser diagnostic ordering,
physical layout or serialization in this slice. Direct endpoints and explicit
path endpoints preserve their distinct V4 encodings; the future parser must
choose the canonical spelling. No performance or full language parity claim.

Validation: prior 13 CTests retained; new common operation sequence compiles
separately against untouched frozen V4 Graph and against V5; exact status,
lookup owner/value, canonical path slots and final initialization rows must
match. Additional native-only validation checks wrong roots and const targets.
