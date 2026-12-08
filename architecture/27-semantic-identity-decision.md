# 27 — Production semantic identity (fresh PUBLISH)

Implementation candidate on accepted `316464491389794e2606a30fd68bd01b57c0889b`.
Reference V4 `90405b3fb7d2539a2db8a2650946803bd63d495f`: string_id,
string_table, identity_space. Fresh mode only; persisted lineage deferred.

- Same 1-based canonical spelling IDs, 32-bit FNV-1a (zero normalized to 1),
  full equality on collisions, append order, exact nonempty bytes, 32-bit arena
  bounds. Trusted prehash requires the correct lexical hash. Arena views are
  borrowed until insertion; substring reinterning is safe. No global cache.
- WHO is `(parent WHO, string_id, kind)`; same 30-bit slot / 2-bit kind,
  intrinsic root slot 1, separate 8-byte records and byte-sized kind table.
  Namespace/type/object with the same name are distinct. `find` never inserts.
  Generic parent legality and redeclaration semantics are the parser's job.
  Out-of-domain enum values are rejected; they are not valid V4 declaration
  kinds. Allocation failure leaves logical records unchanged.
- Retain 8-byte open-address index slots, maximum 50% occupancy. Reuse the
  initial miss position when capacity is unchanged, eliminating the second
  lookup on insert. Rehash when necessary. Single owner, deterministic order.
  No Graph WHERE, no physical layout, no dense graph staging.
- `semantic_token_input` lazily interns only the effective identifier from
  the already validated contextual cursor. Raw spelling, file_id, occurrence
  and source offset survive. EOF is success with invalid kind; cursor errors
  are sticky. No eager interning or WHO creation. Compiler will own scope,
  declaration, conflict and source diagnostic decisions.
- Numeric IDs match V4 for identical explicit table operation sequences only.
  V4 Header pre-merges physical local symbols in hash/length/spelling order,
  including some names not emitted by the preprocessor; lazy V5 consumption
  does not promise identical numbering for a whole project. Persisted WHO
  lineage, exact ordering requirements, and nominal alias/template identity
  must be qualified during actual semantic compilation.
- Independent V4 oracle uses unmodified frozen Git objects, separate build.
  Shared driver tests collisions, growth, invalid keys, self arena views,
  packed WHO and reproducibility. Real replay is same V5 effective-identifier
  sequence for both tables, not an independent V4 semantic projection. Full
  real WHO equivalence cannot be established before a semantic compiler.
- Full Header/Source Parser, type system, templates, constructor semantics,
  ABI, provenance/diagnostic precedence, persistence, BUILD/REBUILD and
  release remain open. No claim that frontend 84.69 ms includes this work.
