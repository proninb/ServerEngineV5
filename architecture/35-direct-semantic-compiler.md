# Direct semantic compiler — 01

A single candidate G owns types, WHO, objects and canonical paths. Ordinary
record-local grammar state is transient. Header binding targets already known
by the aggregate/member parser are represented as typed ordinal/index steps;
other targets and referents use compact 16-byte selectors. No path string
interning or path decoding. Aggregate bindings bypass the nested-operand copy.
At record commit, resolve compatible endpoints and emit the final 16-byte rule
with owner-local separate provenance. Reuse working vectors, do not build a
second Graph. Only unresolved/error candidates retain compact pending selectors
until the existing Header binding diagnostic boundary. A prior declaration
error must retain precedence over that deferred check. A failed candidate is
never published. The original 01 output-retention behavior is superseded by
43-single-current-project.md: the current Header output is cleared before a
new compile, and failure leaves it empty.

`semantic_objects::intern_resolved_path` is the trusted producer contract:
canonical root + normalized steps + already validated leaf, no second semantic
walk. Canonical-key/leaf disagreement is rejected, and capacity/overflow and
root/leaf existence checks remain. The checked API remains for other producers.
No recovery from semantic failure is attempted. The shared typed path arena
is the only destination; paths may have different insertion order than FIX2.
Constructor scalar overrides use their already validated leaf too.

Rules retain multiplicity and order within each type; no speculative program
sharing or deduplication. Source provenance remains in a separate owner-local
parallel range. Existing semantic reuse is unchanged. Cross-owner storage is
still the existing map of vectors, not a new global flat arena. Metrics expose
rule count, direct/pending counts, already-typed targets, selector high-water
mark and storage capacities. Peak process memory and V4 equivalent-performance
qualification remain separate tasks. No new parser, library, File Catalog,
source-language expansion, physical layout or instance-link materialization.
