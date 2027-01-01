#!/bin/sh
# Wi-Fi for Rimakata: wifi.sh scan|up|down <config>
# Uses only its own wpa_supplicant and udhcpc, and leaves those of other programs alone.
dir=/tmp/rimakata-wifi
conf=$2
dev=wlan0
PATH=$PATH:/sbin:/usr/sbin:/bin:/usr/bin

cli() { wpa_cli -p "$dir/ctrl" -i "$dev" "$@" 2>/dev/null; }
mine() { [ -s "$dir/pid" ] && kill -0 "$(cat "$dir/pid")" 2>/dev/null; }
# What goes into the trace when it didn't work: a number and a word of wpa_supplicant's, no names.
why() { echo $(cli scan_results | sed 1d | wc -l) $(cli status | sed -n 's/^wpa_state=//p'); }
address() { ifconfig "$dev" 2>/dev/null | sed -n 's/.*inet \(addr:\)\{0,1\}\([0-9.]*\).*/\2/p'; }

start() {
    mine && cli ping | grep -q PONG && return 0
    if pidof wpa_supplicant >/dev/null 2>&1; then
        [ -n "$(address)" ] && exit 0   # someone else already has us online
        echo busy
        exit 3
    fi
    mkdir -p "$dir" && chmod 700 "$dir" || exit 1
    [ -f "$conf" ] || { umask 077; printf 'ctrl_interface=%s/ctrl\nupdate_config=0\n' "$dir" > "$conf"; }
    rfkill unblock wifi >/dev/null 2>&1
    ifconfig "$dev" up >&2 || exit 1
    wpa_supplicant -i "$dev" -c "$conf" </dev/null >/dev/null 2>&1 &
    echo $! > "$dir/pid"
    n=0
    while [ $n -lt 10 ]; do
        cli ping | grep -q PONG && return 0
        mine || break
        n=$((n + 1)); sleep 1
    done
    stop
    exit 1
}

stop() {
    if [ -s "$dir/pid" ]; then
        interface=$dev /usr/share/udhcpc/default.script deconfig >/dev/null 2>&1
        kill "$(cat "$dir/pid")" 2>/dev/null
        # Wait until it is really gone, or it could switch off the radio under the next start.
        n=0
        while mine && [ $n -lt 3 ]; do n=$((n + 1)); sleep 1; done
        mine && kill -9 "$(cat "$dir/pid")" 2>/dev/null
        rm -f "$dir/pid"
        ifconfig "$dev" down 2>/dev/null
    fi
}

case $1 in
scan)
    start
    cli scan >/dev/null
    sleep 4
    cli scan_results | sed 1d
    ;;
up)
    start
    [ -n "$(address)" ] && cli status | grep -q '^wpa_state=COMPLETED' && exit 0
    cli reconfigure >/dev/null
    cli reconnect >/dev/null
    n=0
    until cli status | grep -q '^wpa_state=COMPLETED'; do
        n=$((n + 1)); [ $n -ge 20 ] && { why; exit 2; }
        sleep 1
    done
    udhcpc -i "$dev" -f -n -q -t 4 -T 2 >&2 </dev/null && [ -n "$(address)" ] || { echo address; exit 2; }
    ;;
down) stop ;;
*) exit 64 ;;
esac
