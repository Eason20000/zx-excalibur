/*
 * M1b sequence replay: submit a whole captured frame (all zxRender calls, in
 * order, on one context) with allocations recreated from the vendor
 * descriptors.
 *
 * The vendor splits one frame across several submissions that share context
 * state, so replaying a single capture cannot reproduce the picture.  This
 * tool replays every capture in a directory in order.
 *
 * Directory layout (produced by tools/zx-seq-build.py in the research repo):
 *   layout.txt   <handle> res <desc> [content]
 *                <handle> alloc <w> <h> <usage> <format> <access> <tiled>
 *                <handle> buf <size> [content]
 *   cap-N.bin    captures, submitted in numeric order
 *   global.bin   8-byte resource private data (optional)
 */
#include "zx6k.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ALLOCS 64
#define MAX_CAPS 32

struct alloc {
  uint32_t vendor;  /* vendor handle */
  struct zx6k_bo bo;
  int mapped;
};

struct capture {
  uint32_t cmd_length;
  uint32_t alloc_count;
  uint32_t patch_count;
  uint32_t handles[MAX_ALLOCS];
  uint8_t *patches;
  uint8_t *cmd;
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
  size_t off = 64;
  int ret;

  ret = read_file(path, &d, &len);
  if (ret < 0)
    return ret;
  if (len < 64) {
    free(d);
    return -EINVAL;
  }

  cap->cmd_length = *(uint32_t *)(d + 4);
  cap->alloc_count = *(uint32_t *)(d + 8);
  cap->patch_count = *(uint32_t *)(d + 12);
  if (cap->alloc_count > MAX_ALLOCS) {
    free(d);
    return -EINVAL;
  }

  for (uint32_t i = 0; i < cap->alloc_count; i++)
    cap->handles[i] = *(uint32_t *)(d + off + i * 8);
  off += cap->alloc_count * 8;

  cap->patches = malloc((size_t)cap->patch_count * 24 + 1);
  memcpy(cap->patches, d + off, (size_t)cap->patch_count * 24);
  off += cap->patch_count * 24;
  off += *(uint32_t *)(d + 16) * 16; /* sync object list */

  if (off + 16 > len) {
    free(d);
    return -EINVAL;
  }
  off += 16; /* cmdbuf array entry */
  if (off + cap->cmd_length > len) {
    free(d);
    return -EINVAL;
  }
  cap->cmd = malloc(cap->cmd_length);
  memcpy(cap->cmd, d + off, cap->cmd_length);
  free(d);
  return 0;
}

static struct alloc *find_alloc(struct alloc *allocs, uint32_t count,
                                uint32_t vendor)
{
  for (uint32_t i = 0; i < count; i++)
    if (allocs[i].vendor == vendor)
      return &allocs[i];
  return NULL;
}

static int copy_content(const char *dir, const char *name, struct alloc *a)
{
  char path[512];
  uint8_t *data;
  size_t len;
  int ret;

  if (!name[0] || !a || !a->mapped)
    return 0;
  snprintf(path, sizeof path, "%s/%s", dir, name);
  ret = read_file(path, &data, &len);
  if (ret < 0)
    return ret;
  memcpy(a->bo.map, data, len < a->bo.size ? len : a->bo.size);
  free(data);
  return 0;
}

static int create_bo(struct zx6k_device *dev, const char *dir, const char *kind,
                     char **args, unsigned vendor, uint8_t *global,
                     size_t global_len, struct alloc *a)
{
  int ret;

  if (!strcmp(kind, "res")) {
    struct zx6k_alloc_info info = {0};
    uint8_t *desc = NULL;
    size_t desc_len = 0;
    uint32_t res = 0;
    char path[512];

    snprintf(path, sizeof path, "%s/%s", dir, args[0]);
    ret = read_file(path, &desc, &desc_len);
    if (ret < 0) {
      fprintf(stderr, "desc 0x%x: %s\n", vendor, strerror(-ret));
      return ret;
    }
    info.private_data = (uint64_t)(uintptr_t)desc;
    info.private_size = (uint32_t)desc_len;
    ret = zx6k_create_resource(dev, &info, 1, global,
                               (uint32_t)global_len, &res);
    free(desc);
    if (ret < 0) {
      fprintf(stderr, "resource 0x%x: %s\n", vendor, strerror(-ret));
      return ret;
    }
    a->bo.handle = info.handle;
    a->bo.size = info.size;
  } else if (!strcmp(kind, "alloc")) {
    ret = zx6k_alloc(dev, (uint32_t)strtoul(args[1], NULL, 0),
                     (uint32_t)strtoul(args[2], NULL, 0),
                     (uint32_t)strtoul(args[3], NULL, 0),
                     (uint32_t)strtoul(args[4], NULL, 0),
                     (uint32_t)strtoul(args[5], NULL, 0),
                     (int)strtoul(args[6], NULL, 0), &a->bo);
    if (ret < 0) {
      fprintf(stderr, "alloc 0x%x: %s\n", vendor, strerror(-ret));
      return ret;
    }
  } else if (!strcmp(kind, "buf")) {
    ret = zx6k_alloc(dev, (uint32_t)strtoul(args[0], NULL, 0), 1,
                     ZX6K_FORMAT_R8_UNORM,
                     ZX6K_USAGE_SHADER_BUFFER | ZX6K_USAGE_DATA_BUFFER,
                     ZX6K_ACCESS_CPU_ALMOST, 0, &a->bo);
    if (ret < 0) {
      fprintf(stderr, "buf 0x%x: %s\n", vendor, strerror(-ret));
      return ret;
    }
  } else {
    return -EINVAL;
  }

  a->mapped = zx6k_bo_map(dev, &a->bo) == 0;
  if (!a->mapped) {
    printf("alloc 0x%02x handle=%u size=%u not mappable\n", vendor,
           a->bo.handle, a->bo.size);
    return 0;
  }
  printf("alloc 0x%02x handle=%u gpu=%#x size=%u\n", vendor, a->bo.handle,
         a->bo.gpu_addr, a->bo.size);

  /* The content file, when present, is the last argument. */
  {
    char *content = NULL;
    if (!strcmp(kind, "res"))
      content = args[1];
    else if (!strcmp(kind, "alloc"))
      content = args[7];
    else
      content = args[1];
    if (content && content[0]) {
      ret = copy_content(dir, content, a);
      if (ret < 0)
        fprintf(stderr, "content 0x%x: %s\n", vendor, strerror(-ret));
    }
  }
  return 0;
}

static int load_layout(struct zx6k_device *dev, const char *dir,
                       struct alloc *allocs, uint32_t *count)
{
  char path[512];
  FILE *f;
  char line[768];
  uint8_t *global = NULL;
  size_t global_len = 0;
  int ret;

  snprintf(path, sizeof path, "%s/global.bin", dir);
  if (read_file(path, &global, &global_len) < 0) {
    global = calloc(1, 8);
    global_len = 8;
  }

  snprintf(path, sizeof path, "%s/layout.txt", dir);
  f = fopen(path, "r");
  if (!f) {
    ret = -errno;
    free(global);
    return ret;
  }

  while (fgets(line, sizeof line, f)) {
    char kind[32];
    char a1[256] = {0}, a2[256] = {0}, a3[256] = {0}, a4[256] = {0};
    char a5[256] = {0}, a6[256] = {0}, a7[256] = {0};
    char *args[8] = {a1, a2, a3, a4, a5, a6, a7, NULL};
    unsigned vendor;
    struct alloc *a;

    if (line[0] == '#' || line[0] == '\n')
      continue;
    if (sscanf(line, "%x %31s %255s %255s %255s %255s %255s %255s %255s",
               &vendor, kind, a1, a2, a3, a4, a5, a6, a7) < 2)
      continue;

    a = find_alloc(allocs, *count, vendor);
    if (!a) {
      if (*count >= MAX_ALLOCS) {
        fclose(f);
        free(global);
        return -EINVAL;
      }
      a = &allocs[(*count)++];
      memset(a, 0, sizeof *a);
      a->vendor = vendor;
    }

    ret = create_bo(dev, dir, kind, args, vendor, global, global_len, a);
    if (ret < 0) {
      fclose(f);
      free(global);
      return ret;
    }
  }
  fclose(f);
  free(global);
  return 0;
}

static void probe_targets(struct alloc *allocs, uint32_t count)
{
  /* Quick check of the render target and the linear resolve surface. */
  static const uint32_t ids[] = {0x1c, 0x1d, 0x15};
  for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; i++) {
    struct alloc *a = find_alloc(allocs, count, ids[i]);
    size_t nz = 0, j;

    if (!a || !a->bo.map) {
      printf("  target 0x%02x: not mappable\n", ids[i]);
      continue;
    }
    for (j = 0; j < a->bo.size; j++)
      if (((const uint8_t *)a->bo.map)[j])
        nz++;
    printf("  target 0x%02x: nz=%zu first=%08x\n", ids[i], nz,
           *(const uint32_t *)a->bo.map);
  }
}

static void scan_allocs(struct alloc *allocs, uint32_t count)
{
  printf("scan:\n");
  for (uint32_t i = 0; i < count; i++) {
    struct alloc *a = &allocs[i];
    size_t nonzero = 0, j;
    const uint8_t *p = a->bo.map;

    if (!p)
      continue;
    for (j = 0; j < a->bo.size; j++)
      if (p[j])
        nonzero++;
    if (!nonzero)
      continue;
    printf("  0x%02x nonzero=%zu/%u first:", a->vendor, nonzero, a->bo.size);
    {
      const uint32_t *w = (const uint32_t *)p;
      uint32_t k, n = a->bo.size / 4;
      for (k = 0; k < 4 && k < n; k++)
        printf(" %08x", w[k]);
    }
    if (a->bo.size <= 0x20000) {
      /* Most common dword reveals a flat clear colour. */
      const uint32_t *w = (const uint32_t *)p;
      uint32_t n = a->bo.size / 4, k, m, best = 0, best_count = 0;
      for (k = 0; k < n && k < 256; k++) {
        uint32_t c = 0;
        for (m = 0; m < n; m++)
          if (w[m] == w[k])
            c++;
        if (c > best_count) {
          best_count = c;
          best = w[k];
        }
      }
      if (best_count > 16)
        printf(" | most common %08x x%u", best, best_count);
    }
    printf("\n");
  }
}

int main(int argc, char **argv)
{
  struct zx6k_device dev;
  struct alloc allocs[MAX_ALLOCS] = {{0}};
  uint32_t alloc_count = 0;
  uint32_t ctx = 0;
  const char *dir;
  int no_submit = 0, ret, i, n_caps = 0;
  int scan_after = 0, has_only = 0;
  const char *device = "/dev/dri/card1";
  char only[MAX_CAPS] = {0};
  char path[512];

  if (argc < 2) {
    fprintf(stderr,
            "usage: %s <sequence-dir> [--no-submit] [--scan-after] "
            "[--only N,M] [--device PATH]\n",
            argv[0]);
    return 1;
  }
  dir = argv[1];
  for (i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "--no-submit"))
      no_submit = 1;
    else if (!strcmp(argv[i], "--scan-after"))
      scan_after = 1;
    else if (!strcmp(argv[i], "--device") && i + 1 < argc)
      device = argv[++i];
    else if (!strcmp(argv[i], "--only") && i + 1 < argc) {
      char *s = argv[++i], *tok;
      for (tok = strtok(s, ","); tok && *tok; tok = strtok(NULL, ",")) {
        int n = atoi(tok);
        if (n >= 0 && n < MAX_CAPS) {
          only[n] = 1;
          has_only = 1;
        }
      }
    }
  }

  ret = zx6k_open(&dev, device);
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

  ret = load_layout(&dev, dir, allocs, &alloc_count);
  if (ret < 0) {
    fprintf(stderr, "layout: %s\n", strerror(-ret));
    return 1;
  }

  if (no_submit) {
    printf("no-submit: %u allocations created\n", alloc_count);
    goto out;
  }

  for (i = 0; i < MAX_CAPS; i++) {
    struct capture cap = {0};
    struct zx6k_alloc_entry entries[MAX_ALLOCS] = {{0}};
    uint32_t j;

    snprintf(path, sizeof path, "%s/cap-%d.bin", dir, i);
    if (parse_capture(path, &cap) < 0)
      break;
    if (has_only && !only[i]) {
      free(cap.cmd);
      free(cap.patches);
      continue;
    }
    n_caps++;

    for (j = 0; j < cap.alloc_count; j++) {
      struct alloc *a;

      if (cap.handles[j] == 0) {
        entries[j].handle = 0;
        continue;
      }
      a = find_alloc(allocs, alloc_count, cap.handles[j]);
      if (!a) {
        fprintf(stderr, "cap %d: unknown handle 0x%x at index %u\n", i,
                cap.handles[j], j);
        return 1;
      }
      entries[j].handle = a->bo.handle;
    }

    {
      struct alloc *cmd_bo = find_alloc(allocs, alloc_count, cap.handles[1]);
      if (!cmd_bo || !cmd_bo->mapped) {
        fprintf(stderr, "cap %d: cmdbuf handle not mapped\n", i);
        return 1;
      }
      if (cap.cmd_length > cmd_bo->bo.size) {
        fprintf(stderr, "cap %d: cmd %u > bo %u\n", i, cap.cmd_length,
                cmd_bo->bo.size);
        return 1;
      }
      memcpy(cmd_bo->bo.map, cap.cmd, cap.cmd_length);

      printf("submit %d: %u bytes, %u allocs, %u patches\n", i,
             cap.cmd_length, cap.alloc_count, cap.patch_count);
      ret = zx6k_submit(&dev, ctx, cmd_bo->bo.map, cap.cmd_length, entries,
                        cap.alloc_count, (const struct zx6k_patch *)cap.patches,
                        cap.patch_count, 0);
      if (ret < 0) {
        fprintf(stderr, "submit %d: %s\n", i, strerror(-ret));
        return 1;
      }
      ret = zx6k_wait_idle(&dev);
      if (ret < 0) {
        fprintf(stderr, "wait %d: %s\n", i, strerror(-ret));
        return 1;
      }
      printf("  idle\n");
      if (scan_after)
        probe_targets(allocs, alloc_count);
    }

    free(cap.cmd);
    free(cap.patches);
  }

  printf("%d submits done\n", n_caps);
  scan_allocs(allocs, alloc_count);

out:
  for (i = 0; i < (int)alloc_count; i++)
    zx6k_bo_unmap(&allocs[i].bo);
  zx6k_destroy_context(&dev, ctx);
  zx6k_close(&dev);
  return 0;
}
