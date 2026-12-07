CC ?= arm-linux-musleabihf-gcc
CFLAGS ?= -static -no-pie -O2 -s -Wall -Wextra
LDFLAGS ?= -static -no-pie
BIN := ../bin

all: $(BIN)/iqprobe

$(BIN)/iqprobe: iqprobe.c
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(BIN)/iqprobe

.PHONY: all clean
