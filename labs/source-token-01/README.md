# Source Token 01A

Core implementation: `compiler/source/source_tokens.hpp`. Standalone C++20
lab, no external libraries. Builds three arms: per-file serial, exact-content
serial, exact-content parallel. Every arm reads the same ordered manifest anew;
repeated identical path occurrences are read once in all arms. Exact interning
hashes bytes then verifies byte equality. All logical token spellings, flags,
file/occurrence ordering, raw text, physical lines and splice maps are compared
exactly inside each round in addition to a deterministic regression digest.

Synthetic workload: Standard 512 files × 24 field pairs, Large 3815 × 48.
Unique = all bytes unique; Repeated = 8 content blobs; Mixed = half repeated;
Near = only comments differ (no byte reuse). The count of files is a synthetic
scale choice, not a reproduction of UnitProXL. The snippets are token fixtures,
not a semantic compiler oracle. Round zero warmup; subsequent rounds measured;
rotate arm order. Real mode uses explicitly supplied ordered TSV manifest.

`total_ms` includes file acquisition, exact interning, lexical preparation and
lexing. `verify_ms` is separate. File I/O is warm-cache after fixture generation;
serial acquisition is intentional. Storage is an estimated sum of string/vector
capacities and record/container storage, can double-count SSO capacity; excludes
allocator overhead, transient hash tables, threads, the retained comparison arm,
input manifest, executable and RSS/Peak Working Set. No token copy per occurrence.
Hash work is measured even when it does not save memory. Thread startup is included.

## Real source audit

Use a UTF-8 TSV file, with one ordered root occurrence per line:
```
H<TAB>Types/base.h
S<TAB>Objects/object.cpp
```
`<TAB>` means a literal tab. Use forward slashes, relative paths, no `..` or
absolute paths. H and S are caller labels. Repeated paths are allowed. No source
modifications, include expansion or automatic enumeration. The benchmark reports
first failure in acquisition order, or lexical error in file order and raw byte
offset. The lexer rejects unsupported syntax; no silent recovery. It scans the
entire supplied raw corpus, including inactive preprocessor branches. `#include`
headers are tokenized, not opened. Input paths, raw content and lexical context
are not interchangeable. See `architecture/12-source-token-decision.md` for limits.
