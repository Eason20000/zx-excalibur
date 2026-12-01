/*
 * M0 bring-up probe: open the zx DRM device, create a 3D context, allocate
 * and map a render target, and optionally submit an empty command buffer.
 *
 * Usage: zx6k-m0 [/dev/dri/card1] [--submit]
 */
#include "zx6k.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_error(const char *what, int err)
{
  fprintf(stderr, "%-24s: %s (%d)\n", what, strerror(err < 0 ? -err : err),
          err);
}

static int try_engines(struct zx6k_device *dev, uint32_t *first_ctx,
                       int *first_engine)
{
  int engine;

  *first_ctx = 0;
  *first_engine = -1;

  for (engine = 0; engine < 4; engine++) {
    uint32_t ctx = 0;
    int ret = zx6k_create_context(dev, (uint32_t)engine, 0, &ctx);

    if (ret < 0) {
      printf("engine %d                 : failed (%s)\n", engine,
             strerror(-ret));
      continue;
    }
    printf("engine %d                 : context %u\n", engine, ctx);
    if (*first_engine < 0) {
      *first_ctx = ctx;
      *first_engine = engine;
    } else {
      zx6k_destroy_context(dev, ctx);
    }
  }
  return *first_engine >= 0 ? 0 : -ENODEV;
}

int main(int argc, char **argv)
{
  struct zx6k_device dev;
  struct zx6k_bo rt;
  const char *path = "/dev/dri/card1";
  uint32_t ctx = 0;
  int engine = -1;
  int do_submit = 0;
  long buffer_size = 0;
  int i, ret;

  for (i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--submit"))
      do_submit = 1;
    else if (!strcmp(argv[i], "--buffer") && i + 1 < argc)
      buffer_size = strtol(argv[++i], NULL, 0);
    else
      path = argv[i];
  }

  printf("device                   : %s\n", path);

  ret = zx6k_open(&dev, path);
  if (ret < 0) {
    print_error("zx6k_open", ret);
    return 1;
  }
  printf("fd=%d device=%u\n", dev.fd, dev.id);

  ret = try_engines(&dev, &ctx, &engine);
  if (ret < 0) {
    print_error("no 3D context", ret);
    zx6k_close(&dev);
    return 1;
  }
  printf("using engine %d context %u\n", engine, ctx);

  if (buffer_size > 0) {
    ret = zx6k_alloc(&dev, (uint32_t)buffer_size, 1, ZX6K_FORMAT_R8_UNORM,
                     ZX6K_USAGE_SHADER_BUFFER | ZX6K_USAGE_DATA_BUFFER,
                     ZX6K_ACCESS_CPU_ALMOST, 0, &rt);
  } else {
    ret = zx6k_alloc(&dev, 64, 64, ZX6K_FORMAT_B8G8R8A8_UNORM,
                     ZX6K_USAGE_RENDER_TARGET, ZX6K_ACCESS_CPU_ALMOST, 0,
                     &rt);
  }
  if (ret < 0) {
    print_error("zx6k_alloc", ret);
    zx6k_destroy_context(&dev, ctx);
    zx6k_close(&dev);
    return 1;
  }
  printf("bo                       : handle=%u gpu=%#x size=%u pitch=%u "
         "aligned=%ux%u\n",
         rt.handle, rt.gpu_addr, rt.size, rt.pitch, rt.width, rt.height);

  ret = zx6k_bo_map(&dev, &rt);
  if (ret < 0) {
    print_error("zx6k_bo_map", ret);
    zx6k_destroy_context(&dev, ctx);
    zx6k_close(&dev);
    return 1;
  }
  printf("map                      : %p (%zu bytes)\n", rt.map, rt.map_size);

  memset(rt.map, 0xab, rt.map_size);
  printf("readback[0]              : %#x (expected 0xabababab)\n",
         ((uint32_t *)rt.map)[0]);

  if (do_submit) {
    uint32_t cmd[ZX6K_CMD_HEADER_DWORDS];

    zx6k_cmd_begin(cmd, 0);
    zx6k_cmd_end(cmd, ZX6K_CMD_HEADER_DWORDS);
    printf("submit                   : empty %zu-byte stream\n", sizeof(cmd));
    ret = zx6k_submit(&dev, ctx, cmd, sizeof(cmd), NULL, 0, NULL, 0, 0);
    if (ret < 0)
      print_error("zx6k_submit", ret);
    else {
      ret = zx6k_wait_idle(&dev);
      if (ret < 0)
        print_error("zx6k_wait_idle", ret);
      else
        printf("wait                     : idle\n");
    }
  }

  zx6k_bo_unmap(&rt);
  zx6k_destroy_context(&dev, ctx);
  zx6k_close(&dev);
  return 0;
}
