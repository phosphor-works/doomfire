# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# doomfire: one C file, POSIX only. Works with GNU make and BSD make.

CC ?= cc
CFLAGS ?= -O2
WARNINGS = -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
	-Wstrict-prototypes -Wmissing-prototypes -Wcast-qual -Wvla
STD = -std=c17 -D_POSIX_C_SOURCE=200809L
PREFIX ?= /usr/local

all: doomfire

doomfire: doomfire.c
	$(CC) $(STD) $(WARNINGS) $(CFLAGS) $(CPPFLAGS) $(LDFLAGS) -o doomfire doomfire.c -lm

# A build with AddressSanitizer and UndefinedBehaviorSanitizer.
doomfire-san: doomfire.c
	$(CC) $(STD) $(WARNINGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
		-o doomfire-san doomfire.c -lm

install: doomfire
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 doomfire $(DESTDIR)$(PREFIX)/bin/doomfire

clean:
	rm -f doomfire doomfire-san

.PHONY: all install clean
