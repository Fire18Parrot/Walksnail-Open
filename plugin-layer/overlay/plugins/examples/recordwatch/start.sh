#!/bin/sh
# Watch the SD/record mount for new media and low free space.
#
# PLUGIN_SD          mount to watch (default /record)
# PLUGIN_INTERVAL    poll seconds (default 10)
# PLUGIN_MIN_FREE_KB warn below this free space (default 200000 = ~200 MB)

SD=${PLUGIN_SD:-/record}
INTERVAL=${PLUGIN_INTERVAL:-10}
case "$INTERVAL" in ''|*[!0-9]*) INTERVAL=10 ;; esac
MIN=${PLUGIN_MIN_FREE_KB:-200000}
case "$MIN" in ''|*[!0-9]*) MIN=200000 ;; esac
DATA=${PLUGIN_DATA:-/tmp}
mkdir -p "$DATA" 2>/dev/null
SEEN=$DATA/seen
: > "$SEEN" 2>/dev/null

list_media() {
    find "$SD" -type f 2>/dev/null | while IFS= read -r f; do
        case "$f" in
            *.mp4|*.MP4|*.mov|*.MOV|*.mkv|*.MKV|*.avi|*.AVI|*.jpg|*.JPG|*.jpeg|*.JPEG|*.png|*.PNG)
                printf '%s\n' "$f" ;;
        esac
    done | sort
}

echo "recordwatch started: sd=$SD interval=${INTERVAL}s min_free=${MIN}kB"
first=1
low=0
while :; do
    if [ -d "$SD" ]; then
        list_media > "$DATA/current"
        if [ "$first" = 1 ]; then
            echo "$(date '+%Y-%m-%d %H:%M:%S') watching $SD ($(wc -l < "$DATA/current") media files)"
            first=0
        fi
        while IFS= read -r f; do
            [ -n "$f" ] || continue
            if ! grep -qxF "$f" "$SEEN"; then
                echo "$(date '+%Y-%m-%d %H:%M:%S') new $f ($(stat -c%s "$f" 2>/dev/null) bytes)"
            fi
        done < "$DATA/current"
        cp -f "$DATA/current" "$SEEN" 2>/dev/null

        free=$(df -k "$SD" 2>/dev/null | awk 'NR==2{print $4}')
        case "$free" in
            ''|*[!0-9]*) : ;;
            *)
                if [ "$free" -lt "$MIN" ] && [ "$low" = 0 ]; then
                    echo "$(date '+%Y-%m-%d %H:%M:%S') warning: ${free}kB free on $SD (below ${MIN}kB)"
                    low=1
                elif [ "$free" -ge "$MIN" ] && [ "$low" = 1 ]; then
                    echo "$(date '+%Y-%m-%d %H:%M:%S') free space recovered: ${free}kB on $SD"
                    low=0
                fi
                ;;
        esac
    else
        if [ "$first" = 1 ]; then
            echo "$(date '+%Y-%m-%d %H:%M:%S') waiting for $SD"
            first=0
        fi
    fi
    sleep "$INTERVAL"
done
