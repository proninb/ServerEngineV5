# ServerEngine preprocessing context (scoped)

Do not inject host MSVC/GCC builtins into the ServerEngine compiler. Start each root with only configured predefines. In ServerEngine mode, `#ifdef __cplusplus`, `#ifndef __cplusplus`, and `defined(__cplusplus)` use actual macro presence. `_MSC_VER` already uses normal macro presence. The strict 01B default remains unchanged. Explicitly defined macros retain normal semantics. This revision does not implement missing builtin values or other unsupported directives.

V4 reference: frozen revision 90405b3fb7d2539a2db8a2650946803bd63d495f, `server_engine/project/frontend/preprocessor_v2.cpp`, `initialize_configuration`, `begin_conditional`, `start`.

The uploaded project has no predefines. No project source changes are required. This is not full V4 preprocessing equivalence.
