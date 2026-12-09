# G direct architecture: Header program endpoints

A = exact Direct Semantic Compiler 01 baseline, B = direct compact program
paths (default), C = B plus bounded positive exact path sharing. Same parser,
WHO, Type Domain, Object WHERE, semantic reuse, diagnostic ordering and binding
multiplicity. C is a measurement arm, not mandatory program deduplication.

The shared path arena stores 32-bit words. Kind occupies the low 3 bits;
ordinary indices occupy the remaining 29 bits. Wide selectors use a kind-only
escape word and two 32-bit words of value. No semantic limit is introduced by
encoding. Descriptor ranges count words, not decoded selectors. Direct member
binding endpoints carry the existing zero-based member tag and require no path
record. Static WHO supplies the referent root where applicable. The allocation-free
`next_step` cursor is available to future persistence/physical consumers; `steps`
is a cold decoded-copy helper. No second path arena or separate parser.

Type-owned paths use append-only storage, no global canonical index. Constructor
last-wins and repeated definition conflict semantics require owner-local exact
path equality; a transient open-addressed table is used only for this purpose.
Constructor drafts reuse one selector arena and one scratch buffer rather than
allocating a vector per scalar operation. The object-specific canonical endpoint
contract is retained for string backing writes, including repeated static
objects and initialization key equality. Canonical index rehash uses cached
hashes; only canonical entries participate. Optional selective sharing has 4096
bounded slots, full root/leaf/path equality on hit, and is released before G
publication. No instance links are expanded and no validation is moved to a
later stage. Candidate G still discarded on failure.

A/B/C compare complete semantic and ordered binding projections and retained
Path/Object component capacities. Real V4 comparison exports the actual ordered
Header roots and preprocessing configuration and uses frozen V4 production-default
Header flags in a benchmark-only executable, with zero Source roots. The V4
reference additionally finalizes Source Map and may apply static-object links;
V5 acquisition includes Source files from the original manifest. Core projected
semantics are compared, warning file identities and V4 binding-rule projection
are not qualified. Do not infer full-PUBLISH equivalence from these timings.
Peak process memory not measured by this runner; reported capacities are partial.
