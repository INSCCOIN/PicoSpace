SRC := $(wildcard ../../src/*.c) main.c
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -std=c11 -D_DEFAULT_SOURCE
SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS := $(shell sdl2-config --libs)

picospace: $(SRC) $(wildcard ../../src/*.h) icon.h
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(SRC) $(SDL_LIBS) -lm

clean:
	rm -f picospace PicoSpace.exe icon.o

# Windows .exe, cross-compiled with MinGW-w64 and SDL2 linked in statically:
#   make windows SDL2_MINGW=/path/to/SDL2-2.30.x/x86_64-w64-mingw32
SDL2_MINGW ?= sdl2-mingw
WINCC ?= x86_64-w64-mingw32-gcc
windows: PicoSpace.exe
WINDRES ?= x86_64-w64-mingw32-windres
icon.o: icon.rc icon.ico
	$(WINDRES) icon.rc -O coff -o $@
PicoSpace.exe: $(SRC) $(wildcard ../../src/*.h) icon.h icon.o
	$(WINCC) -O2 -std=c11 -Wall -Wno-unused-parameter -I$(SDL2_MINGW)/include/SDL2 -Dmain=SDL_main \
	  -o $@ $(SRC) icon.o -L$(SDL2_MINGW)/lib -Wl,-Bstatic -lmingw32 -lSDL2main -lSDL2 -Wl,-Bdynamic \
	  -lsetupapi -lwinmm -limm32 -lversion -lole32 -loleaut32 -lgdi32 -luser32 -lshell32 -lcfgmgr32 -luuid \
	  -mwindows -static-libgcc -lm
