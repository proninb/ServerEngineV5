# ADR 08 — Physical representation and LOAD boundary

Status: accepted scoped; native ABI and production artifact trust remain open.

The Windows V5-PHYSICAL-MODEL-LAB-01 Standard and Large results establish
logical/state equivalence within the synthetic direct-link model. Keep dense
and structural physical programs. Do not select full initial images as a
mandatory representation. Sparse images remain an optional research candidate.
The 12-million-link repeated case reduced the encoded physical artifact from
91.559 MiB to 0.753 MiB and physical preparation from 58.96 ms to 0.644 ms.
The apparent LOAD simulation improvement (62.851 to 29.097 ms) is mostly
artifact verification, not memory restoration. Validation medians were
34.3315 and 0.121 ms; execution medians were 8.4935 and 9.3795 ms.

## Identity and publication boundary

Use the existing PROJECT_ID concept for project identity. In V4 checkpoint
90405b3fb7d2539a2db8a2650946803bd63d495f, the verified persisted pair mechanism
is the 128-bit PublishID in persistence/publish_generation.hpp; resident
creation rejects unstamped or mismatched generations. In V5, a stable
PROJECT_ID and a per-publication identity are distinct if PROJECT_ID remains
stable across PUBLISH. If PROJECT_ID is defined as unique per successful
publication, one identity can serve the publication role; avoid redundant
fields. Final wire/persistence naming and lifetime policy remain to be fixed.
Matching identity proves association, not payload integrity or authenticity.
For a trusted immutable publication, semantic correctness is established once
at PUBLISH, and LOAD must not repeat per-link semantic resolution. A constant
fixture generation in this lab is not the production identity mechanism.

## Boundary

PUBLISH performs full semantic compilation, ABI layout, physical compilation,
and semantic/physical correctness verification before sealing an artifact.
LOAD restores an existing generation; it does not recompile Source or repeat
semantic resolution. Do not assume a trusted producer from a filename, a
header flag, or a noncryptographic checksum. Check format, ABI, generation,
lengths, integrity and memory safety before using external artifact contents.
A future authenticated immutable artifact mechanism may justify eliminating
redundant per-record validation, provided its complete trust and lifetime
contract is established. No such mechanism is implemented by this laboratory.
Do not bypass verification for an untrusted input. Report verification and
memory restoration independently; report their sum as well. Never label the
restoration-only timing full LOAD. Include fixed-address mapping, page faults,
zeroing and materialization in restoration. Disk I/O, lifecycle, real task
activation and end-to-end TCP timings require a later production experiment.

BUILD/REBUILD remain out of scope. V4 remains the semantic oracle, unchanged.
