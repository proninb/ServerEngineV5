# Prepared semantic type destination (01A)

Baseline V5 ef19005354479197d9265eaa1e8e8eb8dd5922ed; frozen V4
90405b3fb7d2539a2db8a2650946803bd63d495f. This is an initial production
semantic destination, NOT a complete Header Compiler. The vertical slice remains
unchanged and experimental. No new grammar parser and no V4 kernel linkage.

## Source-grounded constraints

- V4 `type_ref.hpp`: 2-bit kind, 30-bit payload, intrinsic IDs, named WHO slot,
  derived canonical slot, 64-bit array extent. Keep semantic type distinct from
  intrinsic storage and native ABI layout. Preserve aliases as distinct WHO.
- V4 `graph.cpp`: forward struct/class declaration compatibility, union
  restriction, ordered bases, inherited polymorphism, repeat-definition equality,
  scalar alias kind, indexed member slot and array origin; checked derivation
  rejects reference-to-reference/pointer-to-reference and void array/reference.
- V4 `construction_value.hpp`: zero != explicit numeric zero; retain all value
  kinds and bits. Type-local member binding operand is one-based even though
  member index is zero-based. V4 Header already stores such defaults by type.
- Direct `G.*` calls in Header Parser V2 and template include are inventoried by
  `contract_audit.py` against pinned Git blobs, with source locations and open
  migration targets. Inventory is not behavioral analysis of every helper.

## Model

Named types reference existing `identity_space` and `string_table`, not separate
catalogs. One direct WHO-slot index, contiguous member/base/instruction arrays,
compact derived expression index with full-key collision equality. Each type owns
ranges, not per-type vectors. Omit only canonical all-zero construction value;
retain explicit numeric zero. Sorted name-to-local-index column is a candidate
lookup strategy, not an established performance win. It uses eight bytes per
member; sparse construction program uses twenty bytes per nonzero instruction.
A dense sixteen-byte construction column can be cheaper at high instruction
occupancy; do not assume structural representation always uses less memory.

Single writer, deterministic allocation order. Prepared declarations can be
consumed directly; append Source specializations without replacing existing
records. Views invalidated by mutation. Producer spans must not alias repository
storage. Definition conflicts leave published records unchanged. This API is
checked, not the exact trusted V4 `define_resolved_record` producer contract;
malformed duplicate fields and foreign WHO are rejected explicitly. No hidden
semantic second pass or object-level materialization. No persistent lineage yet.

## Explicitly open before full Header Compiler

Enum definitions and lookup, namespace/alias parser resolution (including
non-nominal typedef), template definitions and instantiation, source provenance,
static object domain, endpoint path and constructor program semantics, complete
literal/attribute/operator/record grammar, parser/PP diagnostic precedence,
source integration, real UnitPro qualification. No ABI, BUILD/REBUILD, compiled.bin
or runtime.bin change. Do not run this type destination as a parallel parser.

## Gate

Full V5 CTest 13 tests, original V4 type-domain operation sequence in separate
oracle executable with pinned sources. Compare statuses and type/member/derived
projection, including 20,000 array shapes and exact reuse, aliases, forward
records, inheritance, index slot, construction bits and redefinition. Native
contract additionally checks sparse storage, no publication on duplicate fields,
append-only extensions. This is API parity on tested operations, not V4 language
parity or a performance benchmark. Next milestone: migrate original Header
Parser V2 action families into this domain after remaining destination contracts
are implemented. Keep the original language regression suite as the gate.
