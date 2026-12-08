# V5-23 — Core foundation

Reference: V4 production commit `90405b3fb7d2539a2db8a2650946803bd63d495f`.

The standalone V5 server retains the complete supported V4 product contract. KEEP mature components where no performance/architecture reason for redesign is established. No V4 library, runtime, Graph or compatibility kernel is used. The installation takes immutable, verified source blobs from the reference commit into V5; compilation and execution are independent of the V4 repository.

## Decisions and dependency boundary

* `server_status`, `project_state`, `server_mode`: preserve values and state predicates exactly. Do not add another lifecycle state domain. Full lifecycle execution and state/action messages remain unimplemented.
* `json`: retain the event-streaming parser, JSON comments, UTF-8 and Unicode validation, typed scalar conversions, byte-offset failure ranges, no DOM, and writer state machine. The configuration loader depends on this stable interface, not on compiler or Graph.
* `filesystem_path`, `shared_memory_name`: retain strict path conversion and transient equivalence keys, same-filesystem replacement API, and shared memory naming rules. No SHM is created by this component.
* `configuration`: keep complete version 8/9 schema, ABI pack/target, SHM modes, filename policy, index mode, server identity/authentication, communication, startup, logging and telemetry settings. Parsing settings does not imply implementation of the configured service or startup mode. BUILD/REBUILD and old binary format compatibility remain explicit open scope decisions.
* Diagnostics remains operation-owned. The loader emits into the caller's collection, reports source ranges and does not overwrite a previously valid configuration on failure. Keep existing V5 registry correction unchanged.
* Root CMake directly attaches six implementation files (three core plus three Diagnostics) to executable consumers. No separate library or synthetic server executable. The original server configuration regression test is imported byte-for-byte; added tests exercise status/state, JSON, paths, configuration failure and correlation. Existing 80 Diagnostic checks are preserved.

## Scope and gates

Source identities recorded in `core-foundation-reference.json`. New root targets: `v5_core_contract`, `v5_server_configuration`, plus unchanged `v5_diagnostic_contract`. Passing these is foundation-only, not functional release qualification. No measured performance gain claimed. Project Configuration, compiler integration, auth/identity/license execution, TCP and runtime still need real implementation and regression gates. Full inventory mapping remains open.
