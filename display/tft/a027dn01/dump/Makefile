# Build LCD register reader for STM8S103K3
CC      := sdcc
OBJCOPY := objcopy
CFLAGS  := -mstm8 --std-c99
TARGET  := dump
BUILD   := out

all: $(BUILD)/$(TARGET).bin

$(BUILD):
	mkdir -p $@

$(BUILD)/$(TARGET).ihx: $(TARGET).c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).ihx
	$(OBJCOPY) -I ihex -O binary $< $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
