# V5-02 — Full compiler architecture

## Alternative models

A: compact direct single-pass compilation with ordered commits (low overhead baseline).
B: resolved declaration batches with independent semantic workers and deterministic publication.
C: declarative relationship semantics with rule-domain/exception representation.
D: dependency-driven overlap of semantic, ABI, physical and persistence work.
Compare A, B, C and D independently and together; no requirement to use all strategies for every project.

## Candidate dependency contract

```
source acquisition / contextual preprocessing
        -> declaration visibility and identity events
        -> resolved Type definitions + construction rules
             |-> finalized Type ABI layout -> object-independent programs
             |-> Source object definitions / explicit relations
                       -> effective rule domains and exceptions
                       -> object placement / root-specific bindings
                       -> semantic and physical finalization / encoding
                       -> validate one coherent generation
                       -> initial state materialization
                       -> activation
```

Only dependency-complete definitions may be handed to independent consumers. Actual ABI placement and absolute references may require all relevant objects; defer those operands. Do not assume every file, Type or object can be compiled independently. Do not expose future declarations earlier just to enable parallelism. A name may be reserved internally but not semantically visible until the correct source event. Include context, macro state, scope, template arguments, aliasing, enum constants, static objects and declaration order must participate in dependencies as needed.

## Work minimization

- Preserve resolved typed paths, rules and construction facts across consumers; no second semantic resolution merely because the representation changed.
- Distinguish incomplete identity availability from complete definition and ABI availability. Pointer/reference cycles are not necessarily definition cycles.
- A rule may be compiled once per exact required context, with root/domain bindings and exceptions rather than per-object reconstruction. Do not force every relationship into a rule.
- Build final columns through deterministic batches or direct encoding. Avoid a separate full syntax/semantic IR unless its measured benefit justifies its lifetime.
- Use bounded worker-local data, adaptive scheduling and deterministic merge. Compare single-worker and parallel artifact/diagnostic behavior.
- If independent compiler and encoder overlap, account for CPU and memory-bandwidth contention. No independent full-sized duplicated Graph for each lane.

## V4 evidence used in the design

Pinned source paths: `server_engine/project/parser/parser.cpp` (ordered Header/Source and deferred bindings), `parser/header_parser_v2.cpp` (record parsing and Graph commit), `parser/source_parser_v2.cpp` (one-pass Source and forward-reference rule), `graph/native_link_store.hpp` (dense + recipes/ranges), `persistence/compiled_project.cpp` (logical link expansion), `project_full_construction.cpp` (compiled encoding precedes physical preparation), all under `server_engine/project/` except the first path already fully qualified. These are previous audit findings, not a claim that every V4 parser feature has been inventoried.

## First executable prototype

A source-independent semantic fixture builder constructs the same logical project with dense and declarative representations. Test identity, visibility events, rules, overrides, provenance and deterministic enumeration. Compare against a simple dense reference interpreter and V4-generated fixtures where available. This separates data-model validity from lexer/parser implementation and avoids premature porting of V4.
