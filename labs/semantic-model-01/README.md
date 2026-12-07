# Semantic model laboratory 01

Independent C++20 model, not a parser or production Graph. Scope: resolved
relationship storage and query contracts. One-based object/type/link WHERE;
nominal WHO separate; paths are opaque already-resolved IDs (not checked against
member definitions). A rule has a current-object or fixed-object source and
current-object target; explicit links can connect arbitrary roots. For this lab,
explicit links in input order precede default links in object/rule order;
explicit targets suppress matching defaults. Duplicate explicit targets rejected.
This is a **lab** ordering contract, not proof of exact V4 override/order semantics.
One producer file per link; no multi-producer/position provenance, actual ABI,
member/base definitions, pointer dereference execution, dead slots, persistence,
SHM, TCP or task execution. These require subsequent oracle-backed stages.

## Arms
- Dense: pre-sized direct logical records, sequential suppression of overrides.
- Exact: nominal Type + exact ordered exclusion signature -> shared effective
  recipes; full key equality (no hash collision issue); one range per root.
- Declarative: original Type rule table plus per-object exclusions and range.
  Sequential group iteration avoids expansion; random unrank walks exclusions.
- Both structural arms use coalesced dense ranges for Types with one instance;
  no global interning across nominal Types. Sharing decision is provisional, not
  a measured optimal cost threshold. On all-dense cases no directory allocated.

All arms own common definition and identity columns. `model_bytes` counts vector
capacity times element size, including WHO lookup and common metadata;
`relation_bytes` is additional relation storage. `index_bytes` is common eager
CSR for both object incidents and producer files, deduplicating same-root incidents.
Model+index excludes input fixture, shared preprocessing, temporary maps/cursors,
allocator overhead, vector object headers and RSS; NOT persisted image size.
`prep_ms` is shared input checking / override preparation, performed once per
fixture, NOT per arm. `build_ms` excludes fixture creation and shared preparation.
Full scans, 100,000 deterministic random logical lookups, eager index build,
index ordinal traversal, actual indexed link lookup for first 128 objects and
file 1 are measured separately. All arms compared by count and ordered digests;
small unit tests compare exact records and indexes against an independent naive
oracle. Hash equality alone is not production semantic proof.

Fixtures: unique nominal Types, repeated Types, 50% mixed, varying overrides.
Standard 6,000 objects x 64 rules; large 30,000 x 400 (up to 12M links, can need
more than 1 GiB memory). No real PLC/RLL claims. First round warmup; arm order
rotates; model destroyed between arms. No pass/fail speed gate; measure tradeoffs.
Compare with V4 only after actual oracle, parser and materialization integration.
