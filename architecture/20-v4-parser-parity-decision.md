# V4 parser parity — stage 1 (2026-12-07)

Reference: ServerEngineV4 `codex/publish-pls09-checkpoint`, immutable commit
`90405b3fb7d2539a2db8a2650946803bd63d495f`. PUBLISH uses Header/Source Parser V2,
not the legacy parser. V4 is the language/semantic reference, not the physical
Graph representation. Do not select semantic behavior to conceal unsupported code.

## Identity

V4 `header_templates_v2.inc` `parse_using()` calls
`G.define_intrinsic_alias(identity, intrinsic, handle, true)` for scalar using
aliases; `graph.cpp` distinguishes nominal_scalar and intrinsic_alias. V4
`test_header_templates` explicitly tests distinct specializations for `short`
and `PLC_INT` and stable reuse for repeated identical arguments. V5 previously
collapsed aliases following ordinary C++ identity. That is not V4 semantics.
The real Header audit selects `IdentityPolicy::v4` explicitly. The previous
`cpp` policy remains available for historical native-C++ comparisons, not as a
fallback. Scalar alias identity and ABI storage geometry are separate. Pointer
and bounded-array using aliases share their target as V4 does. Non-nominal
typedef names are retained in the alias table; their complete V4 Graph metadata
projection is still open. Full persistent WHO and WHERE allocation is not done.

## Scopes

Namespace declarations reopen a scoped qualified-name catalog. Lookup first
resolves the leading component in the nearest lexical scope, then uses qualified
names. Template arguments resolve in the use scope; the template body resolves
in its declaration scope. Direct class template self references work. Scope
identities are local qualified paths, not persisted WHO IDs. Full nested record
scope, enum scope, overload lookup, and Source endpoint scope are not certified.

Constructor initializer lists and a bounded set of operator declarations can be
captured in V4 mode; constructor assignments, binding, overload semantics, and
failure precedence are not implemented. Captured tokens do not establish
semantic correctness. Never publish a production Graph from this lab.

## Source-grounded coverage

`v4_contract_audit.py` reads exact Git blobs from the V4 pinned commit. It extracts
41 Header template, 22 Header literal/static, 15 Source template, 49 observational
Header support, and 22 constructor cases. This is a 149-case inventory, not the
complete V4 suite. Header outcome comparisons are distinct from construction or
semantic equivalence. Source and constructor cases are DEFERRED. Optional live
V4 oracle builds the existing frontend regression target from an exact clean
tracked checkout and compares its 49 PUBLISH_V2 matrix outcomes. The canonical
semantic projection is not compared yet. `--require-full-parity` fails closed.

Keep the optimized V5 source frontend, structural Graph and physical plans.
Implement missing semantic stages using source-derived contracts before PUBLISH.
