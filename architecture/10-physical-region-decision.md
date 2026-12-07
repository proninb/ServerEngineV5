# ADR 10 — Parallel SHM and destination-oriented physical programs

Status: Parallel SHM accepted within the tested native ABI contract. Direct region format is an experimental candidate; selection requires MSVC qualification.

Evidence: `results(20261207-122727-723505).zip` (Standard) and `results(20261207-122828-119145).zip` (Large), both MEMORY_ARCHITECTURE_LAB_PASS_SCOPED. Large Unique: copied partition preparation 57.7319 ms, producer 151.6406 ms, verified restore 25.7921 ms. Large Repeated: producer 0.8126 ms, verified restore 24.8243 ms. Parallel first-touch wins against serial in all four Large workloads. Do not confuse verified restore with full TCP LOAD or first TASKMAIN.

## Decision

- Keep one native fixed-address anonymous shared mapping per loaded project. Initialize in parallel with disjoint page ownership and preserve complete object boundaries. Stop/join all accessors before release. Fresh LOAD after mutation restores the published initial state. No general Task lifecycle implementation in this lab.
- Full Initial Image and mapped working image are not selected for the main architecture. The tested implementations increase producer time and file size without winning against parallel anonymous memory. This does not rule out other filesystem mechanisms in later research.
- Remove the copied worker-local physical record lists. Compile dense exceptions and unique defaults directly into destination regions. Shared recipes stay global; region-local domain descriptors and omissions point at them. One immutable encoded physical representation is independent of worker count. Directory and preparation metadata are permitted; no second full direct-record allocation. The lab format is not yet the production `runtime.bin`.
- Region boundaries are page-aligned whole-object boundaries for this homogeneous native fixture. Production needs variable-size/alignment-safe grouping, page conflicts, large objects and load balancing across heterogeneous types. Regions may be grouped into runtime lanes without rewriting the artifact. Preserve semantic logical WHERE and provenance independently of physical order.
- The compiler must prove disjoint writes, overrides, immutable address calculations and phase dependencies before parallel execution. A global join/barrier separates writes from operations reading other regions. Local chains in the benchmark can be fused; a small cross-region alias test runs after the barrier. General dependency scheduling is NOT implemented here.
- PROJECT_ID identifies the project; publication generation is distinct if PROJECT_ID stays stable. Semantic correctness is decided at PUBLISH. The lab uses an inherited test generation and a noncryptographic checksum; safe handling of external artifacts, durable persistence and compatibility are still open. Measure validation and already-verified native restore separately. No BUILD/REBUILD or incremental reuse.

## Experimental acceptance

At Large Unique on Windows: preparation/partition <=5 ms, additional copied physical record bytes =0, total measured producer <=100 ms, verified restore <=30 ms (performance targets separate from correctness). A/B against the copied partition baseline, all four workloads, identical native oracle and previous MSVC digests; external mutation followed by fresh reload. Additionally compare 1/2/4/8/16 workers on the identical encoded artifact, with full byte verification. Do not infer real project PUBLISH/LOAD timings from the lab.
