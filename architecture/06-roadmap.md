# V5-06 — Development sequence and decisions

1. V5-00 architecture review: approve contracts, scope and decision boundaries. Current package.
2. V5-01 semantic model laboratory: standalone C++20/CMake, dense reference and structural candidates. No TCP or parser. Deterministic logical enumeration, identity, rules/exceptions, provenance; synthetic unique and repeated fixtures. Size and query cost accounting. Exit: semantic model contract tested, no universal structural assumption.
3. V5-02 physical laboratory: define ABI placement and compare operation plan, sparse image and hybrid materializers using the same resolved model. Include aliases, overrides, fixed-base validation and initialization ordering. Exit: equivalent defined initial state and measured PUBLISH/LOAD cost model.
4. V5-03 compiler front-end: inventory supported V4 grammar and semantics; retain proven lexical/preprocessor components only after review. Compare compact direct and dependency-driven semantic compilation. Exit: V4 differential positive/negative fixtures.
5. V5-04 persistence: freeze format only after the preceding prototypes establish invariants and cost. Validate artifacts, generation, bounds, ABI, and logical queries. Exit: deterministic PUBLISH/LOAD artifacts and corruption tests.
6. V5-05 server integration: port TCP, authentication/license, diagnostics, task scheduler/protocol, fixed SHM and other appropriate V4 components with explicit dependency/lifetime review. Keep V4 untouched. Exit: lifecycle and task oracle passes.
7. V5-06 full qualification: paired tests across actual and synthetic workloads; performance gates, no regression in correctness, queries or tasks. V5 remains development until reviewed.

## Decisions intentionally not frozen

Exact binary layout, whether structural rules replace exact ranges, graph compression policy, worker count, initial image granularity, early placement rules, artifact durability/failure policy and final directory/module names. These are experimental alternatives, not contracts. C++20 is the proposed starting language, Windows x64 and existing ABI the first qualification target.

## Next implementation

`V5-SEMANTIC-MODEL-LAB-01`: a minimal independent CMake project (not a full compiler). Dense reference representation, structural representation, same logical view API, oracle for logical Link WHERE and overrides, provenance lookup, deterministic fixtures, unique/repeated/mixed benchmarks. Measure all storage and query overhead. Do not claim production gains based on synthetic results. No BUILD/REBUILD.
