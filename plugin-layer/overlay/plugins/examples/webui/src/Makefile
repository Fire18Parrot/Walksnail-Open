CC ?= arm-linux-musleabihf-gcc
all: ../bin/webui
../bin/webui: webui.c
	@mkdir -p ../bin
	$(CC) -static -no-pie -O2 -s -o $@ $<
clean:
	rm -f ../bin/webui
.PHONY: all clean
