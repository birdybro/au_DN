CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -Wpedantic -std=c11
LDFLAGS ?=

SRC := src/audezectl.c src/race.c src/transport.c
HDR := src/race.h src/transport.h
BIN := audezectl

$(BIN): $(SRC) $(HDR)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDFLAGS)

clean:
	rm -f $(BIN)

install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)
	install -Dm644 udev/70-audeze-maxwell.rules \
		$(DESTDIR)/etc/udev/rules.d/70-audeze-maxwell.rules

.PHONY: clean install
