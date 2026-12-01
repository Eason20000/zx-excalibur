/*
 * Kernel ABI definitions for the out-of-tree zx DRM driver.
 *
 * These are functional interface facts needed for interoperability, written
 * from the public GPL kernel headers.  No vendor code is copied.
 */
#ifndef ZX6K_ABI_H
#define ZX6K_ABI_H

#include <stdint.h>
#include <sys/ioctl.h>

#include "zx6k.h"

#define ZX6K_IOCTL_BASE 's'
#define ZX6K_IO(nr) _IO(ZX6K_IOCTL_BASE, nr)
#define ZX6K_IOWR(nr, type) _IOWR(ZX6K_IOCTL_BASE, nr, type)

#define ZX6K_IOCTL_NR_ACQUIRE_APERTURE 0
#define ZX6K_IOCTL_NR_WAIT_CHIP_IDLE 2
#define ZX6K_IOCTL_NR_QUERY_INFO 4
#define ZX6K_IOCTL_NR_CREATE_DEVICE 5
#define ZX6K_IOCTL_NR_RENDER 9
#define ZX6K_IOCTL_NR_GEM_CREATE_ALLOCATION 18
#define ZX6K_IOCTL_NR_GEM_MAP_GTT 20
#define ZX6K_IOCTL_NR_CREATE_CONTEXT 21
#define ZX6K_IOCTL_NR_DESTROY_CONTEXT 22

struct zx6k_create_device {
  uint32_t device;
};

struct zx6k_create_context {
  uint32_t device;
  uint32_t engine_index;
  uint32_t flags;
  uint32_t context;
};

struct zx6k_destroy_context {
  uint32_t device;
  uint32_t context;
};

struct zx6k_add_hw_ctx_buf {
  uint32_t device;
  uint32_t context;
  uint32_t hw_ctx_buf_index;
};

struct zx6k_alloc {
  uint32_t device;
  uint32_t reference;
  uint32_t width;
  uint32_t height;
  uint32_t usage_mask;
  uint32_t format;
  uint64_t user_ptr;
  uint32_t user_buf_size;
  uint32_t access_hint;
  uint32_t fence_sync : 1;
  uint32_t need_fd : 1;
  uint32_t unpagable : 1;
  uint32_t tiled : 1;
  uint32_t secured : 1;
  uint32_t lcs : 2;
  uint32_t compressed : 1;
  uint32_t share : 1;
  uint32_t primary : 1;
  uint32_t has_pages : 1;
  uint32_t hw_format;
  uint32_t size;
  uint32_t width_aligned;
  uint32_t height_aligned;
  uint32_t bit_cnt;
  uint32_t pitch;
  uint32_t gbd;
  uint32_t tiled_width;
  uint32_t tiled_height;
  uint32_t gpu_virt_addr;
  uint32_t allocation;
  uint32_t sync_obj;
  uint32_t fence_addr;
  uint32_t compress_format;
  uint32_t buffer_fd;
  uint32_t segment_id;
  uint32_t bFolding;
  uint32_t eBlockSize;
  uint32_t FoldingDir;
};

struct zx6k_create_resource {
  uint32_t device;
  uint32_t resource;
  uint32_t count;
  uint32_t private_size;
  uint64_t info_array;
  uint64_t private_data;
  uint32_t pad;
  uint32_t flags;
};

struct zx6k_gem_map {
  uint32_t gem_handle;
  uint32_t pad;
  uint64_t offset;
  uint32_t prefault_num;
  uint32_t delay_map;
};

struct zx6k_cmdbuf {
  uint64_t ptr;
  uint32_t size;
  uint32_t pad;
};

struct zx6k_render {
  uint32_t context;
  uint32_t command_length;
  uint32_t allocation_count;
  uint32_t patch_location_count;
  uint32_t sync_object_count;
  uint32_t flags;
  uint32_t cmdbuf_count;
  uint32_t pad;
  uint64_t allocation_list;
  uint64_t patch_location_list;
  uint64_t sync_object_list;
  uint64_t cmdbuf_array;
};

_Static_assert(sizeof(struct zx6k_create_device) == 4, "create_device size");
_Static_assert(sizeof(struct zx6k_create_context) == 16,
               "create_context size");
_Static_assert(sizeof(struct zx6k_destroy_context) == 8,
               "destroy_context size");
_Static_assert(sizeof(struct zx6k_add_hw_ctx_buf) == 12,
               "add_hw_ctx_buf size");
_Static_assert(sizeof(struct zx6k_alloc) == 120, "allocation size");
_Static_assert(sizeof(struct zx6k_alloc_info) == 40, "alloc_info size");
_Static_assert(sizeof(struct zx6k_create_resource) == 40,
               "create_resource size");
_Static_assert(sizeof(struct zx6k_gem_map) == 24, "gem_map size");
_Static_assert(sizeof(struct zx6k_cmdbuf) == 16, "cmdbuf size");
_Static_assert(sizeof(struct zx6k_render) == 64, "render size");

#define ZX6K_IOCTL_WAIT_CHIP_IDLE ZX6K_IO(ZX6K_IOCTL_NR_WAIT_CHIP_IDLE)
#define ZX6K_IOCTL_CREATE_DEVICE \
  ZX6K_IOWR(ZX6K_IOCTL_NR_CREATE_DEVICE, struct zx6k_create_device)
#define ZX6K_IOCTL_RENDER ZX6K_IOWR(ZX6K_IOCTL_NR_RENDER, struct zx6k_render)
#define ZX6K_IOCTL_GEM_CREATE_RESOURCE \
  ZX6K_IOWR(19, struct zx6k_create_resource)
#define ZX6K_IOCTL_GEM_CREATE_ALLOCATION \
  ZX6K_IOWR(ZX6K_IOCTL_NR_GEM_CREATE_ALLOCATION, struct zx6k_alloc)
#define ZX6K_IOCTL_GEM_MAP_GTT \
  ZX6K_IOWR(ZX6K_IOCTL_NR_GEM_MAP_GTT, struct zx6k_gem_map)
#define ZX6K_IOCTL_CREATE_CONTEXT \
  ZX6K_IOWR(ZX6K_IOCTL_NR_CREATE_CONTEXT, struct zx6k_create_context)
#define ZX6K_IOCTL_DESTROY_CONTEXT \
  ZX6K_IOWR(ZX6K_IOCTL_NR_DESTROY_CONTEXT, struct zx6k_destroy_context)
#define ZX6K_IOCTL_ADD_HW_CTX_BUF \
  ZX6K_IOWR(27, struct zx6k_add_hw_ctx_buf)

#endif
