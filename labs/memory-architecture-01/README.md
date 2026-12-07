# Memory architecture laboratory 01

Four arms use the existing declarative model, native ABI fixture and structural
physical program from ABI/SHM 01:

- serial_shm: OS demand-zero anonymous named mapping, sequential program.
- parallel_shm: exact page-aligned object partitions, concurrent independent
  stores. Producer builds per-lane dense record buckets and domain indices;
  allocation, counting and copying are timed, byte payload reported separately.
- image_copy: producer executes program into zeroed buffer and writes a fresh
  initial.bin; LOAD reads it into fresh anonymous shared memory.
- mapped_working: same initial image producer, ordinary filesystem copy to a
  private working.bin per LOAD, then shared writable fixed-address file mapping.
  Never map master writable, never use COW. Child on Windows opens the named
  section; POSIX opens the same working file. Working file is removed after join
  and unmap. No clone/reflink assumption; OS copy_file implementation is used.

Each sample constructs its own program/image, performs two LOAD/UNLOAD cycles.
Before any parent verification, a new external process maps the memory, hashes
all words (full-memory readiness proxy, NOT a real TASKMAIN), dereferences a
native address, and writes a sentinel value. Parent verifies mutation and all
other bytes against independent native oracle. Mutation remains until UNLOAD.
Second LOAD verifies original state, writes again; master file compared to
oracle afterward. Prior MSVC scan/state digests required by runner. Unique,
repeated, mixed, exceptions; standard 6k x 64, large 30k x 400. Round zero warmup.

Metrics: producer_ms = ABI + compile + encode + program validation + partition
+ image construction + image write/close. Does not include common semantic input
preparation or correctness oracle. Program and partition are in-memory lab
representations; image arms perform actual filesystem I/O. No fsync/FlushFileBuffers;
not a durable PUBLISH benchmark. restore_ms includes working copy, mapping and
materialization, using already-verified same-run artifacts. ready_ms adds entire
external process wall time (startup, map, full scan, write, report, exit). Child
map and scan separately measured; parent full oracle verification is outside timed
subtotal. cycle_ms adds UNLOAD/working-file removal; excludes oracle verification.
Reload metrics separate. Fault counters process totals, not disk-read counts.
Warm filesystem cache; not comparable to cold LOAD or complete TCP PUBLISH.
Reported byte counts are logical payload, not working set or allocated disk bytes.

Correctness tests: 16 fixture arms, two native restores each, truncated image
rejection. Inherited ABI fixtures and prior oracle remain prerequisite, not rerun
by this lab. MSVC qualification pending. Use private trusted test directory; this
is not a hardened arbitrary artifact loader, and file size is not authenticity.
