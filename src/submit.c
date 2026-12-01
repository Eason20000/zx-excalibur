#include "zx6k.h"

#include "abi.h"
#include "ioctl.h"

#include <errno.h>
#include <string.h>

int zx6k_submit(struct zx6k_device *dev, uint32_t context, const void *cmd,
                uint32_t cmd_size, const struct zx6k_alloc_entry *allocs,
                uint32_t n_allocs, const struct zx6k_patch *patches,
                uint32_t n_patches, uint32_t flags)
{
  struct zx6k_cmdbuf cmdbuf = {0};
  struct zx6k_render render = {0};

  if (!dev || !cmd || cmd_size < ZX6K_CMD_HEADER_DWORDS * 4)
    return -EINVAL;
  if (cmd_size & 3)
    return -EINVAL;

  cmdbuf.ptr = (uint64_t)(uintptr_t)cmd;
  cmdbuf.size = cmd_size;

  render.context = context;
  render.command_length = cmd_size;
  render.flags = flags;
  render.cmdbuf_count = 1;
  render.cmdbuf_array = (uint64_t)(uintptr_t)&cmdbuf;

  if (n_allocs) {
    render.allocation_count = n_allocs;
    render.allocation_list = (uint64_t)(uintptr_t)allocs;
  }
  if (n_patches) {
    render.patch_location_count = n_patches;
    render.patch_location_list = (uint64_t)(uintptr_t)patches;
  }

  return zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_RENDER, &render);
}

int zx6k_wait_idle(struct zx6k_device *dev)
{
  if (!dev)
    return -EINVAL;
  return zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_WAIT_CHIP_IDLE, NULL);
}
