CC ?= arm-linux-musleabihf-gcc
CFLAGS ?= -static -no-pie -O2 -s -Wall -Wextra
LDFLAGS ?= -static -no-pie
BIN := ../bin

all: $(BIN)/keymon $(BIN)/modmenu

$(BIN)/keymon: keymon.c
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

$(BIN)/modmenu: modmenu.c font8x12.h
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(BIN)/keymon $(BIN)/modmenu

.PHONY: all clean
