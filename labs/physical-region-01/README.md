# V5 Physical Region Lab 01

C++20, x64 little-endian, MSVC or GCC/Linux. Requires prior labs (semantic model, ABI/SHM and memory architecture), unchanged. Two arms: copied_partitions (previous implementation) vs direct_regions. Region directory consists of three u64 entries per region: object range, direct record span, domain span. Record payloads encoded once. Shared recipes and omissions are retained. Physical order does not define semantic WHERE.

`shape_plan` exploits a guaranteed property of the frozen Structural constructor: unordered explicit prefix, target-object-ordered dense default suffix. The explicit count comes from the same Input used to construct the model. Counts for the suffix are derived via binary search; only explicit links and structural domains are traversed during region planning. Compiler writes packed physical records directly to the final allocation, then seals it. No copied direct records. The lab verifier checks shape, generation, checksum, region ownership, offsets, bounds, skips and logical count. Not an adversarial-input format (e.g. a resealed duplicate target is not proven safe); use trusted compiler output. Direct program buffers are not persisted to disk by this experiment.

Regions are one page/object common-alignment grain, last region may be shorter. Lane count is bounded by region count. Each worker owns a contiguous set of regions. Native local alias work follows bindings; cross-region alias fixture waits for the join. The latter is a proof-of-order fixture, not a general dependency planner.

`physical_region_bench --test`: native oracle, shuffled explicit order, 1/17/129/1025 objects, 1/2/4/8/16 workers, resealed malformed headers/directory/record checks, and post-barrier foreign alias.

`physical_region_bench 5 large 8`: 48 samples (8 warmups + 40 measured), fresh producer output each sample, two actual native restores with separate-process pointer access and mutation, exact full byte comparisons. `--scale 5 large`: 120 samples (20 warmups), one identical sealed artifact per workload; restore-only scaling, no child or reload in this arm. All verify native byte equality. See package README for runner and reports.
