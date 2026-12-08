# V5-25 — Production frontend physical preparation (01A)

Status: implementation candidate; not a full frontend or release qualification.

Reference V4 `90405b3fb7d2539a2db8a2650946803bd63d495f`. Accepted V5 base `c1518e88f5287d892d40fac74b0ae9d8bd4d1906`.

The laboratory frontend is not a V4 lexical/preprocessing oracle: it rejects raw strings and accepts line splices; the V4 lexer recognizes raw strings and rejects line splices. The lab's macro expansion and #if semantics also exceed V4's restricted semantic preprocessor. Do not accidentally change the language by moving the experiment wholesale into production.

- Retain the exact V4 scanner body and lexical kinds; remove optional semantic symbolization and alternate writer modes. Use the V4 compact 4-byte encoding with full-width escape words and directive anchors. No V4 linked kernel, duplicate production lexer, or C++ library target.
- Reuse Project Configuration's existing path lookup and physical `file_id` domain. Move the lookup to the composed configuration, retain it while physical closure extends the same catalog. Project Tree and declaration roots remain unchanged. Physical include candidates are stored by source ID and directive order; only future contextual preprocessing may publish active dependency edges.
- Each acquired file has one immutable heap-owned string snapshot in the Project Configuration. Snapshot objects remain stable as the slot vector grows. Configuration is move-only to prevent accidentally duplicating ownership. Assign snapshots use the same store. On a root lexical failure, bytes move into diagnostic ownership; no second copy for rendering. Future active include error reporting must preserve this invariant.
- Parallel read + lex per frontier, join before ordered publication. Report root acquisition failures before lexical failures. Traverse direct include anchors rather than all ordinary tokens. Quoted: local then ordered configured directories; angled: directories then local fallback; absolute: direct. Resolve existing physical IDs with production path equivalence. Failed speculative includes are retained for contextual execution, not diagnosed prematurely. Physical discovery does not execute directives or macros.
- Reference lexical validation uses separately built, unmodified V4 compact scanner in a validation-only executable; compares tokens, error reason/range, anchors, and status with V5. Real input comparison is outside timing. Original frontend regressions requiring Graph/semantic state remain deferred until their production counterparts exist.
- Measure composition, acquisition+lex, candidate discovery, total separately. Physical closure includes work outside the prior 318.36 ms lab acquisition subtotal; do not compare it directly to the 838.01 ms complete lab frontend. Real PUBLISH, full V4 diagnostic/error precedence, Source/Header contextual semantics, macro provenance and active dependency publication remain unqualified.

Next: 01B native restricted contextual preprocessor with V4 Header and Source contract audit, Compact Token Runs, diagnostics and active dependencies. Full V4 parity must be proved before acceptance of Production Frontend.

## FIX1 — Project JSON snapshot freeze boundary

The existing loader takes `std::string&` so a rejected Project JSON can transfer its bytes to Diagnostics. Stage Project JSON in mutable, uniquely owned heap objects in the composer, with one temporary staging slot corresponding to each existing snapshot slot. After successful parse, move the unique pointer into `unique_ptr<const std::string>` before descending into children. No raw byte copies, no const_cast, no change to loader or diagnostic behavior. Header/Source/Assign snapshots remain directly immutable. No pending mutable object escapes a successful composition.

## FIX2 — Exact V4 unterminated-comment diagnostic regression

FIX1 built successfully under MSVC; seven existing CTest tests passed. The new physical contract incorrectly expected offset zero for `/* unterminated`. The frozen V4 scanner reports `position - 1`, length one, at EOF for this error. Preserve the scanner and diagnostic implementation; require offset 14, length 1, line 1, column 15, operation and descriptor identity, exact lexical error detail, and retained source text. This corrects the fixture, not production behavior. Full validation remains pending.
