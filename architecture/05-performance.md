# V5-05 — Quantitative architecture budget

Historical UnitProXL TCP baseline (previous V4 experiment `results(20261207-013306).zip`, checkpoint 90405b3f). No new run was performed for this design. Times are rounded historical medians; diagnostic phase medians are approximate decomposition of production wall time, not an exact sum of one run.

| Metric | V4 historical | First engineering target | Stretch target |
|---|---:|---:|---:|
| Full PUBLISH | 3381 ms | 2272 ms | 1691 ms |
| Warm TCP LOAD | 425 ms | 340 ms | 213–250 ms |
| Artifacts | 842 MiB | 500–600 MiB | 450–550 MiB |
| Peak WS | ~1766 MiB | Measure | <=1300 MiB (aspirational) |

## PUBLISH stage budgets (ms)

| Stage | V4 | First | Stretch |
|---|---:|---:|---:|
| Header | 789 | 400 | 300 |
| Explicit Source | 440 | 250 | 180 |
| Deferred binding work | 418 | 230 | 150 |
| Other semantic | 68 | 60 | 55 |
| Persistence/physical critical path | 734 | 480 | 320 |
| Resident | 468 | 420 | 350 |
| Activation | 231 | 200 | 145 |
| Other | 232 | 232 | 191 |
| TOTAL | 3380 (rounding) | 2272 | 1691 |

These are required budgets, NOT a predicted or achieved speedup. Parallel lanes and removed barriers must be modeled by the maximum dependent path, not summed independent savings. At unchanged costs, overlapping a ~320 ms encoding group with ~297 ms layout/physical group has an ideal reserve of ~297 ms; not an independently additive gain. New representations and overlap affect each other.

## Data-size evidence

Historical counts: logical links 14,719,588; dense links 1,900,973; structural logical links 12,818,615; recipes 509,930; ranges 30,364; directory 57,499 entries. These are workload-specific historical counts, not universal requirements.

Dense semantic payload: 14,719,588 * 16 = 235,513,408 bytes. Existing structural payload model: 1,900,973 * 16 + 509,930 * 12 + 30,364 * 16 + 57,499 * 4 = 37,250,548 bytes (~35.52 MiB); saving ~189.08 MiB. Excludes format headers, alignment, modified indexes and new query costs. The measured logical count does not disappear. Physical model must prove eligibility before sharing; it still needs physical binding and writes. Provenance savings require a separate exact bidirectional query proof. No assumptions of structural reuse for unique workloads.

## LOAD budget

For LOAD, parser/semantic/physical compilation acceleration is irrelevant directly. Compare execution programs and initial image variants, including the cost transferred to PUBLISH. 425 -> 340 ms means saving 85 ms; 425 -> 213 ms means saving 212 ms. No stage attribution sufficient to guarantee those savings is available here. Measure LOAD-specific mapping, validation, first touch, object/link/init work, bindings and activation independently. No use of PUBLISH resident timing as LOAD timing.

## Decision metrics

Complete time, CPU work, memory traffic, peak resident/private memory, artifact footprint, query cost, Task behavior and lifecycle. Prefer Pareto improvements, and document workload-dependent tradeoffs. No architecture is declared optimal solely from compression or a modeled speedup. Do not count incremental caches in any PUBLISH target.
