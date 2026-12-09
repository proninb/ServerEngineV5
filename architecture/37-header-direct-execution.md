# Header direct execution 02

Keep the single Parser cursor, existing WHO/Type/Object domains, semantic reuse,
fail-fast candidate lifetime, owner-local override equality and ordered binding
occurrences. Accepted Compact C is the benchmark baseline, not old Direct A.

- Aggregate parsing records typed scalar leaves and selector ranges directly in
  the record-local arena; no per-leaf named path copy or second field lookup.
  Preserve validation at the existing member declaration boundary, before
  pending constructor operations. Indexed inherited private fields still fail.
- Character array construction resolves a constructor target prefix once, then
  emits byte scalar instructions, including NUL, in the same order. No full
  COPY_BYTES representation is introduced: overlapping scalar writes and
  cross-root equality remain unchanged. Static backing remains canonical.
- Fused borrowed type-descriptor member lookup avoids redundant WHO lookup;
  direct nested fields avoid allocating an ancestry vector. No new cache.
- Share a previously computed selector hash between local override dedup and
  optional bounded path sharing. Full equality still decides hits.
- Two short program selectors (kind 2 bits + unsigned offset 13 bits each) use
  the existing 32-bit endpoint handle's unused tag 2. Long/wide paths use the
  existing arena; object canonical endpoints explicitly reject this tag.
  Future program consumers must distinguish direct member, pair and path.
- Optional phase clocks for type/override/binding commit and pending resolution
  are invoked only in a separate profile run, never in benchmark medians.
  Remaining time includes parsing, token binding, aggregate capture, etc.

No persisted format has been qualified. No new library or independent Graph.
The optimization must pass exact ordered binding audit, core projection and
real A/B/C benchmark. A is the previously accepted selective C. B/C may win only
with lower Header time and no increase in measured Path/Object capacity. Full
V4 Source Map and instance-link parity remain outside this scope.
