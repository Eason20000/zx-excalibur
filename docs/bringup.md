# Bring-up plan

## 0. What already exists

The 3D engine is driven through the vendor `zx` DRM kernel driver (GPL,
out-of-tree).  Its UAPI is small: create a device and a context, allocate GEM
objects, submit a command buffer plus a list of allocations and a list of
24-byte patch records, then wait for idle or a fence.

The userspace ABI mirrors the GPL headers:

| ioctl | nr | size | structure |
|---|---:|---:|---|
| `CREATE_DEVICE` | 5 | 4 | `zx6k_create_device` |
| `CREATE_CONTEXT` | 21 | 16 | `zx6k_create_context` |
| `DESTROY_CONTEXT` | 22 | 8 | `zx6k_destroy_context` |
| `GEM_CREATE_ALLOCATION` | 18 | 120 | `zx6k_alloc` |
| `GEM_MAP_GTT` | 20 | 24 | `zx6k_gem_map` |
| `RENDER` | 9 | 64 | `zx6k_render` |
| `WAIT_CHIP_IDLE` | 2 | 0 | — |

All are `_IOWR('s', nr, struct)` except `WAIT_CHIP_IDLE` (`_IO`).  The
allocation ioctl returns both the GEM handle (`allocation`) used by the
render allocation list and the GPU virtual address (`gpu_virt_addr`).

The command stream itself is documented in the private analysis repository;
this repository only carries the parts needed by the emitter.

## 1. Milestones

### M0 — kernel plumbing (current)

Deliverable: `libzx6k` + `tests/m0_probe`.

Steps:

1. `open()` the DRM device and `CREATE_DEVICE`.
2. Try engine indices 0..3 with `CREATE_CONTEXT`; keep the first that works.
3. Allocate a 64x64 `B8G8R8A8` render target (`CPU_ALMOST`, not tiled) and
   map it with `GEM_MAP_GTT` + `mmap`.
4. Verify CPU write/readback of the mapping.
5. Optionally submit a 16-byte header-only command buffer and `WAIT_CHIP_IDLE`.

Acceptance: the probe prints a context, a mapped allocation with a sane
`gpu_virt_addr`/`pitch`, readback returns the written pattern, and the empty
submit returns without hanging.

Open questions resolved here:

- which engine index is the 3D queue;
- whether `unpagable`/`lcs`/`tiled` combinations are required for a CPU-visible
  render target;
- whether an empty stream is accepted, or whether the first patch record
  (command-buffer GPU address) is mandatory;
- whether the render node works or the card node is required.

### M1 — replay with the inline-shader path

A first replay attempt used a captured FBO clear.  Its shader BOs turned out
to be GPU-only: `GEM_MAP_GTT` returns zeros even after `BEGIN_CPU_ACCESS`,
and the vendor never CPU-maps them, so their contents are unavailable.

Use the inline shader form instead.  The vendor also emits the VS/PS
microcode directly in the command buffer (`0001<count>` followed by
`c0<count>`), so a draw does not need shader BOs.  Replay such a stream with
the inline blocks, copy the CPU-mapped vertex/constant buffers, substitute our
own render target, and read it back.

Acceptance: the readback contains the captured triangle (or a known constant
colour, depending on the chosen stream).

**Status (2026-12-01):**

- Engine 0 *is* the 3D queue: the vendor creates contexts for engines 0..8
  (twice) and `zxRender` uses engine 0 of the second set.
- `CREATE_CONTEXT` alone is not enough; the vendor calls `zxAddHwCtxBuf`
  afterwards.  With that call, a 2-patch submission (type `0x01` + `0x44`)
  succeeds.
- The vendor's internal BOs are `CREATE_RESOURCE` calls with a 192-byte
  per-allocation private descriptor.  Recreating them from those descriptors
  works (`--no-submit` creates cmdbuf, shader, RT and 4 MB VBO allocations).
- **Submission works.**  The missing piece was `zxAddHwCtxBuf`: the vendor
  attaches hardware context buffers with indices **1..4**, not 0.  With
  those four calls the full 107-patch stream submits and `WAIT_CHIP_IDLE`
  returns normally.  (Without them the kernel oopses in
  `vidsch_patch_exc`/`enginei_do_submit_task_exc`.)
- The render target is still all zeros.  The command stream executes, but the
  vendor's clear/final draws depend on shader BOs that are GPU-only (their
  contents are not readable), and the FBO texture may be filled by a resolve
  step that needs those shaders.

### M2 — our own clear (verified)

The vendor emits a frame as **eight** `zxRender` submissions on one context,
so replaying a single capture cannot work.  `zx6k-seq` replays a whole
directory in order (`--only`/`--scan-after` for bisecting).

With that, the colour turns out to come from the last submission only.  Its
resolve pass is a linear staging surface fill followed by a blit into the
tiled render target, and cutting it down to **123 dwords** still clears a
64x64 target to an arbitrary BGRA colour (verified with two different
colours).  The tiled target cannot be filled directly: the fill has to go
through the linear surface and the blit.

Still missing: the triangle draw in the vendor's big submission writes
neither the render target nor the FBO texture, so its inputs (shader and
descriptor BOs) are still unidentified.

Patch records are `{alloc_index, aux, type, alloc_offset, cmd_offset, aux2}`;
`alloc_offset` must stay `0xffffffff` for the hwctx marker (type `0x44`).

### M2 — generate the stream ourselves

Turn the register writes and packets learned in M1 into `src/cmd.c` helpers and
emit the same draw without any captured data.

Acceptance: same readback as M1, then a different colour.

### M3 — inline-shader triangle

Use the inline shader block form, a small vertex buffer and the draw packet to
render a triangle into an offscreen target.

Acceptance: readback shows a triangle at the expected coordinates.

### M4 — Mesa Gallium skeleton

Add a winsys (`libdrm` + libzx6k) and a minimal Gallium driver, then grow a
NIR→ISA backend.  This is the long pole; it starts only after M3.

## 2. Safety

A malformed command stream can hang the 3D engine.  The kernel driver has
recovery options enabled by the vendor modprobe configuration, but a hard hang
may still require a reboot.  Run the probe with a timeout, keep the render
target offscreen, and do not bind it to a display during bring-up.

## 3. Data policy

Captured vendor command buffers and shader microcode are not committed here.
They are development inputs only and live outside the repository.
