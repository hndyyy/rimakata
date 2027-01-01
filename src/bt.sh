#!/bin/sh
# Bluetooth for Rimakata: bt.sh on [file]|off|list|scan|connect|disconnect [address]
# Starts the firmware's own programs, the way FiiO's SDK guide describes, and stops only what it started.
dir=/tmp/rimakata-bt
patch=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
bluez=/usr/project/bluetoothd
rfkills=/sys/class/rfkill
# Seconds: for the service, for the loader in the quick way, and in the usual one.
patience=15
quick=8
usual=25
PATH=$PATH:/sbin:/usr/sbin:/bin:/usr/bin
[ -n "$RIMAKATA_BT_TEST" ] && . "$RIMAKATA_BT_TEST"
export LC_ALL=C
address=$2
way=

nap() { sleep 0.2 2>/dev/null || sleep 1; }
mine() { [ -s "$dir/$1" ] && kill -0 "$(cat "$dir/$1")" 2>/dev/null; }
keep() { echo $! > "$dir/$1"; }
end() {
    mine "$1" && kill "$(cat "$dir/$1")" 2>/dev/null
    n=0
    while mine "$1" && [ $n -lt 20 ]; do n=$((n + 1)); nap; done
    mine "$1" && kill -9 "$(cat "$dir/$1")" 2>/dev/null
}
# Only the files made here, by name; the folder goes only when nothing else is in it.
tidy() {
    [ -d /tmp/rimakata-bt ] || return 0
    rm -f /tmp/rimakata-bt/input /tmp/rimakata-bt/paired /tmp/rimakata-bt/devices /tmp/rimakata-bt/level /tmp/rimakata-bt/answer
    rm -f /tmp/rimakata-bt/patchram /tmp/rimakata-bt/bluetoothd /tmp/rimakata-bt/bluealsa
    rmdir /tmp/rimakata-bt 2>/dev/null
}
# bluetoothctl leaves when its input ends, so it gets one that never does.
ctl() { bluetoothctl "$@" 0<>"$dir/input" 2>&1; }
# With --timeout, bluetoothctl always stays for all of that time. Without it, it leaves as soon as it has its answer.
# ask <seconds> <words>: ends one that gets none. limited <seconds> <command>: the same for any program.
running() { read -r _ _ life _ 2>/dev/null < "/proc/$1/stat" && [ "$life" != Z ]; }
ask() { t=$1; shift; limited "$t" bluetoothctl "$@"; return 0; }
limited() {
    most=$(($1 * 5)); shift
    "$@" 0<>"$dir/input" > "$dir/answer" 2>&1 &
    asked=$!
    m=0
    while running $asked && [ $m -lt $most ]; do m=$((m + 1)); nap; done
    running $asked && kill $asked 2>/dev/null
    wait $asked 2>/dev/null
    code=$?
    cat "$dir/answer"
    return $code
}
# The way for the sound to the headphones. Being connected isn't enough: without it they stay silent.
stream() {
    n=0
    while [ $n -lt $(($1 * 5)) ]; do
        p=$(bluealsa-cli list-pcms 2>/dev/null | grep -i "/dev_$(echo "$address" | tr : _)/a2dpsrc/sink" | head -n 1)
        [ -n "$p" ] && { echo "$p"; return 0; }
        n=$((n + 1)); nap
    done
    return 1
}
# BlueALSA has a volume of its own for each device and remembers it. It is put up for this visit and put back afterwards.
raise() {
    level=$(bluealsa-cli volume "$1" 2>/dev/null | tr -cs '0-9' ' ')
    set -- "$1" $level
    [ $# -ge 2 ] || return 0
    grep -q "^$1 " "$dir/level" 2>/dev/null || echo "$*" > "$dir/level"
    bluealsa-cli volume "$1" 96 >/dev/null 2>&1
    bluealsa-cli mute "$1" n >/dev/null 2>&1
    shift
    echo "volume was $*"
}
put_back() {
    [ -s "$dir/level" ] || return 0
    bluealsa-cli volume $(cat "$dir/level") >/dev/null 2>&1
    rm -f "$dir/level"
}
has() { ask 3 info "$address" | grep -q "$1: yes"; }
# When the quick way (see on) or anything after it goes wrong, the next time it is the usual one: that is known to work. It
# doesn't matter when this can't be written.
remember() { echo usual > "$slow"; } 2>/dev/null
fail() { [ "$way" != ", quick" ] || remember; echo "$*$way"; exit 1; }

power() {
    for r in "$rfkills"/rfkill*; do
        [ "$(cat "$r/type" 2>/dev/null)" = bluetooth ] || continue
        case "$(cat "$r/name")" in hci[0-9]*) continue ;; esac
        echo "$1" > "$r/state" && return 0
    done
    return 1
}

# load <seconds> [option]: a fresh chip gets its firmware. False when it doesn't answer in that time. The kernel alone would
# wait ten seconds for each answer.
load() {
    end patchram
    power 0 || fail "no power switch"
    sleep 1
    power 1
    sleep 1
    brcm_patchram_plus --enable_hci --no2bytes --tosleep 200000 $2 --baudrate 3000000 --patchram "$patch" /dev/ttyS0 </dev/null >/dev/null 2>&1 &
    keep patchram
    left=$1
    last=$(($(clock) + left))
    until limited $left hciconfig hci0 up >/dev/null; do
        left=$((last - $(clock)))
        mine patchram && [ $left -gt 0 ] || return 1
    done
}

# How long each step took, for the trace.
clock() { read -r t _ < /proc/uptime; echo "${t%.*}"; }
on() {
    slow=$1
    t0=$(clock)
    mine bluealsa && mine bluetoothd && return 0
    pidof bluetoothd bluealsa brcm_patchram_plus hciattach >/dev/null 2>&1 && fail busy
    [ -r "$patch" ] || fail "no firmware file"
    tidy
    mkdir -m 700 "$dir" && mkfifo "$dir/input" || fail "no folder"
    # Sending the firmware takes most of the time, as the loader does it slowly. Some versions can do it at full speed. When
    # nothing comes of that, it is the usual way, and the file remembers it at once: whoever gives up now doesn't wait for
    # nothing again.
    if [ -n "$slow" ] && [ ! -e "$slow" ] && limited 2 brcm_patchram_plus --help | grep -q use_baudrate_for_download; then
        if load $quick --use_baudrate_for_download; then
            way=", quick"
        else
            way=", the quick way failed"
            remember
        fi
    fi
    [ "$way" = ", quick" ] || load $usual || fail "no controller"
    t1=$(clock)
    "$bluez" -n --noplugin=sap --plugin=a2dp,avrcp --mode=source </dev/null >/dev/null 2>&1 &
    keep bluetoothd
    until ask 3 show | grep -q '^Controller '; do
        mine bluetoothd || fail "service ended"
        [ $(($(clock) - t1)) -lt $patience ] || fail "no adapter"
        nap
    done
    t2=$(clock)
    # First BlueALSA, then the radio: headphones that connect by themselves at once would find no way for the sound.
    # Headphones need about two seconds to take up a stream again. Where BlueALSA can, it holds the stream for a while
    # after a pause or a jump.
    hold=$(bluealsa --help 2>&1 </dev/null | sed -n 's/.*\(--\(a2dp-\)\{0,1\}keep-alive\)=.*/\1/p' | head -n 1)
    bluealsa -S --device=hci0 --profile=a2dp-source --codec=sbc --initial-volume=48 ${hold:+$hold=20} </dev/null >/dev/null 2>&1 &
    keep bluealsa
    n=0
    until [ $n -ge 25 ] || bluealsa-cli list-pcms >/dev/null 2>&1; do
        mine bluealsa || fail "sound service ended"
        n=$((n + 1)); nap
    done
    ask 3 power on >/dev/null
    echo "${hold:+holds the stream, }loader $((t1 - t0)) s$way, service $((t2 - t1)) s, sound $(($(clock) - t2)) s"
    return 0
}

off() {
    [ -d "$dir" ] || return 0
    put_back
    end bluealsa
    end bluetoothd
    hciconfig hci0 down >/dev/null 2>&1
    end patchram
    power 0
    tidy
}

# Rows of "address, tab, paired or -, tab, name"; paired ones first.
list() {
    ask 3 paired-devices > "$dir/paired"
    known=$(sed -n 's/^Device \([^ ]*\).*/\1/p' "$dir/paired" | tr '\n' ' ')
    cat "$dir/paired" "$1" | awk -v known="$known" '
        $1 == "Device" && !seen[$2]++ {
            address = $2
            sub(/^Device [^ ]+ ?/, "")
            gsub(/[[:cntrl:]]/, " ")
            print address "\t" (index(known, address " ") ? "paired" : "-") "\t" $0
        }' | head -n 24
}

connect() {
    if ! has Connected; then
        # A known device connects directly; only a new one is paired first.
        if ! has Paired; then
            ask 25 --agent NoInputNoOutput pair "$address" >/dev/null
            has Paired || fail "not paired"
            ask 3 trust "$address" >/dev/null
        fi
        ask 15 connect "$address" >/dev/null
        has Connected || fail "not connected"
    fi
    command -v bluealsa-cli >/dev/null || { echo "stream not checked"; return 0; }
    if ! p=$(stream 5); then
        ask 5 disconnect "$address" >/dev/null
        sleep 1
        ask 15 connect "$address" >/dev/null
        p=$(stream 8) || fail "connected, but no way for the sound"
        echo "second try"
    fi
    raise "$p"
    echo "stream ready"
}

case $1 in
on) on "$2" ;;
off) off ;;
list) list /dev/null ;;
scan)
    ctl --timeout 9 scan on >/dev/null
    ask 3 devices > "$dir/devices"
    list "$dir/devices"
    ;;
connect) connect ;;
disconnect) put_back; ask 5 disconnect "$address" >/dev/null ;;
codec)
    # What the headphones and the radio agreed on. BlueZ tells it for the transport; BlueALSA knows it too, and is asked when
    # BlueZ says nothing.
    said=$(ask 3 info "$address")
    echo "$said" | sed -n 's/^[[:space:]]*Codec:[[:space:]]*//p' | head -n 1 | tr -d '\r'
    if ! echo "$said" | grep -q '^[[:space:]]*Codec:'; then
        p=$(bluealsa-cli list-pcms 2>/dev/null | grep -i "/dev_$(echo "$address" | tr : _)/a2dpsrc/sink" | head -n 1)
        [ -n "$p" ] && bluealsa-cli codec "$p" 2>/dev/null | head -n 1 | tr -d '\r'
    fi
    ;;
*) exit 64 ;;
esac
