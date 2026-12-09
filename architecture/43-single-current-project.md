# V5-43 — Single current Project and fail-fast compilation

Approved scope decision: support the current Project version only. No fallback
Resident Project, no automatic rollback, no old compiled/runtime schema adapter,
no previous-generation compile cache. One accepted operation owns one candidate.
V4 is a development oracle, not a supported persisted format or runtime dependency.
This does not remove existing JSON configuration compatibility, protocol IDs,
Task behavior, diagnostics, or other supported language features.

## Implemented in this checkpoint (Header scope)

`compile_headers` requires successfully prepared current input and exclusive
ownership of its output (all existing borrowers released). It resets the old
output before allocating a candidate. Valid dependencies are emitted directly;
not-yet-resolved dependencies may wait until their semantic boundary. Proven
invalid input terminates the operation with the existing diagnostic contract.
A failed candidate is destroyed; `out` remains empty on every failure path.
Only successful completion moves the new G to `out`. No error recovery,
per-instruction rollback, extra semantic walk, global cache or hot-loop probes.
The operation's caller owns diagnostics and must supply current immutable input.
The reset does not invalidate arbitrary external borrowers: this is a caller
precondition, not a synchronization mechanism.

## Required future Server lifecycle (not yet implemented)

- Admit PUBLISH only in unloaded state; explicit UNLOAD releases runtime, tasks,
  mappings, semantic/physical data and borrowers. Keep Server/TCP listener alive.
- Before acquiring the new sources on an admitted PUBLISH, invalidate the former
  published generation. On any config, preprocessing, Header, Source, ABI,
  persistence or activation failure: discard candidate and keep unloaded; report
  the diagnostic/operation status. Do not make the previous pair LOAD-able again.
- Fresh PUBLISH from corrected input is required. No auto retry and no hidden
  reload. LOAD accepts only the complete current generation and exact supported
  schema/ABI. UNLOAD alone need not invalidate the current published generation.
- Staging a new pair is allowed to prevent partial publication, not as an A/B
  fallback. Crash-safe invalidation/commit, physical cleanup, locking, restart
  and real transport tests remain required. Do not delete existing project files
  using this Header package. No claim of a working production Server lifecycle.
- A refused command (e.g. PUBLISH while loaded) does not begin replacement or
  invalidate the existing project. Compiler defects and I/O failures remain
  distinct from user data errors; report status, do not retry silently.

## Profiling

The contract executable's diagnostic `--cpu-phases` driver prepares frontend
once, compiles/destroys eight single models sequentially, reports separate
wall durations and UTC boundary markers. WPR sampling, when explicitly enabled,
uses a separate run and local ETL/PDB. Wall durations are not exclusive CPU time;
UTC correlation is approximate. Baseline timing uses the unchanged --project
mode and excludes destruction of the candidate. No production profiling probes.
