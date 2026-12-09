# V5-11 — Physical regions accepted; persisted-format schema 1 candidate

Status: Direct Physical Regions ACCEPTED SCOPED (Windows Standard/Large result
archives results(20261207-124120-476446).zip and results(20261207-124134-872238).zip).
Unique Large producer 77.10 ms vs 151.26 ms; partitioning 0.266 ms vs 56.12 ms;
zero duplicate physical records; restore 23.05 ms. Worker count is a server setting,
not part of the format. The current ABI fixture is homogeneous; general layout
and inter-region dependency compilation remain open.

## Persisted architecture

- `compiled.bin`: nominal types, resolved rules, object WHO/WHERE, dense links,
  runs, exceptions, rank directory, dense/structural object and file query columns.
- `runtime.bin`: native region program, shared recipes, explicit bindings,
  domains, exclusions and region directory. No image of mutable task state.
- Both files have the same stable PROJECT_ID (128 bits) and a fresh 128-bit
  PublishID on each full publication. This is an explicit candidate choice;
  if the product contract defines PROJECT_ID as a publication identifier,
  these fields can be unified before final freeze. LOAD receives expected
  PROJECT_ID and never accepts a mismatched pair. IDs do not authenticate bytes.
- Read-only native file mapping is the owner; query/execution views borrow it.
  No deserialization of the graph/index/physical plan on LOAD. Windows denies
  write/delete sharing; POSIX requires a trusted cooperative immutable owner.
- Check exact file sizes, versions, alignment, section bounds, generation, ABI,
  checksum and physical/semantic column bounds before execution. No Parser or
  semantic reconstruction. Structural scans are explicitly measured, not hidden.
- Full PUBLISH creates both files anew; no older generation cache. This offline
  implementation uses staging names in an empty isolated directory. A partial
  pair is rejected; two renames are NOT a durable atomic transaction. Real
  publication locking and power-loss durability remain undecided implementation
  gates. The approved current-only policy (43-single-current-project.md)
  excludes previous-generation rollback and old-schema migration. No change
  to V4 or existing project files.

## Pending before production format freeze

General type/member/array/base/string/file path tables, detailed provenance,
heterogeneous ABI, constructors and general dependency phases, Task catalog,
trusted artifact policy, restart/crash durability, real Parser/Server lifecycle,
V4 oracle. Schema 1 is a working format candidate for the validated subset,
not a promise of binary compatibility with future V5 or V4.
