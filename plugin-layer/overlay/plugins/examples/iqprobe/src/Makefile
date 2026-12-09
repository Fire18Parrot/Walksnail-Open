ifeq ($(origin CC),default)
CC := arm-linux-musleabihf-gcc
endif
CFLAGS ?= -static -no-pie -O2 -s -Wall -Wextra
LDFLAGS ?= -static -no-pie
BIN := ../bin

all: $(BIN)/iqprobe $(BIN)/iqflip $(BIN)/iqgrab

$(BIN)/iqprobe: iqprobe.c
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

$(BIN)/iqflip: iqflip.c
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

$(BIN)/iqgrab: iqgrab.c
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(BIN)/iqprobe $(BIN)/iqflip $(BIN)/iqgrab

.PHONY: all clean
