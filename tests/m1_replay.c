/*
 * M1 replay: submit a captured command stream with recreated allocations.
 *
 * Capture format (research capture shim):
 *   64-byte zx_render_t, allocation list (8 bytes each), patch list
 *   (24 bytes each), sync list (16 bytes each), then cmdbuf entries
 *   (16 bytes each) followed by the command bytes.
 *
 * Allocation plan, one line per index:
 *   0 null
 *   1 rescmdbuf <desc-file>
 *   2 res <desc-file> [content-file]
 *   3 rt <width> <height> <format>
 *   4 alloc <w> <h> <usage> <format> <access> <tiled> [content-file]
 *   5 buf <size> [content-file]
 *
 * desc files are the vendor 192-byte per-allocation private descriptors;
 * global.bin in the same directory is the 8-byte resource private data.
 */
#include "zx6k.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ALLOCS 64

struct capture {
  uint32_t command_length;
  uint32_t alloc_count;
  uint32_t patch_count;
  uint32_t sync_count;
  uint32_t cmdbuf_count;
  uint8_t *allocs;
  uint8_t *patches;
  uint8_t *syncs;
  uint8_t *cmd;
  uint32_t cmd_size;
};

enum plan_kind {
  PLAN_NULL,
  PLAN_CMDBUF,
  PLAN_BUF,
  PLAN_RT,
  PLAN_RES,
  PLAN_RES_CMDBUF,
  PLAN_ALLOC,
};

struct plan {
  enum plan_kind kind;
  uint32_t size;
  uint32_t width;
  uint32_t height;
  uint32_t format;
  uint32_t usage;
  uint32_t access;
  uint32_t tiled;
  char content[256];
  char desc[256];
};

static int read_file(const char *path, uint8_t **out, size_t *out_size)
{
  FILE *f = fopen(path, "rb");
  long size;
  uint8_t *buf;

  if (!f)
    return -errno;
  if (fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    return -EIO;
  }
  size = ftell(f);
  if (size < 0) {
    fclose(f);
    return -EIO;
  }
  rewind(f);
  buf = malloc((size_t)size ? (size_t)size : 1);
  if (!buf) {
    fclose(f);
    return -ENOMEM;
  }
  if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
    free(buf);
    fclose(f);
    return -EIO;
  }
  fclose(f);
  *out = buf;
  *out_size = (size_t)size;
  return 0;
}

static int parse_capture(const char *path, struct capture *cap)
{
  uint8_t *d;
  size_t len;
  size_t off;
  int ret;

  ret = read_file(path, &d, &len);
  if (ret < 0)
    return ret;
  if (len < 64) {
    free(d);
    return -EINVAL;
  }

  cap->command_length = *(uint32_t *)(d + 4);
  cap->alloc_count = *(uint32_t *)(d + 8);
  cap->patch_count = *(uint32_t *)(d + 12);
  cap->sync_count = *(uint32_t *)(d + 16);
  cap->cmdbuf_count = *(uint32_t *)(d + 24);
  if (cap->alloc_count > MAX_ALLOCS || cap->cmdbuf_count != 1) {
    free(d);
    return -EINVAL;
  }

  off = 64;
  cap->allocs = d + off;
  off += cap->alloc_count * 8;
  cap->patches = d + off;
  off += cap->patch_count * 24;
  cap->syncs = d + off;
  off += cap->sync_count * 16;

  if (off + 16 > len) {
    free(d);
    return -EINVAL;
  }
  cap->cmd_size = *(uint32_t *)(d + off + 8);
  off += 16;
  if (off + cap->cmd_size > len) {
    free(d);
    return -EINVAL;
  }
  cap->cmd = d + off;
  return 0;
}

static int parse_plan(const char *path, struct plan *plans)
{
  FILE *f = fopen(path, "r");
  char line[768];

  if (!f)
    return -errno;
  while (fgets(line, sizeof line, f)) {
    unsigned index;
    char kind[32];
    char a1[256] = {0}, a2[256] = {0}, a3[256] = {0};
    char a4[256] = {0}, a5[256] = {0}, a6[256] = {0}, a7[256] = {0};

    if (line[0] == '#' || line[0] == '\n')
      continue;
    if (sscanf(line, "%u %31s %255s %255s %255s %255s %255s %255s %255s",
               &index, kind, a1, a2, a3, a4, a5, a6, a7) < 2)
      continue;
    if (index >= MAX_ALLOCS)
      return -EINVAL;

    if (!strcmp(kind, "null")) {
      plans[index].kind = PLAN_NULL;
    } else if (!strcmp(kind, "cmdbuf")) {
      plans[index].kind = PLAN_CMDBUF;
      plans[index].size = a1[0] ? (uint32_t)strtoul(a1, NULL, 0) : 0;
    } else if (!strcmp(kind, "buf")) {
      plans[index].kind = PLAN_BUF;
      plans[index].size = (uint32_t)strtoul(a1, NULL, 0);
      snprintf(plans[index].content, sizeof plans[index].content, "%s", a2);
    } else if (!strcmp(kind, "rt")) {
      plans[index].kind = PLAN_RT;
      plans[index].width = (uint32_t)strtoul(a1, NULL, 0);
      plans[index].height = (uint32_t)strtoul(a2, NULL, 0);
      plans[index].format = (uint32_t)strtoul(a3, NULL, 0);
    } else if (!strcmp(kind, "res")) {
      plans[index].kind = PLAN_RES;
      snprintf(plans[index].desc, sizeof plans[index].desc, "%s", a1);
      snprintf(plans[index].content, sizeof plans[index].content, "%s", a2);
    } else if (!strcmp(kind, "rescmdbuf")) {
      plans[index].kind = PLAN_RES_CMDBUF;
      snprintf(plans[index].desc, sizeof plans[index].desc, "%s", a1);
    } else if (!strcmp(kind, "alloc")) {
      plans[index].kind = PLAN_ALLOC;
      plans[index].width = (uint32_t)strtoul(a1, NULL, 0);
      plans[index].height = (uint32_t)strtoul(a2, NULL, 0);
      plans[index].usage = (uint32_t)strtoul(a3, NULL, 0);
      plans[index].format = (uint32_t)strtoul(a4, NULL, 0);
      plans[index].access = (uint32_t)strtoul(a5, NULL, 0);
      plans[index].tiled = (uint32_t)strtoul(a6, NULL, 0);
      snprintf(plans[index].content, sizeof plans[index].content, "%s", a7);
    }
  }
  fclose(f);
  return 0;
}

static int copy_content(const char *dir, const char *name, void *dst,
                        size_t size)
{
  char path[512];
  uint8_t *data;
  size_t len;
  int ret;

  if (!name[0])
    return 0;
  snprintf(path, sizeof path, "%s/%s", dir, name);
  ret = read_file(path, &data, &len);
  if (ret < 0)
    return ret;
  memcpy(dst, data, len < size ? len : size);
  free(data);
  return 0;
}

static int read_desc(const char *dir, const char *name, uint8_t **desc,
                     size_t *len)
{
  char path[512];

  snprintf(path, sizeof path, "%s/%s", dir, name);
  return read_file(path, desc, len);
}

int main(int argc, char **argv)
{
  struct zx6k_device dev;
  struct zx6k_bo bos[MAX_ALLOCS] = {0};
  struct zx6k_alloc_entry entries[MAX_ALLOCS] = {0};
  struct plan plans[MAX_ALLOCS] = {{0}};
  struct capture cap = {0};
  const char *capture_path;
  const char *dir;
  uint32_t ctx = 0;
  uint8_t *cmd = NULL;
  uint32_t cmd_size;
  uint8_t *global = NULL;
  size_t global_len = 0;
  int rt_index = -1;
  int no_submit = 0;
  int no_044 = 0;
  int i, ret;

  if (argc < 3) {
    fprintf(stderr, "usage: %s <capture.bin> <alloc-dir>\n", argv[0]);
    return 1;
  }
  capture_path = argv[1];
  dir = argv[2];
  if (argc > 3 && !strcmp(argv[3], "--no-submit"))
    no_submit = 1;
  if (argc > 3 && !strcmp(argv[3], "--no-044"))
    no_044 = 1;

  ret = parse_capture(capture_path, &cap);
  if (ret < 0) {
    fprintf(stderr, "capture: %s\n", strerror(-ret));
    return 1;
  }
  {
    char path[512];
    snprintf(path, sizeof path, "%s/layout.txt", dir);
    ret = parse_plan(path, plans);
    if (ret < 0) {
      fprintf(stderr, "layout: %s\n", strerror(-ret));
      return 1;
    }
    snprintf(path, sizeof path, "%s/global.bin", dir);
    if (read_file(path, &global, &global_len) < 0) {
      global = calloc(1, 8);
      global_len = 8;
    }
  }

  ret = zx6k_open(&dev, "/dev/dri/card1");
  if (ret < 0) {
    fprintf(stderr, "open: %s\n", strerror(-ret));
    return 1;
  }
  ret = zx6k_create_context(&dev, 0, 0, &ctx);
  if (ret < 0) {
    fprintf(stderr, "context: %s\n", strerror(-ret));
    return 1;
  }
  for (i = 1; i <= 4; i++) {
    ret = zx6k_add_hw_ctx_buf(&dev, ctx, (uint32_t)i);
    if (ret < 0) {
      fprintf(stderr, "add_hw_ctx_buf %d: %s\n", i, strerror(-ret));
      return 1;
    }
  }
  printf("context=%u hw_ctx=1..4\n", ctx);

  for (i = 0; i < (int)cap.alloc_count; i++) {
    uint32_t handle;
    uint32_t flags;

    memcpy(&handle, cap.allocs + i * 8, 4);
    memcpy(&flags, cap.allocs + i * 8 + 4, 4);
    if (i == 0 || plans[i].kind == PLAN_NULL || handle == 0) {
      entries[i].handle = 0;
      entries[i].flags = 0;
      continue;
    }

    if (plans[i].kind == PLAN_RES || plans[i].kind == PLAN_RES_CMDBUF) {
      struct zx6k_alloc_info info = {0};
      uint8_t *desc = NULL;
      size_t desc_len = 0;
      uint32_t res = 0;

      ret = read_desc(dir, plans[i].desc, &desc, &desc_len);
      if (ret < 0) {
        fprintf(stderr, "desc %d: %s\n", i, strerror(-ret));
        return 1;
      }
      info.private_data = (uint64_t)(uintptr_t)desc;
      info.private_size = (uint32_t)desc_len;
      ret = zx6k_create_resource(&dev, &info, 1, global,
                                 (uint32_t)global_len, &res);
      free(desc);
      if (ret < 0) {
        fprintf(stderr, "resource %d: %s\n", i, strerror(-ret));
        return 1;
      }
      bos[i].handle = info.handle;
      bos[i].size = info.size;
      ret = zx6k_bo_map(&dev, &bos[i]);
      if (ret < 0) {
        fprintf(stderr, "map resource %d: %s\n", i, strerror(-ret));
        return 1;
      }
      if (plans[i].kind == PLAN_RES_CMDBUF) {
        cmd = bos[i].map;
        cmd_size = cap.cmd_size;
        memcpy(cmd, cap.cmd, cmd_size);
      } else {
        ret = copy_content(dir, plans[i].content, bos[i].map, bos[i].size);
        if (ret < 0) {
          fprintf(stderr, "content %d: %s\n", i, strerror(-ret));
          return 1;
        }
      }
      printf("alloc %2d res handle=%u size=%u\n", i, bos[i].handle,
             bos[i].size);
    } else if (plans[i].kind == PLAN_ALLOC) {
      ret = zx6k_alloc(&dev, plans[i].width, plans[i].height,
                       plans[i].format, plans[i].usage, plans[i].access,
                       (int)plans[i].tiled, &bos[i]);
      if (ret < 0) {
        fprintf(stderr, "alloc %d: %s\n", i, strerror(-ret));
        return 1;
      }
      ret = zx6k_bo_map(&dev, &bos[i]);
      if (ret < 0) {
        fprintf(stderr, "map %d: %s\n", i, strerror(-ret));
        return 1;
      }
      ret = copy_content(dir, plans[i].content, bos[i].map, bos[i].size);
      if (ret < 0) {
        fprintf(stderr, "content %d: %s\n", i, strerror(-ret));
        return 1;
      }
      printf("alloc %2d single handle=%u gpu=%#x size=%u\n", i,
             bos[i].handle, bos[i].gpu_addr, bos[i].size);
    } else if (plans[i].kind == PLAN_RT) {
      ret = zx6k_alloc(&dev, plans[i].width, plans[i].height,
                       plans[i].format, ZX6K_USAGE_RENDER_TARGET,
                       ZX6K_ACCESS_CPU_ALMOST, 0, &bos[i]);
      if (ret < 0) {
        fprintf(stderr, "rt %d: %s\n", i, strerror(-ret));
        return 1;
      }
      ret = zx6k_bo_map(&dev, &bos[i]);
      if (ret < 0) {
        fprintf(stderr, "map rt %d: %s\n", i, strerror(-ret));
        return 1;
      }
      rt_index = i;
      printf("alloc %2d rt handle=%u gpu=%#x size=%u\n", i, bos[i].handle,
             bos[i].gpu_addr, bos[i].size);
    } else {
      uint32_t size = plans[i].size ? plans[i].size : 0x1000;
      ret = zx6k_alloc(&dev, size, 1, ZX6K_FORMAT_R8_UNORM,
                       ZX6K_USAGE_SHADER_BUFFER | ZX6K_USAGE_DATA_BUFFER,
                       ZX6K_ACCESS_CPU_ALMOST, 0, &bos[i]);
      if (ret < 0) {
        fprintf(stderr, "buf %d: %s\n", i, strerror(-ret));
        return 1;
      }
      ret = zx6k_bo_map(&dev, &bos[i]);
      if (ret < 0) {
        fprintf(stderr, "map buf %d: %s\n", i, strerror(-ret));
        return 1;
      }
      ret = copy_content(dir, plans[i].content, bos[i].map, bos[i].size);
      if (ret < 0) {
        fprintf(stderr, "content %d: %s\n", i, strerror(-ret));
        return 1;
      }
      printf("alloc %2d buf handle=%u gpu=%#x size=%u\n", i, bos[i].handle,
             bos[i].gpu_addr, bos[i].size);
    }
    entries[i].handle = bos[i].handle;
    entries[i].flags = flags;
  }

  if (!cmd) {
    fprintf(stderr, "no cmdbuf allocation\n");
    return 1;
  }
  if (no_submit) {
    printf("no-submit: allocations created, not submitting\n");
    for (i = 0; i < (int)cap.alloc_count; i++)
      zx6k_bo_unmap(&bos[i]);
    zx6k_destroy_context(&dev, ctx);
    zx6k_close(&dev);
    return 0;
  }

  {
    uint8_t *patch_data = cap.patches;
    uint32_t patch_count = cap.patch_count;

    if (no_044) {
      uint8_t *filtered = malloc((size_t)cap.patch_count * 24);
      uint32_t n = 0;
      for (i = 0; i < (int)cap.patch_count; i++) {
        uint32_t type;
        memcpy(&type, cap.patches + i * 24 + 8, 4);
        if (type == 0x44)
          continue;
        memcpy(filtered + n * 24, cap.patches + i * 24, 24);
        n++;
      }
      patch_data = filtered;
      patch_count = n;
      printf("filtered out %u type-0x44 patch(es)\n",
             cap.patch_count - n);
    }
    printf("submit %u bytes, %u allocs, %u patches, rt=%d\n", cmd_size,
           cap.alloc_count, patch_count, rt_index);
    ret = zx6k_submit(&dev, ctx, cmd, cmd_size, entries, cap.alloc_count,
                      (const struct zx6k_patch *)patch_data, patch_count, 0);
    if (no_044)
      free(patch_data);
  }
  if (ret < 0) {
    fprintf(stderr, "submit: %s\n", strerror(-ret));
    return 1;
  }
  ret = zx6k_wait_idle(&dev);
  if (ret < 0) {
    fprintf(stderr, "wait: %s\n", strerror(-ret));
    return 1;
  }
  printf("idle\n");

  printf("scan:\n");
  for (i = 0; i < (int)cap.alloc_count; i++) {
    size_t j, nz = 0;
    const uint8_t *p = bos[i].map;
    if (!p)
      continue;
    for (j = 0; j < bos[i].size; j++)
      if (p[j])
        nz++;
    if (nz)
      printf("  alloc %2d nonzero=%zu/%u\n", i, nz, bos[i].size);
  }
  if (rt_index >= 0 && bos[rt_index].map) {
    uint32_t w = plans[rt_index].width;
    uint32_t h = plans[rt_index].height;
    const uint32_t *px = bos[rt_index].map;
    uint32_t center = px[(h / 2) * (bos[rt_index].pitch / 4) + w / 2];
    printf("rt %ux%u pitch=%u center=%#010x\n", w, h, bos[rt_index].pitch,
           center);
    printf("rt first:");
    for (i = 0; i < 16; i++)
      printf(" %08x", px[i]);
    printf("\n");
  }

  for (i = 0; i < (int)cap.alloc_count; i++)
    zx6k_bo_unmap(&bos[i]);
  zx6k_destroy_context(&dev, ctx);
  zx6k_close(&dev);
  return 0;
}
