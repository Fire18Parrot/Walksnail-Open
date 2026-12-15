#!/bin/sh
# uart-logger.sh -- keep capturing the goggles' UART console forever.
# The plain `cat` used to die silently on reboots; loop instead.
LOG=${UART_LOG:-uart-$(date +%Y%m%d-%H%M%S).log}
while :; do
    cat /dev/ttyUSB0 >> "$LOG" 2>/dev/null
    sleep 1
done
