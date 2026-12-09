# Header Parser execution

Keep one physical token stream and one Project catalog. The cursor borrows the
current immutable run's word span and snapshot. Validate its range and resolve
the file/occurrence/replacement at run entry, retain bounds checks at decode,
and dispatch semantic reuse events only at run boundaries. A failure clears the
output and remains sticky. No eager token expansion or additional catalog.

The record-local member name index is append-only and exact: 32 inline slots,
open addressing below half full, geometric growth for wide types. Ordinals and
semantic data remain in the existing member/value arrays. No global cache or
persistent duplicate index. A named type only needs namespace lookup if a
qualified continuation actually follows; unknown-name diagnostics still occur
before consuming the offending token. Preserve namespace priority on qualified
lookup. Scalar alias spelling classification is skipped when WHO is known.

Separate opt-in systematic samples (one in 127 calls) for cursor, identifier
intern, parse_type, visible lookup, constructor and record. Inclusive wall
clock measurements overlap, include clock overhead and must NOT be summed or
subtracted from production timing. Counters include scope probes, template
replay tokens, member insertions and record index growth. No clock reads in
unprofiled production parsing. No new storage or ABI format.

A = exact previous Direct Execution 02 B, B = candidate. Same Header semantic
and ordered binding digests, alternate warmup + measured runs. Strictly lower
median and no increased Path/Object capacity required. Previous real V4 core
comparison is historical, optional rerun has scoped parity only. Source, full
Source Map, object link materialization, compiled/runtime encoders remain out
of scope. Bulk COPY_BYTES not implemented; ordered scalar writes preserved.
