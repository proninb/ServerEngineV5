# V5-PERSISTED-FORMAT-01

C++20 x64 little-endian offline format implementation. Reuses accepted semantic
and physical compiler fixtures. `produce()` writes a fresh `compiled.bin` and
`runtime.bin`; the producer objects are destroyed before `Pair` opens either.
`Pair` owns read-only mappings, verifies envelope, integrity and structural
bounds, offers mapped semantic queries, and executes mapped native programs.
No Graph/index/Plan reconstruction at LOAD. Semantic scalar records are copied
by value on access using memcpy, not bulk deserialized; mapped uint64_t program
words use the existing x64 native region executor platform contract.

## Wire schema 1

Each file begins with 16 little-endian uint64 words (128 bytes): magic
0x314e494235564553, schema=1, kind (1 compiled / 2 runtime), PROJECT_ID low/high,
PublishID low/high, ABI fingerprint, object count, fixture width, logical link
count, file count, section count, header+directory bytes, total file bytes,
header checksum. Header checksum is FNV-style word hash over header+directory
with checksum word zero. Directory records are four uint64 words: absolute
byte offset, record count, byte stride, payload checksum. Canonical contiguous
sections aligned to 8, zero padding, no trailing data. Payload checksum is the
same word hash (zero-padded last partial word); count and stride are covered by
header checksum. Noncryptographic, accidental corruption only. ABI fingerprint
covers base, page size, layout field offsets, slots, stride, alignment, pointer
width and fixture layout revision. Outer generation is authoritative; inner
region format retains its old laboratory constant generation and checksum.

Compiled directory order (all uint32 fields, in declaration order):

| Section | Stride (bytes) |
|---|---:|
| Types | 12 |
| Rules | 16 |
| Objects | 8 |
| WHO index (WHO, WHERE) | 8 |
| Dense Links | 20 |
| Logical ranges | 24 |
| Exceptions | 4 |
| Rank directory | 4 |
| Object CSR offsets / handles / structural offsets / descriptors | 4 / 4 / 4 / 8 |
| File CSR offsets / handles / structural offsets / descriptors | 4 / 4 / 4 / 8 |
| Selectors | 12 |
| Intervals | 8 |

Runtime directory contains one uint64-word section, existing region format v1
(`region.hpp`), no duplicate partition records. Physical initializer semantics
still belong to the tested fixture executor, not yet general persisted init ops.
Dense fallback uses empty structural columns, not expanded structural Links.

## Trust and limitations

Use trusted compiler-produced immutable artifacts. Bounds/shape validation is
not cryptographic authenticity and does not establish all semantic equivalence
against maliciously crafted data. Windows read mapping refuses write/delete
sharing; POSIX external truncation is prohibited by contract. ID alone never
bypasses verification. Header and payload checksums and column scans are
separately timed. Outer and inner runtime checksum are currently redundant;
retain for compatibility with the frozen region lab. No durable flush, no
transactional pair replacement, no cold cache guarantee. Stage in an empty
isolated directory; do not run against production project directories. 31-bit
SHM extent and 32-bit logical IDs inherited from lab. Native ABI subset,
no universal Members/strings/provenance positions or execution scheduler yet.

## Measurements

Each round creates fresh artifacts (input fixture generation and native oracle
outside timing). `semantic_ms` includes Prepared and Structural; `index_ms`
includes RuleIndex; `physical_ms` includes region shape, emit, seal and producer
region validation; `write_ms` includes checksums, streaming writes and staged
renames (not durable flush). `map_ms`, `bind_ms`, `integrity_ms`, `validate_ms`,
`shm_ms`, `restore_ms` are separately measured on LOAD. Query, independent native
oracle and external-process mutation are outside LOAD phase totals. A second
LOAD closes/reopens both artifact mappings and restores original bytes. UNLOAD
includes SHM release and both mapping destructions. No bulk copies at LOAD;
metadata/stack temporaries still exist. Benchmark is warm-cache, no TCP or real
Task lifecycle. Digests compared against previous MSVC index and native labs.
