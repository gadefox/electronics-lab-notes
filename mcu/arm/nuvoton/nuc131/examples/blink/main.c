#include "nuc131.h"

uint32_t ProcessHardFault(uint32_t lr, uint32_t msp, uint32_t psp) {
  (void)msp;
  (void)psp;
  for (;;);
  return lr;
}

int main(void) {
  SystemCoreClockUpdate();
  GPIO_SetMode(PB, BIT15, GPIO_PMD_OUTPUT);

  for (;;) {
    PB15 ^= 1;
    CLK_SysTickLongDelay(500000);
  }
}
