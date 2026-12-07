# V5-01 — Universal semantic data model

Status: design alternatives, not final C++ structs or binary ABI.

## Ownership and minimum information

| Domain | Canonical information | Owner |
|---|---|---|
| Symbols | scoped names, semantic identity and visibility | frontend/semantic model |
| Types | nominal identity, kind, bases, members, qualifiers | semantic model |
| Construction | ordered supported default/value/reference rules | semantic model |
| Objects | identity, logical slot, Type, explicit construction | semantic model |
| Relations | direct links or exact rules + domains + exceptions | semantic model |
| Provenance | file/position and logical entity associations | semantic model |
| ABI | size/alignment/member/base/object physical placement | physical model |
| Initial state | executable plan or initialized image + fixups | physical model |
| Runtime data | mutable values, system state, live references | SHM/resident project |

A single logical semantic project, not multiple complete intermediate Graphs. Compiler workspaces may hold bounded temporary batches. Final immutable columns may be owned by arenas or mapped buffers; transfer ownership/view rather than copy when possible. Read-only views do not imply virtual dispatch per member or link.

## Identity vs structure

Nominal Type identity is never collapsed merely because size, field offsets or syntax match. Sharing of layouts, construction programs and relation patterns is independent. Semantic equivalence, physical layout equivalence and byte-program equivalence are separate predicates. Hashes can select candidates only; collision-safe equality and context checks establish sharing. Unique definitions need no compulsory global structural interning pass.

## Relationship candidates

A. Dense logical Link records: cheap direct addressing for unique data.
B. Exact shared recipe/range representation: logical ordinals remain reconstructible; each range provides a root binding, pattern and logical interval.
C. Declarative rule + domain + explicit exceptions: evaluate the same effective relationships without expanding every default instance prematurely.

The public logical Link domain is independent from physical storage. Do not equate a recipe ID with a Link WHERE. Need deterministic rank/unrank or interval mapping for logical order, including overrides, skipped rules, dead slots where applicable, and provenance. If a rule cannot be represented exactly, use the dense path. The model must allow source and target roots to differ and allow reference dereferences; relative-only recipes are insufficient for arbitrary projects.

## Required capabilities

- Identity lookup and logical enumeration.
- Type/member/base lookup with exact semantic scope and nominal identity.
- Direct relationship lookup by logical WHERE; sequential iteration of logical links; iteration of structural groups without expanding them.
- Object incident queries with correct source/target and deduplication behavior. A full CSR may remain appropriate for unique data; structural indexing is a candidate, not mandated.
- Provenance lookup in both directions as required by V4.
- Physical compiler reads finalized semantic capabilities independent of encoding; no required round trip through compiled.bin.

## Decision gates

Measure unique and structural cases, including storage overhead of group descriptors, directories, exception indexes, provenance and lookup latency. A representation only wins if complete cost is better, not because a column is smaller. The approximate byte models in 05-performance.md are not final layouts.
