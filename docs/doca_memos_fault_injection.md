# Diagnostic CMX object loss

This diagnostic code is excluded from ordinary builds. Compile the DOCA_MEMOS
plugin with `-DNIXL_DOCA_MEMOS_TEST_FAULT_INJECTION`, then set
`NIXL_CMX_FAULT_MANIFEST` to an absolute manifest-file path in the benchmark
process. No LMCache configuration or GPU-copy omission is involved.

The manifest uses resolved physical CMX **base-object** keys in lowercase hex:

```text
generation experiment-1
e9a6fe74022ee0fa9b4abd8b31175c5c 0
```

The required integer permits that many positive EXISTS responses before reporting
NOT_FOUND. Zero models loss already present at lookup. One permits an optimistic
lookup before subsequent checks report absence. Direct GETs of the masked key
also fail. Every plugin worker/agent in the process shares the mask. A successful
ordinary NIXL WRITE completion restores the key; failed, cancelled, or stale
writes do not clear a newly armed generation. Install a new manifest by atomic
rename with a new generation after draining outstanding operations. Keep the
file available until all clients close. State is process-local and does not
survive a server restart. The actual CMX objects and capacity remain intact.

## One affected request versus one failed operation

NIXL sees object keys, not inference request IDs. Prepare an ordered JSON list
mapping each benchmark request to its attention-object base keys after seeding.
Never select recurrent-state objects or physical continuation fragments.

```json
[{"id":"prompt-0","attention_keys":["e9a6fe74022ee0fa9b4abd8b31175c5c"]}]
```

Generate the manifest outside LMCache using:

```sh
python test/tools/cmx_fault_manifest.py requests.json faults.txt --every 1 --generation all
python test/tools/cmx_fault_manifest.py requests.json faults.txt --every 25 --generation rare
```

The first selects one block per request. The second selects one block from every
25th request (160 out of 4,000), rather than 1/25 of EXISTS operations. Selection
is deterministic; the block chosen for a request is independent of the rate.
Use the same manifest selection and freshly seeded namespace for each recovery
policy. The input requires unique request IDs and non-shared object keys: a
content-keyed object shared by requests cannot express an exact per-request
fault rate without passing request identity into NIXL. Capture the physical key
mapping from the seed/setup path; the diagnostic plugin does not infer token
blocks, model groups or requests from opaque keys. Clear engine KV and LMCache
L1 before the faulted cohort so higher tiers cannot satisfy it without CMX.

## Repeated prompts and measurement overhead

An optional third field `repeat` re-arms that object's loss after each successful
PUT. Without it, a successful PUT restores visibility until the next generation.
Use `cmx_fault_manifest.py --repeat` for repeated prompt pools. A repeat mask is
persistent simulated loss, not evidence that a repaired object stays lost in a
real system. Use the default one-shot mode to test restoration.

For an exact 1-in-25 stream from a 200-prompt pool, select eight prompts and
place one selected prompt in every 25 arrivals; alternate permutations can
shuffle both prompt classes. Keys shared by overlapping requests still share a
single object-level failure. Verify actual delivered coverage and repair counts,
including failed or concurrent write-back, rather than assuming the configured
rate equals the observed rate.

The diagnostic manifest is refreshed once per EXISTS/prepare batch and at
WRITE settlement boundaries, rather than once per queried object. Keep it on
local tmpfs during measurements. `NIXL_CMX_FAULT_TRACE=0` disables the diagnostic
per-key stderr trace; leave it enabled for correctness receipts. Neither setting
exists in a normal plugin build.

## Interpretation

Legacy LMCache lookup folds prefetch results into a contiguous prefix.
An EXISTS miss during this phase normally shortens that prefix. This exercises
ordinary missing-object fallback and STORE; it does **not** establish a
selective late-delivery repair comparison. Preserving healthy suffixes across
lookup-time misses additionally requires coverage-aware lookup/prefetch results.
A grace of one is not a guarantee of that path: a connector can GET immediately
after its first EXISTS instead of querying twice.

The retained native connector can fail an entire submitted GET batch if one
object fails. Per-key EXISTS responses remain per-key; do not interpret a
batch-level GET failure as exactly one failed delivered block. No retry or
storage-write policy is added by this diagnostic code.

## Minimal checks

```sh
c++ -std=c++17 -pthread -Wall -Wextra -Werror -Isrc/plugins/doca_memos \
    test/unit/plugins/doca_memos/fault_mask_standalone.cpp -o /tmp/cmx-fault-mask
/tmp/cmx-fault-mask
python -m unittest discover -s test/tools -p test_cmx_fault_manifest.py
```

The standalone C++ check covers grace, persistent absence, healthy keys,
failed/successful/stale PUT settlement, repeat-after-PUT and concurrent access. The Python checks
cover exact request-rate selection, stable victim selection and shared-key
rejection. Hardware smoke evidence should additionally show NOT_FOUND through
EXISTS, failed GET, healthy-object retrieval, and restoration by a real PUT.

### GET completion injection

Set `NIXL_CMX_FAULT_PHASE=get` in a diagnostic build compiled with
`NIXL_DOCA_MEMOS_TEST_FAULT_INJECTION`. The default remains EXISTS masking.
The same manifest selects objects and frequencies; the GET option leaves
positive existence replies intact, performs the real batched DOCA reads, then
injects a host completion error for the selected object's last physical
fragment. Other descriptors in the batch retain their actual completion
results. It does not alter firmware or SNAP, and is not a hardware-error test.
Normal PUT completion clears the virtual loss (or rearms a `repeat` entry).
No injection environment variables are consulted in production builds.

Per-object propagation requires the API in
[NIXL #1274](https://github.com/ai-dynamo/nixl/pull/1274), currently qualified
against head `5c82545710a41601dab59820f122b634102f7bc8`. An older SDK/backend
continues to report aggregate status, so a failed batch conservatively fails
all descriptors whose success cannot be established.
