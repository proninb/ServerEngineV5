# Native ABI and SHM laboratory 01

A scoped C++20 x64 ABI experiment, not a general C++ ABI compiler. It compares
dense lazy mapping, structural lazy mapping, and structural eager zeroing of
fresh OS-backed named memory at a fixed address. It checks layout against real
native C++ fixtures, complete byte equality against an independent native
oracle, and cross-process native address reads and writes. Fixture-only alias
resolution tests cover bounded chains, null, cycles and transactional rejection.

The layout subset supports natural alignment, simple multiple nonvirtual bases
without tail-padding reuse, ordinary fields, arrays, unions and pointer/reference
representation. No virtual bases, vtables, bitfields, empty-base optimization,
packing, arbitrary constructors, general alias programs, or full V4 equivalence.
The mapped region is byte storage: the child accesses native addresses via
memcpy, not through a claimed portable C++ object lifetime across processes.

The lab base is 0x0000020000000000; it fails closed if occupied. This is not a
selection of the production V5 SHM base. A 31-bit byte extent limit is specific
to the compact lab encoding. The Windows implementation uses pagefile-backed
named mappings and a separate process of the same executable. Linux uses POSIX
named SHM. Windows execution must be qualified on MSVC.

The artifact is an in-memory word sequence. The verifier checks integrity
(FNV, noncryptographic), generation, extent, offset and domain shape; it is not
an authenticated artifact or complete hostile-input semantic validator.
Verification is not disabled. Report `verified_native_load_ms` separately from
`already_verified_restore_ms` (map + zero + materialization, a timing subtotal,
not an executable unchecked LOAD path). Native oracle comparison, child process
startup and UNLOAD are outside the LOAD subtotal and measured separately where
applicable. Page fault counters are process-wide and OS-specific.
