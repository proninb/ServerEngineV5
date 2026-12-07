# ADR 09 — Native ABI and memory architecture experiment

Status: scoped acceptance of ABI/SHM 01; memory representation selection OPEN.
Reference: results(20261207-120723-007437).zip and results(20261207-120734-094166).zip.

- Preserve nominal identities, native x64 addresses, shared writable state across processes, zero/default semantics and lifecycle isolation. Keep dense and structural physical programs. Full PUBLISH only; no BUILD or incremental reuse.
- ABI/SHM 01 on MSVC demonstrated matching native initial state, fixed address child access and scoped logical equivalence. Large repeated: structural physical preparation 0.5934 ms vs dense 64.8364 ms, but verified restore 69.5219 ms vs 59.7532 ms. Do not attribute prior validation reduction to faster materialization. Page faults dominate initial writes in the fixture.
- PROJECT_ID identifies the project; publication identity distinguishes a generation if PROJECT_ID is stable. A matching identifier is not a proof of byte integrity. Semantic checks belong in PUBLISH. Safe LOAD policy for external artifacts remains open; the experiment measures same-run validated producer output, not hostile files.
- Compare serial shared memory, page-aligned parallel structural execution, initial image copied into anonymous shared memory, and separate file-backed writable working image. No mutable mapping of master image and no per-process copy-on-write. Count working copy creation, image generation and file write; count first external full-memory sweep separately from mapping. Verify original state again after mutation and UNLOAD. No permanent selection from synthetic results alone.
- Partition by complete objects and pages. Restricted fixture aliases are local, so no inter-lane dependency beyond immutable addresses. General ABI alias dependencies require separate scheduling proof.
- Windows file cache, durability, disk allocation, cold boot, task startup and real project distributions require separate qualification. Do not move first-touch cost beyond measured readiness and claim it eliminated.
