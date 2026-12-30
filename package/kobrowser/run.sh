#!/bin/sh
# KOBrowser for Kindle and Kobo: Chromium's content_shell drawing straight
# into the framebuffer (--ozone-platform=fbdev).
#
#   run.sh run [url]     start the browser and wait until it exits
#                        (KO_PID=<pid>: freeze that process meanwhile, used by
#                        the KOReader plugin once KOReader has let go of input)
#   run.sh launch [url]  same, but first take the screen from the system UI
#                        (Nickel on Kobo, the framework on Kindle; both are
#                        paused, not restarted) and give it back afterwards:
#                        used by NickelMenu, KUAL and the Kindle launcher
#   run.sh stop          ask a running browser to exit
#   run.sh status
#
# Touch quirks: FBDEV_TOUCH_SWAP_XY / FBDEV_TOUCH_MIRROR_X / FBDEV_TOUCH_MIRROR_Y
# (1 or 0; the KOReader plugin passes KOReader's own per-model values).
# Unset: auto (docs/DEVICES.md).
# Log: $TMP/kobrowser.log
set -u
DIR=$(cd "$(dirname "$0")" && pwd)
URL_DEFAULT=https://en.m.wikipedia.org/

if [ -e /etc/upstart ] && command -v lipc-get-prop >/dev/null 2>&1; then
    DEVICE=kindle TMP=/var/tmp
    KO_DIR=/mnt/us/koreader
    # /mnt/us (FUSE) can't lock files, which the profile's databases need;
    # /var/local is the internal ext4 partition.
    PROFILE_DEFAULT=/var/local/kobrowser
else
    DEVICE=kobo TMP=/tmp
    KO_DIR=/mnt/onboard/.adds/koreader
    PROFILE_DEFAULT=
fi
LOG=$TMP/kobrowser.log
NICKEL_HELPERS="sickel hindenburg fickel strickel fontickel adobehost foxitpdf iink fmon nanoclock.lua"
PIDFILE=$TMP/kobrowser.pid
UPDATE=$DIR/update   # prepared by the browser: app_updater.h
PROFILE=${KOBROWSER_PROFILE:-${PROFILE_DEFAULT:-$DIR/profile}}
# On Kobo /tmp is RAM and empty after a restart: big web apps would download
# and compile all their scripts again. The Kindle's profile partition is small.
CACHE=$TMP/kobrowser-cache
[ "$DEVICE" = kobo ] && CACHE=$PROFILE/cache

log() { echo "$(date +%T) run.sh: $*" >> "$LOG"; }

browser_pid() { [ -f "$PIDFILE" ] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null && cat "$PIDFILE"; }

fonts_conf() {
    # Reuse the aliases until the launcher or the set of font folders changes.
    dirs=
    for d in "$DIR/share/fonts" "$KO_DIR/fonts" /mnt/us/fonts /mnt/onboard/fonts \
             /usr/java/lib/fonts /usr/local/Trolltech/QtEmbedded-4.6.2-arm/lib/fonts; do
        [ -d "$d" ] && dirs="$dirs<dir>$d</dir>"
    done
    conf=$TMP/kobrowser.fonts.conf
    if [ "$conf" -nt "$0" ] && grep -Fxq "$dirs" "$conf"; then
        return
    fi
    {
        echo '<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "fonts.dtd"><fontconfig>'
        echo "$dirs"
        # Generic families -> KOReader's fonts (no system fontconfig rules here,
        # so "sans-serif" would otherwise pick any font, often a serif one).
        for fam in "sans-serif:Noto Sans:FreeSans:Nimbus Sans L" \
                   "sans:Noto Sans:FreeSans" "Arial:Noto Sans:FreeSans" \
                   "Helvetica:Noto Sans:FreeSans" "system-ui:Noto Sans:FreeSans" \
                   "serif:Noto Serif:FreeSerif" "Times New Roman:Noto Serif:FreeSerif" \
                   "monospace:Droid Sans Mono:Nimbus Mono L"; do
            echo "$fam" | awk -F: '{ printf "<alias binding=\"strong\"><family>%s</family><prefer>", $1;
                for (i = 2; i <= NF; i++) printf "<family>%s</family>", $i;
                print "<family>Noto Sans CJK SC</family></prefer></alias>" }'
        done
        # No family at all (the browser's toolbar, the keyboard): sans-serif.
        echo '<match target="pattern"><test qual="all" name="family" compare="not_eq"><string>sans-serif</string></test><test qual="all" name="family" compare="not_eq"><string>serif</string></test><test qual="all" name="family" compare="not_eq"><string>monospace</string></test><edit name="family" mode="append_last"><string>sans-serif</string></edit></match>'
        echo "<cachedir>$TMP/kobrowser.fccache</cachedir></fontconfig>"
    } > "$conf.tmp" && mv "$conf.tmp" "$conf"
}

# --- updates ---------------------------------------------------------------
replace() {  # <new> <installed>
    rm -rf "$2" && cp -r "$1" "$2"
}

# Installs the update the browser unpacked, while nothing uses the files.
# It copies, and keeps the unpacked release until every copy is on the drive:
# after an interruption (say, an empty battery) the next start does it all
# again. FAT has no journal, so moving the files could lose them.
# The launchers (NickelMenu, KUAL, documents/) stay as they are, since they may
# hold the user's own settings.
install_update() {
    new=$UPDATE/new
    [ "$DEVICE" = kobo ] && new=$new/.adds
    for f in "$new"/kobrowser/*; do
        [ "${f##*/}" = run.sh ] && continue
        replace "$f" "$DIR/${f##*/}" || return 1
    done
    if [ -d "$KO_DIR/plugins" ]; then
        plugin=plugins/kobrowser.koplugin
        replace "$new/koreader/$plugin" "$KO_DIR/$plugin" || return 1
    fi
    # Last, and only if it changed: without run.sh nothing can repeat this.
    if ! cmp -s "$new/kobrowser/run.sh" "$DIR/run.sh"; then
        cp "$new/kobrowser/run.sh" "$DIR/run.sh.new" && sync &&
            mv -f "$DIR/run.sh.new" "$DIR/run.sh" || return 1
    fi
    sync
    rm -f "$UPDATE/ready" "$TMP/kobrowser.fonts.conf" || return 1
    sync
    rm -rf "$UPDATE"
}

# --- system UI handover for `launch` (no KOReader involved) ---------------
take_screen() {
    : > "$TMP/kobrowser.state"
    if [ "$DEVICE" = kindle ]; then
        lipc-set-prop com.lab126.pillow disableEnablePillow disable 2>/dev/null && echo pillow >> "$TMP/kobrowser.state"
        killall -STOP awesome 2>/dev/null && echo awesome >> "$TMP/kobrowser.state"
    else
        # Freeze Nickel and its helpers (sickel is its watchdog) instead of
        # killing them: restarting Nickel takes ~10 s, waking it is instant.
        # The browser grabs the touchscreen, so frozen Nickel sees no taps;
        # Wi-Fi (wpa_supplicant, dhcpcd) keeps running. The screen is saved
        # and put back on exit, since Nickel won't redraw it by itself.
        if pidof nickel >/dev/null 2>&1; then
            cat /dev/fb0 > "$TMP/kobrowser.fb" 2>/dev/null
            for p in nickel $NICKEL_HELPERS; do
                for pid in $(pidof "$p"); do
                    kill -STOP "$pid" 2>/dev/null && echo "pid $pid" >> "$TMP/kobrowser.state"
                done
            done
            echo nickel >> "$TMP/kobrowser.state"
        fi
    fi
}

give_back_screen() {
    [ -f "$TMP/kobrowser.state" ] || return 0
    if [ "$DEVICE" = kindle ]; then
        grep -q awesome "$TMP/kobrowser.state" && killall -CONT awesome 2>/dev/null
        grep -q pillow "$TMP/kobrowser.state" && lipc-set-prop com.lab126.pillow disableEnablePillow enable 2>/dev/null
        DISPLAY=:0 xrefresh 2>/dev/null
    elif grep -q nickel "$TMP/kobrowser.state"; then
        if [ -s "$TMP/kobrowser.fb" ]; then
            cat "$TMP/kobrowser.fb" > /dev/fb0 2>/dev/null
            rm -f "$TMP/kobrowser.fb"
            [ -x "$KO_DIR/fbink" ] && "$KO_DIR/fbink" -q -f -s 2>/dev/null
        fi
        for pid in $(sed -n 's/^pid //p' "$TMP/kobrowser.state"); do
            kill -CONT "$pid" 2>/dev/null
        done
    fi
    rm -f "$TMP/kobrowser.state"
}

# --- the browser -------------------------------------------------------------
stop_interrupted_browser() {
    # Give Chromium time to flush its profile. A hung browser must not
    # keep the reader suspended indefinitely.
    kill "$bpid" 2>/dev/null || return
    for _ in 1 2 3 4 5; do
        kill -0 "$bpid" 2>/dev/null || return
        sleep 1
    done
    kill -KILL "$bpid" 2>/dev/null
}

restore_reader() {
    trap '' HUP INT TERM
    [ -n "$bpid" ] && stop_interrupted_browser
    [ -n "${KO_PID:-}" ] && kill -CONT "$KO_PID" 2>/dev/null
    [ "$mode" = launch ] && give_back_screen
    rm -f "$PIDFILE"
}

run_browser() {
    url=${1:-}
    # No URL: the home page from the browser's settings (menu > Browser settings).
    [ -n "$url" ] || url=$(cat "$PROFILE/kindle/home.txt" 2>/dev/null)
    [ -n "$url" ] || url=$URL_DEFAULT
    mkdir -p "$PROFILE" "$CACHE"
    fonts_conf
    # MemTotal excludes the kernel's reserved pages. Only auto-select on Kobo.
    if [ -z "${KOBROWSER_LOW_MEMORY:-}" ]; then
        KOBROWSER_LOW_MEMORY=0
        if [ "$DEVICE" = kobo ] && awk '
            /^MemTotal:/ { small = ($2 > 0 && $2 <= 524288) }
            END { exit !small }' /proc/meminfo; then
            KOBROWSER_LOW_MEMORY=1
        fi
    fi
    export KOBROWSER_LOW_MEMORY
    ram_cache=8388608
    if [ "$KOBROWSER_LOW_MEMORY" = 1 ]; then
        ram_cache=4194304
        export FBDEV_SETTLE_MS=${FBDEV_SETTLE_MS:-750}
    fi
    if [ "$DEVICE" = kobo ]; then
        export FBDEV_PAGE_KEYS=${FBDEV_PAGE_KEYS:-normal}
    fi
    KOBROWSER_DIR=$DIR KOBROWSER_DEVICE=$DEVICE KOBROWSER_VERSION=$(cat "$DIR/VERSION" 2>/dev/null)
    KOBROWSER_HOME_DEFAULT=$URL_DEFAULT   # for Go home in the menu
    export KOBROWSER_DIR KOBROWSER_DEVICE KOBROWSER_VERSION KOBROWSER_HOME_DEFAULT
    log "low_memory=$KOBROWSER_LOW_MEMORY"
    cache_bytes=33554432
    case $(stat -f -c %T "$CACHE" 2>/dev/null) in
        tmpfs|ramfs) cache_bytes=$ram_cache ;;
    esac
    debug_flags=
    if [ "${KOBROWSER_DEBUG:-0}" = 1 ]; then
        [ "$DEVICE" = kobo ] && ifconfig lo 127.0.0.1 up 2>/dev/null
        debug_flags="--remote-debugging-port=9222 --remote-debugging-address=127.0.0.1"
    fi

    FBINK=$KO_DIR/fbink
    export FONTCONFIG_FILE=$TMP/kobrowser.fonts.conf FBDEV_GRAB_TOUCH=${FBDEV_GRAB_TOUCH-1}
    export FBDEV_EINK_LIB=${FBDEV_EINK_LIB:-$DIR/lib/libeink-$DEVICE.so}
    [ -x "$FBINK" ] && export FBDEV_REFRESH="$FBINK -q -s"   # fallback only
    [ -x "$FBINK" ] && "$FBINK" -q -c -f 2>/dev/null           # start from a clean screen
    # No system locale: the Kindle sets LC_ALL=en_US.utf8, whose locale data
    # doesn't suit our bundled glibc (pattern matching breaks, e.g. finding
    # the touchscreen). Chromium has its own language settings.
    unset LD_PRELOAD LD_LIBRARY_PATH DISPLAY LANG LC_ALL LANGUAGE LOCPATH

    # Raster tiles as wide as the page need fewer passes over its contents
    # than the default 256x256 (bench/README.md).
    W=1264
    if [ -r /sys/class/graphics/fb0/virtual_size ]; then
        IFS=, read -r W _ < /sys/class/graphics/fb0/virtual_size
    fi
    SCALE=${KOBROWSER_SCALE:-2}
    # TurboFan added work on our script-heavy benchmarks (bench/README.md).
    # BackgroundResourceFetch doesn't find the saved compiled code of module
    # scripts, so web apps would be compiled again at every start.
    # Chromium applies its field trial test configuration to unbranded builds.
    # One of those trials keeps all memory a page frees until the running task
    # ends: hundreds of MB while a big web app starts.

    [ "$interrupted" = 0 ] || exit 143
    log "starting on $DEVICE: $url"
    # KOBROWSER_PRELOAD: a debugging library loaded first (ld.so --preload).
    "$DIR/lib/ld-linux-armhf.so.3" --library-path "$DIR/lib" ${KOBROWSER_PRELOAD:+--preload "$KOBROWSER_PRELOAD"} "$DIR/bin/content_shell" \
        --browser-subprocess-path="$DIR/bin/content_shell.sh" \
        --no-zygote --no-sandbox --ozone-platform=fbdev \
        --user-data-dir="$PROFILE" --disk-cache-dir="$CACHE" --disk-cache-size="$cache_bytes" \
        --disable-dev-shm-usage \
        $debug_flags \
        --disable-blink-features=CaretBlinking --js-flags=--no-turbofan \
        --disable-gpu --in-process-gpu --disable-gpu-compositing --disable-software-rasterizer \
        --enable-low-end-device-mode --disable-site-isolation-trials --renderer-process-limit=1 \
        --force-device-scale-factor="$SCALE" \
        --default-tile-width="$W" --default-tile-height=512 \
        --disable-field-trial-config \
        --disable-background-networking --disable-component-update --mute-audio \
        --disable-features=BackForwardCache,BackgroundResourceFetch --enable-features=NetworkServiceInProcess2 --disable-smooth-scrolling \
        --enable-logging=stderr ${KOBROWSER_FLAGS:-} "$url" >> "$LOG" 2>&1 < /dev/null &
    bpid=$!
    trap 'exit 143' HUP INT TERM
    [ "$interrupted" = 0 ] || exit 143
    echo "$bpid" > "$PIDFILE"

    # Freeze the caller (KOReader) while the browser owns the screen.
    if [ -n "${KO_PID:-}" ]; then
        sleep 2
        kill -0 "$bpid" 2>/dev/null && kill -STOP "$KO_PID" 2>/dev/null && log "froze $KO_PID"
    fi

    wait "$bpid"
    rc=$?
    bpid=
    log "browser exited ($rc)"
    return 0
}

case "${1:-}" in
    run|launch)
        # A second launch must not overwrite the original screen or PID list.
        # (After an update this script runs again, as the same process.)
        p=$(browser_pid)
        if [ -n "$p" ] && [ "$p" != $$ ]; then log "already running"; exit 1; fi
        echo $$ > "$PIDFILE"   # until the browser has a process of its own
        mode=$1
        shift
        bpid=
        interrupted=0
        trap restore_reader EXIT
        # Finish recording each suspended process before handling a signal.
        trap 'interrupted=1' HUP INT TERM
        : > "$LOG"
        if [ -e "$UPDATE/ready" ]; then
            log "installing an update"
            # Don't start a half-replaced browser: the next start tries again.
            install_update 2>> "$LOG" || { log "the update failed"; exit 1; }
            [ "$interrupted" = 0 ] || exit 143
            exec sh "$DIR/run.sh" "$mode" "$@"
        fi
        rm -rf "$UPDATE"   # an unfinished download
        [ "$mode" = launch ] && take_screen
        run_browser "$@"
        if [ -e "$UPDATE/restart" ]; then
            # KOReader stays frozen: the new run.sh wakes it when it is done.
            rm -f "$UPDATE/restart"
            echo $$ > "$PIDFILE"
            [ "$mode" = launch ] && give_back_screen
            exec sh "$DIR/run.sh" "$mode" "$@"
        fi
        ;;
    stop)
        p=$(browser_pid) && kill "$p" && echo stopping || echo "not running" ;;
    status)
        browser_pid >/dev/null && echo running || echo "not running" ;;
    *)
        echo "usage: run.sh run [url] | launch [url] | stop | status"; exit 2 ;;
esac
