# V5-12 — Mapped formats accepted scoped; source acquisition and tokens

## Checkpoint

Windows Standard and Large persisted-format validation passed at
`2da67e0d8c00bae730ab808148709dd0e2e8ce66` (results 20261207-130536-844478 and
20261207-131644-117110). Schema 1 remains a candidate, not a frozen universal
binary ABI. Large Repeated combined mapped artifacts 6.84 MiB, producer
6.205 ms; verified native restore about 24 ms. Unique checked LOAD 265 ms
is dominated by integrity/structural validation. No semantic recompilation
on LOAD; PROJECT_ID/PublishID matching does not authenticate file bytes.
Production trust policy, full schema, and crash-consistent publication remain open.

## 01A: raw source boundary

- Ordered manifest occurrences and file identities are separate from immutable
  content blobs. Caller supplies root role H/S and order. Distinct declared
  relative paths remain distinct even when bytes are exactly equal. Repeated
  identical path occurrences share file acquisition, not semantic context.
- Full fresh acquisition each PUBLISH; no persistent token cache or BUILD/REBUILD.
  Compare bytes after hashing; collision must not merge different content.
- 12-byte token records: logical offset, length, kind and whitespace/BOL flags.
  Token spelling is a view into retained immutable text, no per-token string.
  BOM/splicing use sparse logical-to-physical offset corrections and a line
  directory. No normalized text copy for ordinary input without BOM/splices.
- Read raw bytes in manifest order, intern exact bytes, then lex independent
  blobs with configurable worker count. File/occurrence IDs and error selection
  are independent of worker scheduling. Data storage is scoped to one PUBLISH.
- 01A is not contextual preprocessing. Includes, macros, conditional compilation,
  include search paths, source visibility, `__FILE__`, `__LINE__`, and template
  context cannot be canonicalized by token equality. Consumers must combine
  file/occurrence identity, source position, and actual preprocessing context.
- The candidate lexer supports ASCII identifiers, pp-numbers, ordinary string/
  character literals, punctuators, comments, explicit include header-names,
  physical newlines and C++20 backslash-newline splicing. It intentionally rejects
  raw strings, Unicode identifiers/UCNs outside literals and unsupported bytes;
  phase-1 encoding validation, contextual header-names and complete translation
  phases are not implemented. Preserve EOF as-is; a later preprocessor supplies
  any required virtual newline. Unsupported input must stop, not be skipped.
- Acquisition assumes cooperative source stability throughout PUBLISH. File size
  and mtime are checked around reads; not an adversarial snapshot/locking proof.
  Manifest path identity is lexical and root-relative; Windows canonical physical
  identity, case aliases and hardlinks are a later policy, not semantic equality.

## Next

01B must model contextual preprocessing events and ordered visibility/dependency
edges before declaration resolution; macros and includes cannot be treated as
already resolved. Only then introduce general Type/Member/ABI definitions (01C),
object/initializer resolution (01D), rule binding (01E) and integration (01F).
No changes to V4, previous labs, server lifecycle or persisted schema in 01A.
