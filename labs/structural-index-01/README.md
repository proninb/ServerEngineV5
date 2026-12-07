# V5 Structural Index Lab 01

Full PUBLISH research; not a production Graph, persistence format or parser.
All arms rebuild the same frozen declarative model from semantic-model-01.

- CSR: unchanged reference index, one ordinal per incidence or contribution.
- Range: logical traversal twice; per-key intervals if two words per interval
  beat one word per ordinal, otherwise dense ordinals.
- Rule: compile file/fixed-root selectors once per used Type, then associate
  each domain with selectors and its whole target range. Rank/unrank with
  sorted omitted rule ordinals. No expansion of successful direct runs at
  index construction. Mixed and low-payoff domains use dense CSR columns.
  Merge dense ordinals with structural descriptors in logical order. Same
  object source/target is counted once. Query callbacks stream every logical
  WHERE; no temporary result vector. Immutable borrowed model must outlive index.

The rule path currently compares selector/descriptor payload against a lower
bound of CSR handle payload, not measured costs. Plan capacity slack and
common offset arrays may reduce savings. Selector metadata uses sorted
intervals; scattered producers may require individual ordinal intervals.
No promised optimal policy for arbitrary input. All-dense case uses original CSR.

## Measurement

Five measured rounds by default plus warmup, rotated arm order. Each arm
rebuilds the model, verifies scan/random digests and then creates index.
`prep_ms`: common Prepared input validation (fixture generation excluded).
`build_ms`: model creation; `index_ms`: entire index construction, including
selector preparation, allocation and fill. Pre-index scan/random verification
is untimed and warms the model; same procedure for every arm. `object_ms` and
`file_ms`: ordered enumeration over all keys with digest and counts.
`lookup_ms`: decode Links for first 128 objects plus file 1 (same digest as
previous lab). `sample_ms`: 2048 deterministic object queries with full decode.
`model_bytes` / `index_bytes`: vector capacity payload (not process peak or
allocator metadata); temporary build allocations not included. `direct_runs`
/ `fallback_runs`: structural domains actually indexed directly or expanded.
Prior Windows benchmark digests are frozen for both sizes. New sample digest
and incidence/contribution counts must agree with CSR. Tests additionally
compare complete ordered lists with a dense model oracle for 212 inputs,
including randomized override patterns, fixed external roots, empty/full
suppression and high-cardinality fallback. Not a V4 semantic oracle.

Large targets: repeated index <=10 MiB, <=10 ms; combined build <=12 ms,
model+index <=11.69 MiB. They are reported separately from correctness PASS.
