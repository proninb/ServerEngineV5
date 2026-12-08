# V5 unified production build — 01

Decision: source modularity, not separate internal libraries. The root CMake
project owns production-component source lists and regression targets. Each
executable that needs Diagnostics compiles its three translation units directly.
`V5Diagnostics` (STATIC) is retired; no OBJECT target or new binary boundary is
introduced. This change is about build architecture, not PUBLISH performance.
SimTask remains an external Task library when its integration is implemented.

The 80-check Diagnostics fixture and all 63 catalog checks move byte-for-byte
from the lab to `tests/diagnostics/`. The old lab CMake entrypoint only forwards
to the root, so there is one test definition. No production Diagnostics code,
IDs, severity, names, formatting or failure mapping are changed. The two V4
registry corrections previously validated remain unchanged. The functional
register points at the actual production component and its root test, but its
status remains OPEN pending compiler and server integration.

The real `ServerEngineV5` executable must be added when its entrypoint and
lifecycle are implemented; do not ship a diagnostic-only executable under the
server name. `v5_add_diagnostics(ServerEngineV5)` will attach the same sources.
Do not link or call V4 in production. Existing experiments stay opt-in with
their own CMake entrypoints; they are not production dependencies. No claim of
complete functional parity is made, and prior scope decisions are unchanged.

Use a fresh build directory. Old `.lib` files in previous build directories
are historical build artifacts; no cleanup of unrelated directories is needed.
The unified build supersedes the old FULL-FUNCTIONAL-ARCHITECTURE-01 installer
and its lab-specific validation script. Root validation checks CMake File API
codemodel, direct compilation, exact 80 checks and absence of a Diagnostics
archive. All predecessor source hashes must match the accepted Windows run.

Future functional inventory runs must include the new `tests/` and `cmake/`
paths; the older inventory runner is superseded and did not scan those roots.
