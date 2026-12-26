# Firmware pour le STM32H743 de la carte v2 : mêmes Engine/ et Game/ que le F429.
#   make -C h7        compile dans h7/build
#   make -C h7 flash  ST-LINK

PREFIX ?= arm-none-eabi-
CC = $(PREFIX)gcc
BUILD_DIR ?= build
TARGET = GameGirl-H743

SOURCES = main.c storage.c update.c \
  $(filter-out %/storage.c %/update.c,$(wildcard ../Engine/Src/*.c)) \
  $(wildcard ../Game/*/*.c) \
  ../Drivers/ili9341/ili9341.c ../Src/syscalls.c ../Src/sysmem.c \
  Drivers/Device/system_stm32h7xx.c $(wildcard Drivers/HAL/Src/*.c)
OBJECTS = $(addprefix $(BUILD_DIR)/,$(notdir $(SOURCES:.c=.o))) $(BUILD_DIR)/startup_stm32h743xx.o
VPATH = $(sort $(dir $(SOURCES))) Drivers/Device

MCU = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
CFLAGS = $(MCU) -std=gnu17 -O2 -g -Wall -ffunction-sections -fdata-sections -MMD -MP \
  -DUSE_HAL_DRIVER -DSTM32H743xx \
  -I. -IDrivers/HAL/Inc -IDrivers/HAL/Inc/Legacy -IDrivers/Device -I../Drivers/CMSIS/Include \
  -I../Drivers/ili9341 -I../Engine/Inc $(addprefix -I,$(wildcard ../Game/*))
LDFLAGS = $(MCU) -specs=nano.specs -TSTM32H743_FLASH.ld -Wl,--gc-sections -Wl,-Map=$(BUILD_DIR)/$(TARGET).map -lc -lm -lnosys

all: $(BUILD_DIR)/$(TARGET).bin

$(BUILD_DIR)/%.o: %.c Makefile | $(BUILD_DIR)
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/%.o: %.s Makefile | $(BUILD_DIR)
	$(CC) -c $(MCU) -x assembler-with-cpp $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) STM32H743_FLASH.ld
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	$(PREFIX)size $@

$(BUILD_DIR)/%.bin: $(BUILD_DIR)/%.elf
	$(PREFIX)objcopy -O binary $< $@

$(BUILD_DIR):
	mkdir -p $@

flash: $(BUILD_DIR)/$(TARGET).elf
	openocd -f interface/stlink.cfg -f target/stm32h7x.cfg -c "program $< verify reset exit"

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all flash clean
-include $(wildcard $(BUILD_DIR)/*.d)
