# Header identity execution 04

Canonical spelling and WHO remain unique, append-only and ordered. The semantic token input has a bounded root-local 2048-entry exact spelling cache (48 KiB on x64). It borrows immutable source/configuration spelling; sampled prefix/suffix/length select a candidate, full equality is required. Misses use the unchanged canonical string table. No cache outlives a root or owns WHO.

The existing identity kind byte uses its unused bits to indicate child declaration kinds. Root has a separate byte. A bit is published only after successful WHO insertion; no identity erasure is introduced. Visible resolution validates the input once, walks the existing parent chain and skips impossible index probes, retaining nearest-scope precedence. The mask does not cache negative names and requires no invalidation. Hash collisions still use exact identity comparison. Canonical IDs, record layout and declaration order are unchanged. No second identity index.

Diagnostic sampling counts all identifier accesses and exact cache hits/misses; scope visits and actual index probes are distinct counters. Timed A/B is uninstrumented; the separate profile is not the performance gate. Full PUBLISH parity remains outside this scope.
