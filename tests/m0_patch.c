/*
 * M0b: verify the patch/relocation path without a type-0x44 record.
 *
 * Allocate a buffer, use it as the command buffer, submit a harmless
 * register write whose value word is patched with the allocation's GPU
 * address, then read the word back.  This checks the GEM-handle ->
 * allocation mapping and the 24-byte patch record.
 */
#include "zx6k.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void perr(const char *what, int err)
{
  fprintf(stderr, "%-20s: %s (%d)\n", what, strerror(err < 0 ? -err : err),
          err);
}

int main(int argc, char **argv)
{
  struct zx6k_device dev;
  struct zx6k_bo bo;
  struct zx6k_alloc_entry allocs[2] = {{0, 0}, {0, 0}};
  struct zx6k_patch patches[2] = {{0}};
  int n_patches = 1;
  uint32_t ctx = 0;
  uint32_t *cmd;
  uint32_t engine = 0;
  int with_044 = 0;
  int ret;

  if (argc > 1)
    engine = (uint32_t)strtoul(argv[1], NULL, 0);
  if (argc > 2 && !strcmp(argv[2], "--with-044"))
    with_044 = 1;

  ret = zx6k_open(&dev, "/dev/dri/card1");
  if (ret < 0) {
    perr("open", ret);
    return 1;
  }
  ret = zx6k_create_context(&dev, engine, 0, &ctx);
  if (ret < 0) {
    perr("context", ret);
    return 1;
  }
  ret = zx6k_add_hw_ctx_buf(&dev, ctx, 0);
  if (ret < 0) {
    perr("add_hw_ctx_buf", ret);
    return 1;
  }
  printf("engine=%u context=%u hw_ctx=0\n", engine, ctx);

  ret = zx6k_alloc(&dev, 0x1000, 1, ZX6K_FORMAT_R8_UNORM,
                   ZX6K_USAGE_SHADER_BUFFER | ZX6K_USAGE_DATA_BUFFER,
                   ZX6K_ACCESS_CPU_ALMOST, 0, &bo);
  if (ret < 0) {
    perr("alloc", ret);
    return 1;
  }
  ret = zx6k_bo_map(&dev, &bo);
  if (ret < 0) {
    perr("map", ret);
    return 1;
  }
  printf("bo handle=%u gpu=%#x size=%u\n", bo.handle, bo.gpu_addr, bo.size);

  cmd = bo.map;
  cmd[0] = 0x90885333u;
  cmd[1] = 0;
  cmd[2] = 0x10032009u;
  cmd[3] = 0x30000410u; /* register write, unit 0, reg 0x410 */
  cmd[4] = 0xffffffffu; /* patched with bo.gpu_addr */
  cmd[5] = (6u << 5) | 1u;

  allocs[1].handle = bo.handle;
  allocs[1].flags = 0;
  patches[0].alloc_index = 1;
  patches[0].type = 0x01; /* full 32-bit address insertion */
  patches[0].alloc_offset = 0;
  patches[0].cmd_offset = 0x10; /* cmd[4] */
  if (with_044) {
    patches[1].alloc_index = 1;
    patches[1].type = 0x44;
    patches[1].alloc_offset = 0xffffffff;
    patches[1].cmd_offset = 0;
    patches[1].aux = 0;
    patches[1].aux2 = 0;
    n_patches = 2;
  }

  printf("submit: %d patch(es), type 0x44 %s\n", n_patches,
         with_044 ? "on" : "off");
  ret = zx6k_submit(&dev, ctx, cmd, 24, allocs, 2, patches, n_patches, 0);
  if (ret < 0) {
    perr("submit", ret);
    return 1;
  }
  ret = zx6k_wait_idle(&dev);
  if (ret < 0) {
    perr("wait", ret);
    return 1;
  }
  printf("patched=%#010x expected=%#010x %s\n", cmd[4], bo.gpu_addr,
         cmd[4] == bo.gpu_addr ? "OK" : "MISMATCH");

  zx6k_bo_unmap(&bo);
  zx6k_destroy_context(&dev, ctx);
  zx6k_close(&dev);
  return 0;
}
