# V5-04 — Oracle and qualification

## Fixtures

| Family | Purpose |
|---|---|
| Minimal scalars/references/arrays/bases | ABI and construction correctness |
| Unique Types and Links | direct-path cost, no sharing assumption |
| Repeated Types and rules | structural efficiency |
| Deep nesting and wide Types | recursion, dependency and range bounds |
| Mixed unique/repeated | adaptive representation |
| Alias/pointer/reference chains, nulls | binding semantics and ordering |
| Overrides, constructors, static objects | default and exception precedence |
| Contextual includes, macros, templates | scope and preprocessing semantics |
| Negative and malformed input | V4-compatible acceptance/rejection |
| Actual UnitProXL | historical large benchmark |
| Actual PLC, RLL, Mixed | representative external workloads, once supplied |

Synthetic fixtures must not be presented as real RLL/PLC projects. Obtain actual workloads before claiming general performance results.

## Equivalence checks

Pin V4 commit/build settings and inputs. Compare logical identities and WHERE mapping/order under the agreed fresh-PUBLISH contract, Type/member/base descriptors, all logical relations and initializations, provenance and errors. Compare ABI sizes, alignments and offsets and defined SHM values/reference targets. Validate queries (including GET_LINK) and external Task access/behavior. V5 binary format may differ; raw artifact byte equality to V4 is not the required oracle. V5 determinism across repeated runs is required modulo documented generation-specific data.

Test no reliance on prior artifacts for full PUBLISH. Include zero, sparse, dense and unsupported cases; overflow and invalid ranges fail closed. Exercise different workers, repeated fresh generations and LOAD from produced artifacts, including corruption and mismatched generations. Retain raw results and input fingerprints.

## Benchmark design

Same hardware, OS/toolchain, ABI, source files, license/task settings, server lifecycle, warmup and workload. Interleave V4 and V5 runs, use separate artifact directories and unique generations; compare paired elapsed times and report distribution, CPU time, peak WS/private bytes, page faults, artifact sizes, query latencies and UNLOAD resource drift. Report warm LOAD and cold LOAD separately. Begin with at least 10 measured pairs for performance qualification and increase repetitions for noisy results. No speedup claim from diagnostic-only runs. PUBLISH and LOAD must include their full existing externally visible completion boundaries.

Proposed gates (subject to review): unique workloads should not regress materially in PUBLISH/LOAD/query latency; target <=5% median regression and investigate noise/tails. Task execution and lifecycle must pass semantic gates first. Existing V4 quiescent Private Bytes drift target <=128 MiB is a reference lifecycle gate; apply equivalent test conditions. Performance gains on one workload cannot waive correctness or generality.
