# Contextual preprocessor 01B

`compiler/source/contextual_pp.hpp` consumes a live immutable `source::Store`.
`Processor(store, compact).run(ordered_roots)` returns a `Result` that borrows
that Store. `output.visit` enumerates `Ref` records in original expansion order.
Use `text`, `kind`, `location`, occurrence/include records and trace/operand
records for spelling and provenance. The output is a token stream, not a
whitespace-preserving reconstruction of C++ text. `flags` are original source
flags, not final output whitespace. One Processor per session; no cross-session
semantic state. Fresh preprocessing every PUBLISH. No persistent macro cache.

Dense output stores 12-byte refs; compact output stores 16-byte runs when
occurrence, trace and consecutive token ordinal permit. Both retain identical
provenance, events and generated operands. Temporary work queues, argument
vectors, map nodes and allocator overhead are excluded from retained_bytes.
`pp_ms` includes expansion and output construction, excludes 01A acquisition
and benchmark digest. Synthetic fixture construction/lex is `acquire_ms`; real
mode reads and lexes the catalog once per experiment with optional lexer workers.
Preprocessing remains serial to preserve context order. This benchmark compares
output representations, not two independent expansion algorithms. Oracle test
compares token spelling with the configured native compiler for one fixture.

Supported: quoted/angle catalog includes, macro-expanded include operands in
scope, guards/pragma once, object/function macros, balanced parenthesized
arguments, normal rescanning/hide sets, standard variadic argument token list,
stringification, nonempty paste, conditional directives and signed 64-bit
integer expression subset (`+ - * / % ! < <= > >= == != && ||`, parentheses,
unsuffixed decimal/hex/octal/binary integers). Conditional short circuit is
preserved. No automatic predefined macros; explicit prelude/root defines
configuration. No context builtin expansion (`__LINE__`, `__FILE__`, etc.).
Unconfigured `__cplusplus` rejects; caller must supply other environment macros
if relevant. Unknown ordinary conditional identifiers are zero as in C++.

Not yet supported: system include paths, full standard translation phases,
raw strings/Unicode identifiers (01A limits), alternative operators in #if,
unsigned/suffixed integers, character constant #if, bitwise/shifts/ternary,
empty paste operands (placemarkers), __VA_OPT__, compiler-specific pragma or
GNU comma elision, #line, arbitrary #pragma, full native macro compatibility.
Macro-generated `defined` rejects. No directives inside a macro invocation.
Include identity is lexical catalog path, not canonical OS file identity;
path aliases and case folding are not resolved. `#error` stops active input.
This scoped implementation is not a replacement for the native C++ compiler.
In particular, tricky macro whitespace and rescan behavior outside the tested
subset may differ; use native oracle and actual project diagnostics before
acceptance. No claim of complete CPP conformance.

Real mode requires **two** lists: inventory of all accessible source/header
files (H/S TAB relative path), and an explicit ordered entry list in the same
syntax. Do not use the sorted inventory as the project root order. The selected
roots execute in one shared environment; independent translation units require
separate runs or a future composition layer. Only supplied catalog files may
be included. Add explicit configuration prelude to catalog and root list when
required. Real mode reports failure on first unsupported input, with a source
location where available. Do not edit project files to force PASS.
