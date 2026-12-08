# Header / Source compiler vertical experiment

Accepted frontend and fresh WHO foundations are not replaced. V4 PUBLISH
compiles Headers before Sources (parser.cpp at the pinned V4 reference).
Header compilation produces semantic type programs; Source consumes those
programs directly. A structural arm never expands default object operations.
The direct arm is a controlled dense reference for this experiment only.
Reuse caches are separate from the structural representation so the cost of
reuse can be measured, not assumed. No global canonicalization pass, AST,
second parser for the same language domain, scheduler, or Graph dependency.

Scope: global named structs, one already-defined public base, int/float scalar
members, positive decimal defaults, scalar references initialized to earlier
compatible direct members of the same record (bare inherited operands are rejected by frozen V4), named Source objects and one explicit
assignment per target. Source may override a default with a compatible scalar
value or reference to an already-declared object member. The sample corpus
includes repeated, unique, mixed and near-repeated domains. Every arm uses the
same accepted frontend. Source order is preserved. Fresh WHO is independent of
object storage index; these are temporary experiment indices, not persisted WHERE.

Not a full parser: templates (including Source instantiation), namespaces,
static objects, aggregate initialization, arbitrary paths, signed/other literal
forms, forward types, unconnected references, arrays, multiple inheritance,
constructor bodies, repeated assignment warning/last-wins and full grammar
remain open. No claim that unsupported constructs are rejected by V4. The
Header contextual projection runs first; combined Parser/PP diagnostic
precedence remains open. No ABI/physical preparation or overlap claim. Actual
UnitPro compilation is NOT attempted by this restricted slice. It must not be
used as a fallback parser for production. No automatic commitment to the
implementation after this experiment.

Each arm outputs a full sorted logical projection (including provenance, WHO
and effective scalar/reference operations). Independent V4 oracle consumes
exact original Git blobs and compares a scoped projection of type names,
inheritance, member names, object types, scalar defaults, explicit scalar writes
and resolved link endpoints. No claim of all semantic/diagnostic parity. Audit
expansion and sorting occur outside the measured compiler. Timings distinguish
Frontend, Header and Source. Retained capacity is not peak process memory;
the driver also samples process peak RSS before projection audit (zero means
unavailable). That includes frontend and temporary compilation allocations,
not only the retained model.

FIX2: V4 header_parser_v2.cpp resolves outstanding bare reference names against
Header static objects, not bases. Retain the original inherited-reference
example as a negative differential. Positive fixtures bind a direct LOCAL
member by default and override with an inherited OUT endpoint in Source.
This is a correction to the experimental grammar, not a change to V4 or
ordinary C++. Forward-local/static bindings remain outside the slice.

## FIX3: stage-specific numeric operands

Frozen V4 `prepared_include_v2.cpp::parse_prepared_number_v2` accepts f/F in Header, rounding before promotion to double. `source_parser_v2.cpp` parses a full real token with `from_chars<double>` and rejects the suffix. The slice preserves this difference within its limited float grammar. The original suffix failure is retained as a negative differential; 0.1 verifies different canonical bit patterns. Positive generated Source literals are unsuffixed. No general numeric grammar claim.
