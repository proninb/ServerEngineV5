# V5 full functional architecture — baseline 01

Reference: ServerEngineV4 `90405b3fb7d2539a2db8a2650946803bd63d495f`, branch
`codex/publish-pls09-checkpoint`. V5 is independent. V4 is a source of
requirements, algorithms and reference tests; it must never be linked or invoked
by the production V5 executable. Reuse individual mature components when justified.
No dense V4 Graph staging, no V4 semantic kernel dependency, no PLC-specific
compiler semantics. The experimental type compiler is not a production baseline.

## Scope and contract changes

Preserve every supported V4 behavior unless an explicit approved change is recorded.
The existing V5-00 contract limits the initial release to PUBLISH/LOAD/UNLOAD and
rejects incremental BUILD/REBUILD and V4 binary-format compatibility. These are
scope decisions, not evidence that the full V4 functionality has been preserved.
The current full-functionality request requires explicit reconciliation before
full release: retain BUILD/REBUILD, incremental identities and external binary
consumers in the inventory; do not silently remove them or reverse the earlier
scope decisions. Unsupported V4 operations must retain specified response behavior.

## Inventory and gates

`functional-contracts.json` is the initial functional register, not a proof of
complete semantic analysis. The inventory command enumerates every blob of the
pinned tree (including tests/docs/experiments), classifies production files, and
records every request enum and CMake test name found. It records actual V5 local
tracked/untracked implementation files and hashes, not just remote HEAD. Paths
present and code compiled are not evidence of semantic equivalence. Unreviewed
files, contracts, tests and unmapped commands are visible open items. Every
contract needs source review, positive/negative tests, semantic differential
results and where appropriate native ABI, lifecycle, network, performance and
fault injection evidence. Release must remain blocked until that is done.

## Architecture choices

KEEP: operation IDs, diagnostics, proven platform wrappers and unaffected control
contracts after verification. REFACTOR: lexical/PP/semantic algorithms, identity
and lookup while preserving exact acceptance, values, provenance, diagnostics,
ordering and conflict rules. REDESIGN: type programs, construction programs,
object domains, structural links/exception indexes, mapped formats and parallel
native execution. Avoid intermediate materialization; dense/unique direct path
must remain efficient. Reuse layout/type preparation per canonical type; no
assumption that equal size implies equal semantic identity. Preserve semantic
binding independent of physical layout. For ABI distinguish sizeof, alignment,
nonvirtual extent, empty record, virtual metadata; validate against MSVC and V4.

Production path: acquisition -> contextual tokens -> semantic identity and
structural type/object/construction/link compiler -> finalized structural graph ->
physical plan -> compatible compiled/runtime pair -> resident runtime. Diagnostics
is operation-local and spans every stage. No production V4 executable dependency.

## Diagnostics first implementation

Import the eleven exact V4 core source blobs (ten diagnostics files plus
operation.hpp) as independent V5 sources from the pinned local Git object store.
No V4 working-tree source is used, no V4 files are edited. All 63 descriptor IDs,
symbolic names, domains and severity preserved. V4 registry omitted 2009 and 2034;
register those existing descriptors explicitly (intentional proposed defect fix,
no new ID). This changes unknown-diagnostic presentation for these two IDs only.
Core test validates descriptors, coordinates, warnings, formatter, operation
correlation, deterministic order and parser failure category mapping. Compiler
adapter is a boundary API, not an assertion of production parser integration.
Preserve PUBLISH failure selection and warning suppression from
project_full_construction.cpp. Source snapshots come from acquired immutable bytes,
not a second disk read. Do not allocate a diagnostic per successful token.

## Sequence

1. Source-based contract inventory and diagnostics core; build gates.
2. Review the entire production Header/Source/Graph/ABI call graph and operation
   contracts; port semantics into the structural compiler (no dense staging).
3. Differential semantic projections (including error cases, defaults, aliases,
   enum constants, paths, statics, identities, source ranges, links, ordering).
4. Physical plans, mapped compiled/runtime, LOAD/UNLOAD, native ABI comparison.
5. Integrate configuration, licensing, authentication, policy, transport, queries,
   IC, task scheduler and SimTask; preserve all operation and lifecycle behavior.
6. Full V4 regression inventory mapped to V5, real UnitPro positive/negative,
   native ABI + fault/lifecycle + performance gates. No performance claim until
   compared on same corpus and equivalent semantics, including all phases.
