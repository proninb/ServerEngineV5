# Header compiler declaration migration (02A)

Status: implementation candidate, not a full-language production release.

Baseline V5 `8592bdd3aca138f574a9214e4a70684a462df32b`.
Frozen reference V4 `90405b3fb7d2539a2db8a2650946803bd63d495f`.

`compile_headers` is the intended single native Header compiler entry point. It consumes the accepted contextual token input in configured Header-root order and creates `header_compilation` owning the accepted String Table, Identity Space, Prepared Types and Semantic Objects. No Graph, no V4 compiled library, no dense per-instance expansion. Source is deliberately not parsed here. The previous experimental `header_source_slice` stays a regression-only target. Failure leaves the caller's output unchanged. The Source compiler must eventually consume the same owner, including derived aliases.

## Source contract mapping

Rules are manually adapted from frozen `header_parser_v2.cpp` (`parse_scope`, `parse_namespace`, `parse_intrinsic`, `parse_type`, `parse_type_tail`, `parse_array_suffix`, `parse_typedef`, `parse_enum`, `parse_enum_constant`, `parse_record`, `parse_member_declarator`, `parse_member_initializer`, `apply_record_operand`, `parse_static_object`) and `header_templates_v2.inc` (`parse_using`). Numeric decoding follows `prepared_include_v2.cpp`; scalar compatibility follows `construction_semantics.hpp`; enumerator range checks follow `enum_semantics.hpp`. Frozen source blobs are pinned by the installer. This is not a byte-identical port of those functions.

- Namespace scopes, intrinsic spellings, record/class/union declarations, multiple non-virtual direct bases and access specifiers.
- WHO-only record forward declarations, canonical named types, pointer/CV/reference types, bounded and grouped array declarators; bounded decimal arithmetic.
- Intrinsic typedef flattening, nominal scalar using aliases, canonical derived using aliases, identical scalar alias warning records.
- Named enums and underlying types, qualified/unqualified enumerator lookup, range checks and numeric defaults.
- Plain scalar defaults including float suffix rounding; member-local and forward-local reference defaults and Header-root-local static object reference bindings. Pending forward names use a keyed index. Source provenance is retained as declaration/dependency events, not full V4 Source Map equivalence.

## Explicitly not qualified

Template grammar/instantiation, constructors, method/operator/destructor grammar, nested records and aliases, aggregate/string/character initializers, relative aggregate bindings, cw::index attributes, full warning publication, Source Map and full diagnostic ranges/precedence (including PP versus semantic). The contextual projection must have succeeded before Header compilation. Unsupported language branches return failure; do not use this candidate for complete UnitPro PUBLISH. Several error paths are provisional. Derived alias declarations are verified indirectly through field shapes and native contract, not a complete V4 alias-table comparison. Full semantic parity and performance are NOT established.

## Qualification

Production CTest exact 15 tests. Independent oracle built from frozen raw V4 Git blobs. Compare seven positive and seven negative projects, all outcomes collected before failure. Positive projections include named type kind/flags/storage, member order/shape/access/normalized construction values, base order/access, static object type/initial value, duplicate using warning location/payload. Map physical root IDs explicitly to ordinal for root-scoped internal names. Negative comparison covers diagnostic ID/detail only, not source coordinates. Local smoke uses a test-only acquisition/lexical/platform adapter with real V5 contextual cursor and semantic stores; no local MSVC or V4 oracle build was performed. No performance claims.
