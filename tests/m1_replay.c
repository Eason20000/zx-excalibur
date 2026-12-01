/*
 * M1 replay: submit a captured command stream with recreated allocations.
 *
 * The capture format is the one produced by the research capture shim:
 *   64-byte zx_render_t, allocation list (8 bytes each), patch list
 *   (24 bytes each), sync list (16 bytes each), then cmdbuf entries
 *   (16 bytes each) followed by the command bytes.
 *
 * The allocation plan is a text file, one line per allocation index:
 *   0 null
 *   1 cmdbuf [size]
 *   2 buf <size> [content-file]
 *   3 rt <width> <height> <format>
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

enum plan_kind { PLAN_NULL, PLAN_CMDBUF, PLAN_BUF, PLAN_RT };

struct plan {
  enum plan_kind kind;
  uint32_t size;
  uint32_t width;
  uint32_t height;
  uint32_t format;
  char content[256];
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
  if (cap->alloc_count > MAX_ALLOCS ||
      cap->cmdbuf_count != 1) {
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

  /* cmdbuf entry: {u64 ptr; u32 size; u32 pad} */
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
  char line[512];

  if (!f)
    return -errno;
  while (fgets(line, sizeof line, f)) {
    unsigned index;
    char kind[32];
    char arg1[256] = {0};
    char arg2[256] = {0};
    char arg3[256] = {0};

    if (line[0] == '#' || line[0] == '\n')
      continue;
    if (sscanf(line, "%u %31s %255s %255s %255s", &index, kind, arg1, arg2,
               arg3) < 2)
      continue;
    if (index >= MAX_ALLOCS)
      return -EINVAL;

    if (!strcmp(kind, "null")) {
      plans[index].kind = PLAN_NULL;
    } else if (!strcmp(kind, "cmdbuf")) {
      plans[index].kind = PLAN_CMDBUF;
      plans[index].size = arg1[0] ? (uint32_t)strtoul(arg1, NULL, 0) : 0;
    } else if (!strcmp(kind, "buf")) {
      plans[index].kind = PLAN_BUF;
      plans[index].size = (uint32_t)strtoul(arg1, NULL, 0);
      snprintf(plans[index].content, sizeof plans[index].content, "%s", arg2);
    } else if (!strcmp(kind, "rt")) {
      plans[index].kind = PLAN_RT;
      plans[index].width = (uint32_t)strtoul(arg1, NULL, 0);
      plans[index].height = (uint32_t)strtoul(arg2, NULL, 0);
      plans[index].format = (uint32_t)strtoul(arg3, NULL, 0);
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
  int rt_index = -1;
  int i, ret;

  if (argc < 3) {
    fprintf(stderr, "usage: %s <capture.bin> <alloc-dir> [rt-index]\n", argv[0]);
    return 1;
  }
  capture_path = argv[1];
  dir = argv[2];
  if (argc > 3)
    rt_index = atoi(argv[3]);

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

  for (i = 0; i < (int)cap.alloc_count; i++) {
    uint32_t handle;
    uint32_t flags;

    memcpy(&handle, cap.allocs + i * 8, 4);
    memcpy(&flags, cap.allocs + i * 8 + 4, 4);
    if (i == 0 || plans[i].kind == PLAN_NULL) {
      entries[i].handle = 0;
      entries[i].flags = 0;
      continue;
    }
    if (handle == 0) {
      entries[i].handle = 0;
      entries[i].flags = 0;
      continue;
    }

    if (plans[i].kind == PLAN_RT) {
      ret = zx6k_alloc(&dev, plans[i].width, plans[i].height,
                       plans[i].format, ZX6K_USAGE_RENDER_TARGET,
                       ZX6K_ACCESS_CPU_ALMOST, 0, &bos[i]);
    } else {
      uint32_t size = plans[i].size ? plans[i].size : 0x1000;
      ret = zx6k_alloc(&dev, size, 1, ZX6K_FORMAT_R8_UNORM,
                       ZX6K_USAGE_SHADER_BUFFER | ZX6K_USAGE_DATA_BUFFER,
                       ZX6K_ACCESS_CPU_ALMOST, 0, &bos[i]);
    }
    if (ret < 0) {
      fprintf(stderr, "alloc %d: %s\n", i, strerror(-ret));
      return 1;
    }
    ret = zx6k_bo_map(&dev, &bos[i]);
    if (ret < 0) {
      fprintf(stderr, "map %d: %s\n", i, strerror(-ret));
      return 1;
    }
    printf("alloc %2d kind=%d handle=%u gpu=%#x size=%u\n", i, plans[i].kind,
           bos[i].handle, bos[i].gpu_addr, bos[i].size);

    if (plans[i].kind == PLAN_CMDBUF) {
      cmd = bos[i].map;
      cmd_size = cap.cmd_size;
      memcpy(cmd, cap.cmd, cmd_size);
    } else if (plans[i].kind == PLAN_BUF) {
      ret = copy_content(dir, plans[i].content, bos[i].map, bos[i].size);
      if (ret < 0) {
        fprintf(stderr, "content %d: %s\n", i, strerror(-ret));
        return 1;
      }
    }
    entries[i].handle = bos[i].handle;
    entries[i].flags = flags;
    if (plans[i].kind == PLAN_RT)
      rt_index = i;
  }

  if (!cmd) {
    fprintf(stderr, "no cmdbuf allocation\n");
    return 1;
  }

  printf("submit %u bytes, %u allocs, %u patches, rt=%d\n", cmd_size,
         cap.alloc_count, cap.patch_count, rt_index);
  ret = zx6k_submit(&dev, ctx, cmd, cmd_size, entries, cap.alloc_count,
                    (void *)cap.patches, cap.patch_count, 0);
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

  if (rt_index >= 0 && bos[rt_index].map) {
    uint32_t w = plans[rt_index].width;
    uint32_t h = plans[rt_index].height;
    const uint32_t *px = bos[rt_index].map;
    uint32_t center = px[(h / 2) * (bos[rt_index].pitch / 4) + w / 2];
    printf("rt %ux%u pitch=%u center=%#010x\n", w, h, bos[rt_index].pitch,
           center);
  }

  for (i = 0; i < (int)cap.alloc_count; i++)
    zx6k_bo_unmap(&bos[i]);
  zx6k_destroy_context(&dev, ctx);
  zx6k_close(&dev);
  return 0;
}
