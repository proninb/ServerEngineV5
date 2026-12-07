# ADR-07 — Semantic relationship and query model

Status: ACCEPTED SCOPED (2026-12-07). Full PUBLISH / LOAD only; BUILD deferred.

Select dense direct path for unique relations, declarative rules/domains/ordered exceptions for shared relations, dense CSR for dense data and Rule Index for structural domains. Exact and Range Index remain lab comparators, not selected production implementations. Do not expand structural relationships merely to index them. Preserve logical Link WHERE, override precedence, nominal identities, ordering and provenance. Do not infer V4 equivalence from the synthetic contract. File query/lookup cost remains an open issue; do not optimize before physical feasibility is known.

## Evidence

MSVC Large structural-index results: `results(20261207-112635-516229).zip`, 12,000,811 links per workload, 72 samples. All five digests plus counts match across all arms; prior semantic scan digests are frozen by the next lab. All four Repeated performance targets pass in the supplied summary.

| workload | CSR index ms | Rule index ms | Rule index MiB | Rule build+index ms | paired query ratio |
|---|---:|---:|---:|---:|---:|
| unique | 49.7020 | 49.5212 | 95.908 | 109.0642 | 1.0037 |
| repeated | 48.0261 | 1.3324 | 4.653 | 2.0770 | 1.0420 |
| mixed | 47.6337 | 25.9277 | 50.359 | 55.3870 | 1.0236 |
| exceptions | 48.7672 | 1.5367 | 4.970 | 2.6283 | 1.1333 |

These are medians, not full PUBLISH, not peak memory. No real PLC/RLL/Mixed oracle. Prior sources remain frozen.

## Next experiment

Physical-model-01 consumes the accepted declarative view without forcing logical traversal on structural domains. Compare dense physical offsets, shared physical recipes, full initial image and sparse initial image. Initial image is built anew during each PUBLISH simulation; no prior-run cache. Measure encode/integrity, allocation and materialization independently. The first lab only supports synthetic uniform 64-bit direct-value/reference slots and fixed synthetic address tokens. Native ABI, reference chains, pointer/null semantics beyond fixture, constructor order, actual Windows SHM, durable persistence, task activation and V4 equivalence are future gates. No production format selection.
