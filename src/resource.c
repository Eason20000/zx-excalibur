#include "zx6k.h"

#include "abi.h"
#include "ioctl.h"

#include <errno.h>
#include <string.h>

int zx6k_create_resource(struct zx6k_device *dev,
                         struct zx6k_alloc_info *infos, uint32_t count,
                         const void *global_private, uint32_t global_size,
                         uint32_t *resource)
{
  struct zx6k_create_resource create = {0};

  if (!dev || !infos || !count)
    return -EINVAL;

  create.device = dev->id;
  create.count = count;
  create.private_size = global_size;
  create.info_array = (uint64_t)(uintptr_t)infos;
  create.private_data = (uint64_t)(uintptr_t)global_private;

  if (zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_GEM_CREATE_RESOURCE, &create) < 0)
    return -errno;
  if (resource)
    *resource = create.resource;
  return 0;
}
