# V5-13 — Source token checkpoint and contextual preprocessing

## 01A checkpoint (scoped)

Real lexical audit `results(20261207-134434-879203).zip` passed on MSVC
19.51 at 58673d7ee54c30dfae0bac2c4787813987129f7c. 482 catalog files,
61,152,762 raw bytes, 10,034,370 tokens, 482 distinct byte blobs, digest
bc25cb4878d4358b. Eight-worker lex 59.0841 ms vs per-file serial 406.3674 ms;
whole preparation 193.1861 vs 494.764 ms. Exact interning cost 44.0226 ms
and saved no bytes on this inventory. Accept raw-token and parallel lexer
contracts scoped; exact content interning optional. The 482-file inventory is
not an ordered project manifest or proof of full V4 corpus coverage. Windows
synthetic 01A Standard/Large remain unreported. Do not change prior files.

## 01B candidate

- One fresh, caller-ordered preprocessing session per PUBLISH candidate; one
  explicit root list and a separate allowed file catalog. Definitions and
  undefinitions affect only subsequent ordered input. Contexts are not cached
  by file hash or by macro name. Multiple independent sessions require separate
  Processor objects. Do not claim standard translation-unit independence for
  this shared-context ordered-root contract; select correct roots later from
  the project configuration.
- Immutable 01A tokens remain the source of spelling. Expanded references carry
  source occurrence, token ordinal and trace. Separate events and include
  occurrences retain order. Synthetic tokens from paste/stringification retain
  operand references. No permanent expansion cache; expansion work is repeated
  in each actual environment. Compare dense refs with consecutive origin runs.
- Include search is quoted local directory then supplied root catalog; angle
  includes root catalog only. Lexical exact path identity, no external system
  search. Include guards and pragma once; finite depth/expansion budgets.
- Scoped object/function macros, nested arguments, rescanning, simple variadic
  args, stringification and nonempty token paste. Conditional integer subset
  with short-circuit. No implicit platform macro environment; explicit prelude
  definitions are required. Unsupported constructs fail rather than silently
  selecting an interpretation. This is not a complete C++ preprocessor.
- Dense/compact output equivalence plus a native preprocessor spelling oracle
  for one supported fixture. Do not infer full V4 compatibility from this test.
  No changes to schema 1, Physical Regions, V4, or server lifecycle.

Next: use actual ordered project configuration and diagnose unsupported
preprocessing constructs before Type/Member/Base compiler. Profile macro
expansion work, trace storage and safe context-dependent sharing. No BUILD or
REBUILD. No production trust-policy changes.
