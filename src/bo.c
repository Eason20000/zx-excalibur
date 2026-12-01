#include "zx6k.h"

#include "abi.h"
#include "ioctl.h"

#include <errno.h>
#include <string.h>
#include <sys/mman.h>

int zx6k_alloc(struct zx6k_device *dev, uint32_t width, uint32_t height,
               uint32_t format, uint32_t usage, uint32_t access, int tiled,
               struct zx6k_bo *bo)
{
  struct zx6k_alloc alloc = {0};
  int ret;

  if (!dev || !bo)
    return -EINVAL;

  alloc.device = dev->id;
  alloc.width = width;
  alloc.height = height;
  alloc.usage_mask = usage;
  alloc.format = format;
  alloc.access_hint = access;
  alloc.tiled = tiled ? 1 : 0;
  alloc.unpagable = access == ZX6K_ACCESS_CPU_ALMOST ? 1 : 0;

  ret = zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_GEM_CREATE_ALLOCATION, &alloc);
  if (ret < 0)
    return ret;

  memset(bo, 0, sizeof(*bo));
  bo->handle = alloc.allocation;
  bo->gpu_addr = alloc.gpu_virt_addr;
  bo->size = alloc.size;
  bo->pitch = alloc.pitch;
  bo->width = alloc.width_aligned;
  bo->height = alloc.height_aligned;
  return 0;
}

int zx6k_bo_map(struct zx6k_device *dev, struct zx6k_bo *bo)
{
  struct zx6k_gem_map map = {0};
  void *addr;
  int ret;

  if (!dev || !bo || bo->handle == 0 || bo->size == 0)
    return -EINVAL;
  if (bo->map)
    return 0;

  map.gem_handle = bo->handle;
  map.offset = 0;
  map.prefault_num = 0;
  map.delay_map = 0;

  ret = zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_GEM_MAP_GTT, &map);
  if (ret < 0)
    return ret;

  addr = mmap(NULL, bo->size, PROT_READ | PROT_WRITE, MAP_SHARED, dev->fd,
              (off_t)map.offset);
  if (addr == MAP_FAILED)
    return -errno;

  bo->map = addr;
  bo->map_size = bo->size;
  return 0;
}

void zx6k_bo_unmap(struct zx6k_bo *bo)
{
  if (bo && bo->map) {
    munmap(bo->map, bo->map_size);
    bo->map = NULL;
    bo->map_size = 0;
  }
}
