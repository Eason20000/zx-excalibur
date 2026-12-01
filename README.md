# zx-excalibur

Clean-room userspace driver work for the Zhaoxin C-960 3D engine.

The C-960 is the integrated GPU in the Zhaoxin KX-6000.  Vendor names seen in
the driver stack:

- **C-960** — marketing name (`GL_RENDERER: ZX C-960`)
- **Excalibur / EXC1 / EXC2** — chip family codename
- **CHX002** — chip ID of the part used here (`1d17:3a04`)
- **E2UMA** — shader/ISA target name
- **CIL2** — vendor shader compiler / DDI layer

The hardware is a DX10.1-era S3 Graphics design.  The practical API ceiling is
OpenGL 3.3 / OpenGL ES 3.0; there is no tessellation, compute or Vulkan.

## Status

Milestones M0/M1 are verified on a KX-6000 (C-960/CHX002) with the vendor KMD:
`libzx6k` creates a device/context, attaches hardware context buffers, recreates
the vendor's resource allocations from their 192-byte descriptors, and submits
a full 107-patch captured command stream to `WAIT_CHIP_IDLE`.  The render target
is still blank: the vendor's clear/resolve path depends on GPU-only shader
objects.  The next step is M2, emitting a minimal stream ourselves.  No Mesa
integration yet.

See [docs/bringup.md](docs/bringup.md) for the plan and the kernel ABI notes.

## Building

```bash
make            # builds libzx6k.a and tests/m0_probe
nix build       # same, packaged
```

## Running (on the machine with the zx KMD loaded)

```bash
# context + allocation + CPU readback only
./tests/m0_probe /dev/dri/card1

# also submit an empty command buffer and wait for idle
./tests/m0_probe /dev/dri/card1 --submit
```

`/dev/dri/card1` is the device the vendor userspace uses; try
`/dev/dri/renderD128` if the card node is unavailable.

## Data policy

This repository contains only original code.  It does **not** include vendor
binaries, firmware, captured command buffers, or disassembly.  Tests that need
vendor captures read them from a local directory outside the repository.

## License

MIT.  See [LICENSE](LICENSE).
