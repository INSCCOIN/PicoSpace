SRC := $(wildcard ../../src/*.c) main.c
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -std=c11 -D_DEFAULT_SOURCE
SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS := $(shell sdl2-config --libs)

picospace: $(SRC) $(wildcard ../../src/*.h)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(SRC) $(SDL_LIBS) -lm

clean:
	rm -f picospace
