# Simulateur : make -C sim run (SDL2 requis : brew install sdl2)
BUILD = build
SRC = sim.c $(filter-out ../Engine/Src/update.c,$(wildcard ../Engine/Src/*.c)) $(wildcard ../Game/*/*.c)
OBJ = $(addprefix $(BUILD)/,$(notdir $(SRC:.c=.o)))
VPATH = $(sort $(dir $(SRC)))
CFLAGS = -O2 -g -Wall -Wno-unknown-pragmas -Wno-pointer-to-int-cast -MMD \
  -I. -I../Engine/Inc $(addprefix -I,$(wildcard ../Game/*)) $(shell sdl2-config --cflags)

$(BUILD)/gamegirl: $(OBJ)
	$(CC) $^ $(shell sdl2-config --libs) -lm -o $@

$(BUILD)/%.o: %.c Makefile | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	mkdir $@

run: $(BUILD)/gamegirl
	cd $(BUILD) && ./gamegirl

test: $(BUILD)/gamegirl
	./test.sh

.PHONY: run test
-include $(wildcard $(BUILD)/*.d)
