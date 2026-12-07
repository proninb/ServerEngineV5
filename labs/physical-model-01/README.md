# V5 Physical Model Lab 01

Independent synthetic experiment; no modifications to the semantic model or index labs. C++20, x64 little-endian. It uses the exact previous fixture and declarative Graph. All logical scan digests must match previous MSVC Standard/Large runs. The oracle constructs the initial memory from original rules and explicit overrides (shared Prepared exclusions); it does not use the physical compiler. Every benchmark result is compared word for word, including zeros and reference tokens, outside measured phases. State digests are additionally frozen from the local oracle and checked across architectures, rounds and machines.

## Arms

- dense: one packed 64-bit record per link, containing two 32-bit word offsets.
- structural: dense records for unique/explicit links; compile shared Type rules once, retain root bindings and exclusion ordinals. No logical link expansion during structural compilation.
- image: create a fresh complete initial memory image using the structural program at PUBLISH; store the entire image. LOAD copies it.
- sparse: create the same image, then extract contiguous nonzero intervals. LOAD copies only the intervals into fresh zero storage. Full scan cost is included; this is a comparator, not a proposed optimal sparse builder.

Uniform synthetic layout per object: values, reference slots and equally sized reserved zero area. Each region has width+2 64-bit words. First scalar is initialized to an object-specific value; other values are zero. All reference slots are initialized from the links or remain zero. Address tokens use a fixed synthetic base, not dereferenceable pointers. No actual C++ ABI layout or alias/dereference chain execution. Zero reserve is a lab assumption, not measured UnitProXL density. Direct targets are unique by the previous model contract; reordering independent direct writes is harmless. Link WHERE and provenance remain in the semantic graph, not the physical write program.

## Artifact and clocks

A contiguous little-endian word image with a small version/generation/base/layout header, sections, and FNV integrity footer. Size is exact encoded payload including header/footer; benchmark does not time disk, OS mapping, or durable flushing. Fixture tests include actual file roundtrip and truncated, malformed, mismatched-generation, checksum and bounds rejection. Integrity hash is not authentication and the lab does not validate arbitrary resealed semantic values as a production reader must. The decoder uses bounded spans and validates offsets/ranges before writes. Materialization requires new zero storage for program and sparse arms.

- compile_ms: compile plan; image arms include fresh execution to produce image, and sparse extraction where applicable.
- encode_ms: serialize plan and compute integrity footer (one extra copy in this comparator).
- validate_ms: read header, verify integrity, check sections and bounds.
- zero_ms: allocate and zero a vector of identical extent for each arm (not Windows SHM); page behavior may dominate.
- materialize_ms: execute physical writes or copy encoded image/intervals.
- publish_physical_ms = compile + encode, load_sim_ms = validate + zero + materialize. Combined = both, not full server time. No previous compiled artifact or physical plan is reused by PUBLISH. Model/input preparation occurs once outside measured physical clocks; semantic_ms/prep_ms reported separately. Round 0 warmup, arm order rotates; compare paired ratios and medians of per-round sums. Do not sum separate medians. Performance targets are observations, not correctness gates.

## Missing production gates

Actual Windows fixed SHM and named mapping, V4 ABI and semantics, pointer/reference/alias chains, constructors and arrays/inheritance, init order, task catalog, generation publication, robust hostile-artifact validation, cold disk LOAD, peak resident memory, and full PUBLISH/LOAD. Synthetic success is not production qualification. Image arms are alternatives only; their creation may cost more than the LOAD improvement. No BUILD/REBUILD or previous-generation cache.
