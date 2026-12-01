#include "zx6k.h"

#include "abi.h"
#include "ioctl.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

int zx6k_open(struct zx6k_device *dev, const char *path)
{
  struct zx6k_create_device create = {0};
  int ret;

  if (!dev || !path)
    return -EINVAL;

  memset(dev, 0, sizeof(*dev));
  dev->fd = open(path, O_RDWR | O_CLOEXEC);
  if (dev->fd < 0)
    return -errno;

  ret = zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_CREATE_DEVICE, &create);
  if (ret < 0) {
    close(dev->fd);
    dev->fd = -1;
    return ret;
  }
  dev->id = create.device;
  return 0;
}

void zx6k_close(struct zx6k_device *dev)
{
  if (dev && dev->fd >= 0) {
    close(dev->fd);
    dev->fd = -1;
  }
}

int zx6k_create_context(struct zx6k_device *dev, uint32_t engine,
                        uint32_t flags, uint32_t *context)
{
  struct zx6k_create_context create = {
      .device = dev->id,
      .engine_index = engine,
      .flags = flags,
  };
  int ret;

  ret = zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_CREATE_CONTEXT, &create);
  if (ret < 0)
    return ret;
  *context = create.context;
  return 0;
}

int zx6k_add_hw_ctx_buf(struct zx6k_device *dev, uint32_t context,
                        uint32_t index)
{
  struct zx6k_add_hw_ctx_buf add = {
      .device = dev->id,
      .context = context,
      .hw_ctx_buf_index = index,
  };

  return zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_ADD_HW_CTX_BUF, &add);
}

int zx6k_destroy_context(struct zx6k_device *dev, uint32_t context)
{
  struct zx6k_destroy_context destroy = {
      .device = dev->id,
      .context = context,
  };

  return zx6k_ioctl_call(dev->fd, ZX6K_IOCTL_DESTROY_CONTEXT, &destroy);
}
