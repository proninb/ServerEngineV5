# Project configuration and preprocessing roots (scoped)

PUBLISH reads the configured project v1 rather than inferring roots from extensions.
Paths of Header and Source are explicit; all configured extensions are admitted.
Groups flatten in declaration order. Immediate dependencies are registered before
child configurations. Duplicate Headers reuse identity; duplicate non-Headers or
role conflicts fail. Header phase precedes Source phase, with first registration
order within each phase. Preserve root identity and provenance.

V4's semantic preprocessor `start(root)` resets macro state and once state.
V5 audit therefore uses independent root sessions and applies root predefines to
each. Existing 01B shared-context fixture remains unchanged; it is not a project
composition oracle. No full V4 equivalence is claimed. Nonempty include directories,
assign roots, external paths outside the explicitly selected root and unrecognized
configuration fields fail closed in this scoped bridge. Task configuration is
recorded but not executed. Additional standard-extension files are catalog
candidates only, not compilation roots. No artifact or source changes.

The audit releases each root's output after digest verification. It is not a
production aggregate token store or proof of full preprocessing conformance. The
cost of recreating the catalog lookup per root is measured separately. Follow-up:
shared immutable catalog index and complete V4 include/preprocessor contract.
