# V5-00 — Architecture contract

Status: PROPOSED FOR REVIEW. Scope: full PUBLISH, LOAD and UNLOAD only.

## Product contract

- A Server hosts one active Project. PLC, RLL and mixed projects are applications of the same supported language and object model. No PLC-specific execution logic in the compiler.
- PUBLISH constructs a fresh project from configured sources; no previous-generation compilation result, incremental build or persistent compilation cache is needed or credited toward the target.
- LOAD uses the published artifacts and configuration, not Source parsing or semantic compilation. UNLOAD releases project-owned state, mappings, tasks and subscriptions while preserving the server listener and eligible existing TCP sessions.
- WHO identifies the semantic entity; WHERE is its logical location within the defined identity lineage. Neither is a native pointer nor an SHM offset. Preserve identity, reference meaning, ordering and query behavior on equivalent inputs. Specify the scope of stability across fresh PUBLISH separately from future update operations; do not silently promise incremental stability from this design.
- Preserve supported V4 language semantics, ABI and external Task protocol. C++ source syntax is not permission to invent unsupported C++ features. Derive exact acceptance and rejection rules from V4 tests and implementation.
- Preserve reference/pointer distinction, nullability, aliasing, default initialization, constructor ordering, explicit overrides, arrays, inheritance, enum and static storage semantics within the supported language slice.
- Keep source provenance sufficient for the observable diagnostic and query contract. Preserve duplicate/order semantics when observable.

## Non-goals

BUILD, REBUILD, incremental compilation, previous PUBLISH cache reuse, a full general C++ compiler, application-specific macro optimizations, rewriting TCP/authentication/tasks for their own sake, and backward binary compatibility with V4 persisted formats. Any external consumer requiring the old binary format needs a separately approved compatibility plan.

## Publication boundary

Retain explicit PUBLISH/LOAD/UNLOAD transitions and V4 server-state behavior unless an approved contract change is documented. V4 full PUBLISH currently removes the previous artifact set before construction; this proposal does not decide failure rollback or an A/B publication scheme. Prevent a partial/mismatched generation from becoming active. Both persisted artifacts must carry compatible generation, ABI and schema metadata. Exact crash/durability policy is a design decision requiring review, not a performance shortcut.

## Hard gates

1. Semantic and observable query equivalence to V4; include negative cases and declaration visibility, not just successful counts.
2. SHM byte/semantic equivalence for defined object values and references at the same supported ABI/base. Normalize only explicitly documented nonsemantic bytes; no broad masks hiding defects.
3. No loss of Task ABI, scheduling contract or variable access; same connection after UNLOAD/LOAD where V4 supports it.
4. Deterministic artifacts or precisely specified nonsemantic differences; verify repeated runs and worker counts.
5. Dense/unique workloads have a low-overhead direct path. Sharing must be optional and supported by measured cost.
6. Separate V5 repository. No writes to V4. No production migration before qualification.

## Open questions

Exact ID ordering across fresh PUBLISH; error selection/order; supported declaration/constructor subset; provenance granularity; artifact failure and durability policy; which external consumers read artifacts directly. These must be settled by oracle tests before format freeze.
