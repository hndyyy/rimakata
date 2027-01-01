#!/bin/bash
# ui.sh <program> <part> [seed] [folder for pictures]
here=$(cd "$(dirname "$0")" && pwd); R=$(mktemp -d /tmp/rimakata-ui-XXXXXX); mkdir -p "$R/app" "$R/data" "$R/shots"
if [ -n "$MUSIK" ]; then ln -s "$MUSIK" "$R/musik"; else python3 -I "$here/make_music.py" "$R/musik"; fi
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout "$R/k.pem" -out "$R/c.pem" -days 30 -subj "/CN=localhost" -addext "subjectAltName=DNS:localhost" 2>/dev/null
openssl ecparam -name prime256v1 -genkey -noout -out "$R/kunci.pem" 2>/dev/null; openssl ec -in "$R/kunci.pem" -pubout -out "$R/kunci.pub" 2>/dev/null # for signing releases
python3 -I "$here/server.py" "$R/c.pem" "$R/k.pem" "$R/port" & server=$!
for i in $(seq 100); do [ -s "$R/port" ] && break; sleep 0.05; done
# A simple stand-in for wifi.sh; the real one is tested by net.sh.
cat > "$R/app/wifi.sh" <<W
case \$1 in scan) touch "$R/radio"; sleep 0.4; printf 'aa:aa:aa:aa:aa:01\t2412\t-40\t[WPA2-PSK-CCMP][ESS]\tRumah\naa:aa:aa:aa:aa:02\t2412\t-60\t[ESS]\tKafe Sudut\naa:aa:aa:aa:aa:03\t2412\t-85\t[WPA2-PSK-CCMP][ESS]\tKantor 5G\naa:aa:aa:aa:aa:04\t2412\t-70\t[WPA2-EAP-CCMP][ESS]\tKampus\n';;
up) touch "$R/radio"; sleep 0.4; [ ! -f "$R/salah" ];; down) rm -f "$R/radio";; esac
W
# And one for bt.sh, with one known pair of headphones and one new one; with "bt-dua" there is a second pair that is known. "bt-jalur" says where
# sound can go. As on the Disc, that way is gone at once when they are let go, and only later is the program done with it.
cat > "$R/app/bt.sh" <<W
case \$1 in on) echo "\$2" >> "$R/bt-hidup"; while [ -f "$R/bt-tahan" ]; do sleep 0.05; done; sleep 0.3; [ ! -f "$R/bt-rusak" ] && touch "$R/bt-nyala";; off) rm -f "$R/bt-nyala" "$R/bt-jalur";;
list|scan) [ \$1 = scan ] && sleep 0.5; while [ \$1 = scan ] && [ -f "$R/cari-tahan" ]; do sleep 0.05; done; printf 'AA:BB:CC:00:00:01\tpaired\tHeadphone Biru\nbukan alamat\t-\tx\n'; [ -f "$R/bt-dua" ] && printf 'AA:BB:CC:00:00:03\tpaired\tHeadphone Hitam\n'; [ \$1 = scan ] && printf 'AA:BB:CC:00:00:02\t-\tSpeaker Baru\n'; exit 0;;
connect) sleep 0.3; echo \$2 >> "$R/bt-sambung"; while [ -f "$R/sambung-tahan" ]; do sleep 0.05; done; [ \$2 != AA:BB:CC:00:00:02 ] && [ ! -f "$R/bt-jauh" ] && echo \$2 > "$R/bt-jalur";;
disconnect) rm -f "$R/bt-jalur"; echo \$2 >> "$R/bt-lepas"; sleep 0.3; while [ -f "$R/lepas-tahan" ]; do sleep 0.05; done; echo \$2 >> "$R/bt-lepas-usai";; esac
W
mkdir -p "$R/stok"; python3 -I "$here/make_stock.py" "$R/stok" "$R/musik"
export PATH="$here/alat:$PATH"; [ -x "$here/alat/sqlite3" ] || chmod +x "$here/alat/sqlite3"
timeout ${BATAS:-100} $1 $2 "$R" "$(cat "$R/port")" "$R/c.pem" $3; code=$?
[ $code = 124 ] && echo "GAGAL: belum selesai setelah ${BATAS:-100} detik"
kill $server; [ -n "$4" ] && mkdir -p "$4" && cp "$R"/shots/*.png "$4"/ 2>/dev/null
rm -rf "$R"; exit $code
