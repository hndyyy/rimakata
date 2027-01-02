#!/bin/sh
# Wi-Fi for Rimakata: wifi.sh scan|up|down <config>
# Uses only its own wpa_supplicant and udhcpc, and leaves those of other programs alone.
# <config>.dekat, when it is there, has only the network that was joined last or picked by hand, with the channel it was on. "up" tries that one first.
# What "up" says goes into the trace, so it names no network.
dir=/tmp/rimakata-wifi
conf=$2
dev=wlan0
PATH=$PATH:/sbin:/usr/sbin:/bin:/usr/bin

cli() { wpa_cli -p "$dir/ctrl" -i "$dev" "$@" 2>/dev/null; }
mine() { [ -s "$dir/pid" ] && kill -0 "$(cat "$dir/pid")" 2>/dev/null; }
state() { cli status | sed -n 's/^wpa_state=//p'; }
why() { echo $(cli scan_results | sed 1d | wc -l) $(state); }
address() { ifconfig "$dev" 2>/dev/null | sed -n 's/.*inet \(addr:\)\{0,1\}\([0-9.]*\).*/\2/p'; }
# A short wait. n counts them in fifths of a second, also where sleep only knows whole ones.
nap() { if sleep 0.2 2>/dev/null || usleep 200000 2>/dev/null; then n=$((n + 1)); else sleep 1; n=$((n + 5)); fi; }
# Hundredths of a second since the Disc was switched on.
clock() { read -r t _ < /proc/uptime; echo "${t%.*}${t#*.}"; }

launch() {
    # It is switched off again, also when this is called off before there is a pid. One from an earlier time may be anybody's by now.
    rm -f "$dir/pid"
    touch "$dir/radio"
    ifconfig "$dev" up >&2 || { echo radio; exit 1; }
    wpa_supplicant -i "$dev" -c "$conf" </dev/null >/dev/null 2>&1 &
    echo $! > "$dir/pid"
    n=0
    while [ $n -lt 50 ]; do
        cli ping | grep -q PONG && return 0
        mine || return 1
        nap
    done
    stop
    echo silent
    exit 1
}

# start [near]: fresh is set when it wasn't on yet, and near is 1 when it only looks for the last network.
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
    fresh=1
    if [ "$1" = near ] && nearby; then
        launch && return 0
        everywhere
    fi
    launch && return 0
    stop
    echo ended
    exit 1
}

# The file for the last network takes the place of the whole one, and that one takes its place again. near ends up as 2 when the first was for nothing.
nearby() { [ -s "$conf.dekat" ] && mv "$conf" "$conf.semua" && mv "$conf.dekat" "$conf" && near=1; }
everywhere() { near=2; mv "$conf.semua" "$conf"; }
# It reads the file again and begins anew.
again() { cli reconfigure >/dev/null; cli reconnect >/dev/null; }

stop() {
    if [ -s "$dir/pid" ]; then
        interface=$dev /usr/share/udhcpc/default.script deconfig >/dev/null 2>&1
        kill "$(cat "$dir/pid")" 2>/dev/null
        # Wait until it is really gone, or it could switch off the radio under the next start.
        n=0
        while mine && [ $n -lt 15 ]; do nap; done
        mine && kill -9 "$(cat "$dir/pid")" 2>/dev/null
        rm -f "$dir/pid"
        ifconfig "$dev" down 2>/dev/null
    elif [ -e "$dir/radio" ]; then
        # What was started without a pid ends along with the script. One that stays is somebody else's.
        n=0
        while pidof wpa_supplicant >/dev/null 2>&1 && [ $n -lt 15 ]; do nap; done
        pidof wpa_supplicant >/dev/null 2>&1 || ifconfig "$dev" down 2>/dev/null
    fi
    rm -f "$dir/radio"
}

# joined <fifths of a second at most>. Where only the last network is looked for, it may take twice as long once that one is letting us in.
# By itself it looks again only after five seconds, too late for a network that was just missed.
joined() {
    n=0
    while s=$(state); [ "$s" != COMPLETED ]; do
        most=$1
        case $near-$n-$s in
        1-*-[A4G]*) most=$(($1 * 2)) ;;
        1-5-*|1-10-*) cli reassociate >/dev/null ;;
        esac
        [ $n -ge $most ] && return 1
        nap
    done
}
# It asks four times for an address, and three times for the one it was offered, each time for two seconds.
lease() { udhcpc -i "$dev" -f -n -q -t 4 -T 2 >&2 </dev/null && [ -n "$(address)" ]; }
signal() { cli signal_poll | sed -n 's/^RSSI=\(-[0-9]\{1,3\}\)$/\1/p'; }
# Hardly heard. Another router of the same name may be nearer by now.
faint() { s=$(signal); [ "${s:-0}" -lt -75 ]; }

case $1 in
scan)
    start
    cli scan >/dev/null
    sleep 4
    cli scan_results | sed 1d
    ;;
up)
    fresh= near=0 t0=$(clock)
    start near
    [ -n "$(address)" ] && [ "$(state)" = COMPLETED ] && exit 0
    t1=$(clock)
    if [ -z "$fresh" ] && nearby; then again; fi   # it is on already, for the list of networks
    if [ $near = 1 ]; then
        joined 15 && t2=$(clock) && ! faint && lease || { everywhere; fresh=; }
    fi
    if [ $near != 1 ]; then
        # Just started, it is looking already, and asking again would only make it begin anew.
        [ -n "$fresh" ] || again
        joined 100 || { why; exit 2; }
        t2=$(clock)
        lease || { echo address; exit 2; }
    fi
    echo "near=$near"
    cli status | sed -n '/^freq=[0-9]*$/p'
    # Its row in the list, and so its place in the file. The number alone doesn't tell that: some count on when they read the file again.
    id=$(cli status | sed -n 's/^id=\([0-9]*\)$/\1/p')
    echo "row=$(cli list_networks | sed 1d | sed -n "/^${id:-none}[^0-9]/=")"
    echo "signal=$(signal)"
    echo "steps=$((t1 - t0)) $((t2 - t1)) $(($(clock) - t2))"
    ;;
down) stop ;;
*) exit 64 ;;
esac
