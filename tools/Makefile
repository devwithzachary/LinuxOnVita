CROSS_COMPILE ?= arm-linux-gnueabihf-
CC = $(CROSS_COMPILE)gcc
CFLAGS ?= -O2 -Wall -Wextra -std=gnu99 -static

TARGETS = fbkeyboard/fbkeyboard vita-input-mapper/vita-input-mapper vita-powerd/vita-powerd vita-installer/vita-installer vita-splash/vita-splash

.PHONY: all clean

all: $(TARGETS)

fbkeyboard/fbkeyboard: fbkeyboard/fbkeyboard.c
	$(CC) $(CFLAGS) -o $@ $<

vita-input-mapper/vita-input-mapper: vita-input-mapper/vita-input-mapper.c
	$(CC) $(CFLAGS) -o $@ $< -lm

vita-powerd/vita-powerd: vita-powerd/vita-powerd.c
	$(CC) $(CFLAGS) -o $@ $<

vita-installer/vita-installer: vita-installer/vita-installer.c ../app/md3_fonts.c ../app/md3_fonts.h ../design/md3_tokens.h
	$(CC) $(CFLAGS) -o $@ vita-installer/vita-installer.c ../app/md3_fonts.c -lm

vita-splash/vita-splash: vita-splash/vita-splash.c ../app/md3_fonts.c ../app/md3_fonts.h ../design/md3_tokens.h
	$(CC) $(CFLAGS) -o $@ vita-splash/vita-splash.c ../app/md3_fonts.c -lm

clean:
	rm -f $(TARGETS)
