# 17 — Frontend preparation (scoped)

The UnitPro FIX3 audit on MSVC processed 4 Header + 3,277 Source roots, 3,759 catalog files, 17,404,804 raw and 16,290,511 output tokens. Dense and Runs matched digest `50b13aeddbaed9c8`. One measured Runs round: acquisition 690.3868 ms, setup 1354.8246 ms, preprocessing 507.398 ms. No macro expansions were observed. This is not V4 differential qualification.

Accept scoped project configuration, independent root macro environments, no implicit host macros (`__cplusplus`, `_MSC_VER`), ServerEngine local include fallback for empty configured include directories. Runs are preferred for this workload; not a universal compression choice. Keep old paths for regression and baseline comparison.

The File Catalog is PUBLISH-local immutable data. Build one `FileCatalogIndex` after acquisition and optional prelude insertion. Its associated Store must outlive the index, Processor and Result, and neither Store contents nor index may be mutated while referenced. Each Processor still has independent macro, include-once, conditional and provenance state. The old Store constructor owns a per-root index for control comparisons. No global or incremental cache.

The no-intern Read/Lex pipeline registers unique paths and occurrences in manifest order, pre-sizes Blob storage, and runs independent checked read + lex jobs. Workers write only their own Blob and error/metrics slots. Join before exposing Store. Report acquisition errors first in catalog order, then lexical errors in catalog order, as the baseline does for valid-role manifests. Snapshot is still size/mtime checked per file, not a transactional project snapshot. No change to actual preprocessing, include resolution, semantic visibility or compilation root order. No parallel semantic commit.

A/B/C compare identical Runs representation, fresh acquisition per sample, rotating arms; raw source and per-root output/provenance digests checked outside measured preparation. Setup includes shared index construction. Absolute budgets acquisition <=300 ms, setup <=30 ms, preprocessing <=510 ms, total <=840 ms are hypotheses for the same UnitPro corpus, not correctness criteria. Directory scan/project composition and verification are outside measured subtotal. No content interning required in this arm; other workloads may benefit from 01A interning.

Next: 01C Type/Member/Base compiler after measurement; do not infer full PUBLISH from these scoped results. BUILD/REBUILD remain out of scope.
