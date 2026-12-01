#include "zx6k.h"

void zx6k_cmd_begin(uint32_t *buf, uint32_t seq)
{
  buf[0] = 0x90885333u;
  buf[1] = seq;
  buf[2] = 0x10032009u;
}

void zx6k_cmd_end(uint32_t *buf, uint32_t dwords)
{
  buf[3] = (dwords << 5) | 1u;
}
