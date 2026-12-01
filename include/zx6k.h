/*
 * libzx6k - minimal userspace interface to the Zhaoxin C-960 3D engine.
 *
 * The kernel driver (zx, GPL, out-of-tree) exposes the render submission
 * ioctl used by the vendor userspace.  This library wraps that ABI so the
 * bring-up tests and (later) the Mesa winsys share one implementation.
 */
#ifndef ZX6K_H
#define ZX6K_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct zx6k_device {
  int fd;
  uint32_t id;
};

struct zx6k_bo {
  uint32_t handle;   /* GEM handle used by the allocation list */
  uint32_t gpu_addr; /* GPU virtual address */
  uint32_t size;
  uint32_t pitch;
  uint32_t width;
  uint32_t height;
  void *map;
  size_t map_size;
};

struct zx6k_alloc_entry {
  uint32_t handle;
  uint32_t flags;
};

/* 24-byte patch record consumed by the kernel driver. */
struct zx6k_patch {
  uint32_t alloc_index;
  uint32_t aux;
  uint32_t type;
  uint32_t alloc_offset;
  uint32_t cmd_offset;
  uint32_t aux2;
};

/* Pixel formats used by the bring-up tests (subset of the kernel enum). */
enum zx6k_format {
  ZX6K_FORMAT_R8_UNORM = 20,
  ZX6K_FORMAT_B8G8R8A8_UNORM = 7,
  ZX6K_FORMAT_B8G8R8X8_UNORM = 8,
  ZX6K_FORMAT_R8G8B8A8_UNORM = 9,
  ZX6K_FORMAT_A8R8G8B8_UNORM = 11,
};

enum zx6k_usage {
  ZX6K_USAGE_RENDER_TARGET = 0x00000008,
  ZX6K_USAGE_TEXTURE_BUFFER = 0x00000010,
  ZX6K_USAGE_SHADER_BUFFER = 0x00000020,
  ZX6K_USAGE_DATA_BUFFER = 0x00000040,
  ZX6K_USAGE_TEMP_BUFFER = 0x00000080,
};

enum zx6k_access {
  ZX6K_ACCESS_GPU_ONLY = 1,
  ZX6K_ACCESS_GPU_ALMOST = 2,
  ZX6K_ACCESS_CPU_ALMOST = 3,
};

int zx6k_open(struct zx6k_device *dev, const char *path);
void zx6k_close(struct zx6k_device *dev);

int zx6k_create_context(struct zx6k_device *dev, uint32_t engine,
                        uint32_t flags, uint32_t *context);
int zx6k_destroy_context(struct zx6k_device *dev, uint32_t context);
int zx6k_add_hw_ctx_buf(struct zx6k_device *dev, uint32_t context,
                        uint32_t index);

struct zx6k_alloc_info {
  uint32_t size;
  uint32_t handle;
  uint64_t system_mem;
  uint64_t private_data;
  uint32_t private_size;
  uint32_t vidpn_source;
  uint32_t pad;
  uint32_t flags;
};

int zx6k_create_resource(struct zx6k_device *dev,
                         struct zx6k_alloc_info *infos, uint32_t count,
                         const void *global_private, uint32_t global_size,
                         uint32_t *resource);

int zx6k_alloc(struct zx6k_device *dev, uint32_t width, uint32_t height,
               uint32_t format, uint32_t usage, uint32_t access, int tiled,
               struct zx6k_bo *bo);
int zx6k_bo_map(struct zx6k_device *dev, struct zx6k_bo *bo);
void zx6k_bo_unmap(struct zx6k_bo *bo);

int zx6k_submit(struct zx6k_device *dev, uint32_t context, const void *cmd,
                uint32_t cmd_size, const struct zx6k_alloc_entry *allocs,
                uint32_t n_allocs, const struct zx6k_patch *patches,
                uint32_t n_patches, uint32_t flags);
int zx6k_wait_idle(struct zx6k_device *dev);

/* Command buffer helpers. */
void zx6k_cmd_begin(uint32_t *buf, uint32_t seq);
void zx6k_cmd_end(uint32_t *buf, uint32_t dwords);
#define ZX6K_CMD_HEADER_DWORDS 4u

#ifdef __cplusplus
}
#endif

#endif
