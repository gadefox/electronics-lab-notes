NAME = blink

BSP = ../../sdk
DEV = $(BSP)/dev/src
STD = $(BSP)/std/src

PREFIX  = arm-none-eabi
CC      = $(PREFIX)-gcc
OBJCOPY = $(PREFIX)-objcopy
SIZE    = $(PREFIX)-size

ARCH    = -mcpu=cortex-m0 -mthumb -msoft-float
INCS    = -I. -I$(BSP)/cmsis -I$(BSP)/dev/inc -I$(BSP)/std/inc
CFLAGS  = $(ARCH) $(INCS) -Os -std=gnu99 -Wall -Wextra -ffunction-sections \
			-fdata-sections -fno-common
LDFLAGS = $(ARCH) -T$(DEV)/gcc/gcc_arm.ld -nostartfiles -Wl,--gc-sections \
			-Wl,-Map=$(NAME).map

BSP_OBJS = $(DEV)/gcc/startup.o $(DEV)/sysbase.o $(STD)/gpio.o

OBJS = main.o

all: $(NAME).bin

$(NAME).elf: $(BSP_OBJS) $(OBJS)
	$(CC) $^ $(LDFLAGS) -o $@
	$(SIZE) $@

$(NAME).bin: $(NAME).elf
	$(OBJCOPY) -O binary $< $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.S
	$(CC) $(CFLAGS) -c $< -o $@

flash: $(NAME).bin
	/opt/openocd-nuvoton/bin/openocd -f vw_nc03/fw/nuc131.cfg \
	  -c "init; reset halt; numicro chip_erase; program fw.bin 0x0 verify; reset; exit"

clean:
	rm -f $(BSP_OBJS) $(OBJS) $(NAME).bin $(NAME).elf $(NAME).map

.PHONY: all flash clean
