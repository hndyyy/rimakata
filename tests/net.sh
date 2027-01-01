#!/bin/bash
# net.sh <program> [banyak|banyak2|terjemah|terjemah2|terjemah3|terjemah4]: runs test_net or test_update with a local server and pretend Wi-Fi tools. Those parts have a
# pretend wifi.sh as well, so they needn't wait for the others.
[ -n "$2" ] || exec 9> /tmp/rimakata-net.kunci; [ -n "$2" ] || flock 9 # both use the real wifi.sh, and that has one folder for the whole computer: one after the other
program=$1; R=$(mktemp -d /tmp/rimakata-net-XXXXXX); mkdir -p "$R/bin" "$R/musik"
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout "$R/ca.key" -out "$R/ca.pem" -days 30 -subj "/CN=Uji CA" 2>/dev/null
openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout "$R/s.key" -out "$R/s.csr" -subj "/CN=localhost" 2>/dev/null
openssl x509 -req -in "$R/s.csr" -CA "$R/ca.pem" -CAkey "$R/ca.key" -CAcreateserial -days 30 -extfile <(echo "subjectAltName=DNS:localhost") -out "$R/s.pem" 2>/dev/null
openssl ecparam -name prime256v1 -genkey -noout -out "$R/kunci.pem" 2>/dev/null; openssl ec -in "$R/kunci.pem" -pubout -out "$R/kunci.pub" 2>/dev/null # for signing releases
export R
tool() { printf '#!/bin/bash\n%s\n' "$2" > "$R/bin/$1"; chmod +x "$R/bin/$1"; }
tool rfkill 'exit 0'
tool pidof 'exit 1'
tool wpa_supplicant 'while [ $# -gt 0 ]; do case $1 in -c) echo "$2" > "$R/dari"; cp "$2" "$R/dipakai.conf";; -c*) cp "${1#-c}" "$R/dipakai.conf";; esac; shift; done; [ "$$" ] && touch "$R/radio"; trap "rm -f $R/radio; exit 0" TERM; while :; do sleep 0.05; done'
tool wpa_cli 'while [ "${1#-}" != "$1" ]; do shift 2; done
case $1 in ping) [ -f "$R/radio" ] && echo PONG;; scan) echo OK;; reconnect) echo -n u >> "$R/ups"; echo OK;; reconfigure) echo OK;;
status) [ -f "$R/salah" ] && echo wpa_state=SCANNING || echo wpa_state=COMPLETED;;
scan_results) printf "bssid / frequency / signal level / flags / ssid\n00:11:22:33:44:01\t2412\t-70\t[WPA2-PSK-CCMP][ESS]\tRumah\n00:11:22:33:44:02\t2412\t-40\t[WPA2-PSK-CCMP][ESS]\tRumah\n00:11:22:33:44:03\t2412\t-50\t[ESS]\tCaf\\\\xc3\\\\xa9\n00:11:22:33:44:04\t2412\t-60\t[WPA2-PSK-CCMP][ESS]\t\\\\x00\\\\x00\n00:11:22:33:44:05\t5180\t-65\t[WPA2-PSK+SAE-CCMP][ESS]\tA\\\\\\\\B\n00:11:22:33:44:06\t5180\t-80\t[WPA2-EAP-CCMP][ESS]\tKantor\nrusak\n\n";; esac'
tool udhcpc '[ ! -f "$R/tanpa-alamat" ] && touch "$R/ip"'
tool ifconfig 'if [ $# = 1 ]; then [ -f "$R/ip" ] && [ -f "$R/radio" ] && echo "          inet addr:10.0.0.7  Bcast:10.0.0.255"; elif [ "$2" = down ]; then rm -f "$R/ip"; fi; exit 0'
# Quick sleeps: the script waits whole seconds for real hardware.
tool sleep '/bin/sleep 0.05'
[ -n "$2" ] && echo "case \$1 in up) touch '$R/radio'; echo -n u >> '$R/ups'; /bin/sleep \$(cat '$R/lama' 2>/dev/null || echo 0.2); [ ! -f '$R/salah' ];; down) rm -f '$R/radio';; esac" > "$R/wifi.sh"
[ -n "$2" ] || rm -rf /tmp/rimakata-wifi/pid /tmp/rimakata-wifi/ctrl # not the folder: the parts for the screens write to it at the same time
python3 -I "$(dirname "$0")/server.py" "$R/s.pem" "$R/s.key" "$R/port" & server=$!
for i in $(seq 100); do [ -s "$R/port" ] && break; /bin/sleep 0.05; done
PATH="$R/bin:$PATH" timeout ${BATAS:-100} $program "$R" "$(cat "$R/port")" "$R/ca.pem" $2; code=$?
[ $code = 124 ] && { echo "GAGAL: belum selesai setelah ${BATAS:-100} detik"; pkill -f "$R/bin/wpa_supplicant"; } # cut off in the middle, so of course it is still there
kill $server; pgrep -f "$R/bin/wpa_supplicant" >/dev/null && { echo "GAGAL: wpa_supplicant tertinggal"; pkill -f "$R/bin/wpa_supplicant"; code=1; }
rm -rf "$R"; exit $code
