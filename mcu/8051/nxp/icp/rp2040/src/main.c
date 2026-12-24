#include <stdio.h>
#include "pico/stdlib.h"
#include "icp.h"

//------------------------------------------------------------------------------
// Read-only link test

int main(void) {
  stdio_init_all();
  icp_init();

  while (true) {
    icp_id_t id;
    uint32_t crc;

    icp_enter();
    icp_read_id(&id);
    printf("id: %02X %02X %02X\n", id.mfg, id.id1, id.id2);

    if (icp_crc_global(&crc))
      printf("crc: %08lX\n", (unsigned long)crc);
    else
      printf("crc: timeout\n");

    icp_exit();
    sleep_ms(2000);
  }
}
