# Rimakata untuk Snowsky Disc. Jalankan di Linux atau WSL2; siapkan bahan dulu dengan tools/siapkan.sh.
#   make            biner untuk Disc
#   make package    folder dist/apps/rimakata yang siap disalin ke kartu TF
#   make test       semua pengujian di PC
DEPS ?= $(HOME)/rimakata-dev
SDK ?= $(DEPS)/sdk
MBEDTLS ?= $(DEPS)/mbedtls
BUILD ?= $(DEPS)/build/make
VERSION := 1.12.5
# Where newer versions are published: owner/repository on GitHub. A fork says here whose it is, so that checking for an update
# finds the fork's own releases and not those of Rimakata itself. It must be signed with the key that assets/pembaruan.pub is
# the other half of, or the app will refuse to install it.
FORK ?= devarify/rimakata
# Waktu rilis, dipasang tetap supaya kode yang sama selalu menghasilkan program yang sama. Naikkan bersama VERSION:
# date -u -d "2026-12-31 09:00" +%s
BUILD_TIME := 1798707600
# Kunci pribadi untuk menandatangani rilis. Tidak pernah masuk ke repositori; pasangannya assets/pembaruan.pub.
KEY ?= $(DEPS)/kunci-pembaruan.pem

T := $(SDK)/third_party
CROSS ?= $(SDK)/toolchain/bin/mips-linux-gnu-
# libisl yang dibutuhkan kompiler SDK, bila sistem tidak punya
export LD_LIBRARY_PATH := $(DEPS)/hostlibs/root/usr/lib/x86_64-linux-gnu:$(LD_LIBRARY_PATH)

NAMES := util guard eq bt remote lrc tags dsd decoder library store storage plays months folders clock player audio_out http roots wifi lyrics translate update news jpeg cover text power draw logo splash about roll queue search lists stock port cell usage report face zone rate autoeq backup scrobble stars theme ui
INCLUDES := -Isrc -Ithird_party -I$(MBEDTLS)/include -I$(SDK)/include -I$(T)/fiio_decoder/include \
    -I$(T)/tinyalsa/include/tinyalsa -I$(T)/lvgl/include -I$(T)/lvgl/include/lvgl/src -I$(T)/freetype/include/freetype2
# 64 bit: tanpa ini, map di kartu tertentu terbaca kosong dan file di atas 2 GB terlewat.
DEFINES := -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
    '-DMBEDTLS_CONFIG_FILE=<mbedtls_config.h>' '-DRK_VERSION="$(VERSION)"' -DRK_BUILD_TIME=$(BUILD_TIME) '-DRK_FORK="$(FORK)"'
WARN := -std=gnu11 -Wall -Wextra -Werror -Wno-format-truncation -MMD -MP

# ---- Disc ----
O := $(BUILD)/disc
DRIVER := -I$(T)/lv_drivers -I$(T)/lv_drivers/display -DMAKE_SCREEN_RESOLUTION=2 -DMAKE_FBIO_WAITFORVSYNC -DLV_MAKE_BY_MIPS
DISC_FLAGS := -O2 -g1 -pthread -ffunction-sections -fdata-sections $(INCLUDES) $(DEFINES)
DISC_OBJ := $(NAMES:%=$(O)/%.o) $(O)/main.o $(O)/cJSON.o $(O)/fonts_data.o $(O)/fbdev.o
TLS_SRC := $(wildcard $(MBEDTLS)/library/*.c)

.PHONY: all package zip test clean
all: $(O)/rimakata

# Tanpa build ID: nomor itu ikut berubah dengan nama folder tempat membangunnya.
$(O)/rimakata: $(DISC_OBJ) $(O)/libmbed.a
	$(CROSS)gcc -no-pie -Wl,--dynamic-linker=/lib/ld-linux-mipsn8.so.1 -Wl,--gc-sections -Wl,-rpath,'$$ORIGIN' -Wl,-z,now -Wl,--build-id=none \
	    $^ $(T)/lvgl/lib/liblvgl.a $(T)/freetype/lib/libfreetype.a $(SDK)/lib/libdisc_hw.so.1 $(T)/tinyalsa/lib/libtinyalsa.so \
	    -pthread -lm -ldl -o $@

$(O)/main.o: WARN += $(DRIVER)
$(O)/%.o: src/%.c Makefile | $(O)
	$(CROSS)gcc $(WARN) $(DISC_FLAGS) -c $< -o $@
# Semua bergantung pada Makefile juga: objek dari opsi lama membuat hasilnya beda dengan bangun dari awal.
$(O)/cJSON.o: third_party/cJSON.c Makefile | $(O)
	$(CROSS)gcc $(DISC_FLAGS) -c $< -o $@
$(O)/fonts_data.o: src/fonts_data.S $(wildcard assets/fonts/*.?tf) assets/pembaruan.pub assets/yang-baru.txt | $(O)
	$(CROSS)gcc -c $< -o $@
$(O)/fbdev.o: $(T)/lv_drivers/display/fbdev.c Makefile | $(O)
	$(CROSS)gcc $(DISC_FLAGS) $(DRIVER) -c $< -o $@
$(O)/tls/%.o: $(MBEDTLS)/library/%.c src/mbedtls_config.h Makefile | $(O)
	$(CROSS)gcc $(DISC_FLAGS) -c $< -o $@
$(O)/libmbed.a: $(TLS_SRC:$(MBEDTLS)/library/%.c=$(O)/tls/%.o)
	$(CROSS)ar rcs $@ $^
$(O):
	mkdir -p $@/tls

OUT := dist/apps/rimakata
package: $(O)/rimakata
	mkdir -p $(OUT)
	$(CROSS)strip -o $(OUT)/rimakata $(O)/rimakata
	cp $(SDK)/lib/libdisc_hw.so.1 assets/app.json assets/icon.png src/wifi.sh src/bt.sh LISENSI.txt $(OUT)/
	$(MAKE) zip
	python3 tools/buat_terbaru.py $(VERSION) $(KEY) assets/pembaruan.pub dist
# Isinya hanya folder apps, supaya pengguna tidak salah menyalin seluruh kode sumber.
zip:
	python3 tools/buat_zip.py

# ---- PC ----
H := $(BUILD)/pc
SAN ?= address,undefined
PC_FLAGS := -O1 -g -fno-omit-frame-pointer -fsanitize=$(SAN) -fno-sanitize-recover=undefined -pthread -Itests $(INCLUDES) $(DEFINES) -DRK_TEST
PC_OBJ := $(NAMES:%=$(H)/%.o) $(H)/fake_hw.o $(H)/fake_bus.o $(H)/cJSON.o $(H)/fonts_data.o
PC_LIBS = $(H)/liblvgl.a $(H)/ft/libfreetype.a $(H)/libmbed.a -lm -ldl
PROGRAMS := $(H)/test_core $(H)/test_remote $(H)/test_cover $(H)/test_player $(H)/test_net $(H)/test_update $(H)/test_main $(H)/sim

$(H)/test_main.o: WARN += $(DRIVER) -Wno-return-local-addr
$(H)/%.o: src/%.c Makefile | $(H)
	gcc $(WARN) $(PC_FLAGS) -c $< -o $@
$(H)/%.o: tests/%.c Makefile | $(H)
	gcc $(WARN) $(PC_FLAGS) -Wno-sign-compare -Wno-missing-field-initializers -Wno-misleading-indentation -c $< -o $@
$(H)/fast_player.o: src/player.c Makefile | $(H)
	gcc $(WARN) $(PC_FLAGS) -DSLEEP_AFTER_MS=2000 -c $< -o $@
$(H)/cJSON.o: third_party/cJSON.c Makefile | $(H)
	gcc $(PC_FLAGS) -c $< -o $@
$(H)/fonts_data.o: src/fonts_data.S $(wildcard assets/fonts/*.?tf) assets/pembaruan.pub assets/yang-baru.txt | $(H)
	gcc -c $< -o $@
$(H)/tls/%.o: $(MBEDTLS)/library/%.c src/mbedtls_config.h Makefile | $(H)
	gcc -O1 -w $(INCLUDES) $(DEFINES) -c $< -o $@
$(H)/libmbed.a: $(TLS_SRC:$(MBEDTLS)/library/%.c=$(H)/tls/%.o)
	ar rcs $@ $^
$(H)/liblvgl.a: | $(H)
	$(MAKE) -s -C $(T)/lvgl CC=gcc AR=ar OUT=$@ OBJ_DIR=$(H)/lv \
	    CFLAGS="-O1 -g -w -fsanitize=$(SAN) -fno-omit-frame-pointer -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE"
$(H)/ft/libfreetype.a: | $(H)
	cmake -S $(T)/freetype/source -B $(H)/ft -DCMAKE_BUILD_TYPE=Release $(foreach p,PNG ZLIB HarfBuzz BZip2 BrotliDec,-DCMAKE_DISABLE_FIND_PACKAGE_$(p)=TRUE) > /dev/null
	cmake --build $(H)/ft --target freetype > /dev/null
$(H)/libfake.so: tests/fake_decoder.c | $(H)
	gcc -O1 -D_GNU_SOURCE $(INCLUDES) -shared -fPIC $< -o $@
$(H)/test_player: $(H)/test_player.o $(filter-out %/player.o,$(PC_OBJ)) $(H)/fast_player.o $(H)/liblvgl.a $(H)/ft/libfreetype.a $(H)/libmbed.a
	gcc -fsanitize=$(SAN) -pthread $(filter %.o,$^) $(PC_LIBS) -o $@
$(H)/%: $(H)/%.o $(PC_OBJ) $(H)/liblvgl.a $(H)/ft/libfreetype.a $(H)/libmbed.a
	gcc -fsanitize=$(SAN) -pthread $(filter %.o,$^) $(PC_LIBS) -o $@
$(H):
	mkdir -p $@/tls

.PRECIOUS: $(H)/%.o
$(H)/libfakealsa.so: tests/fake_alsa.c | $(H)
	gcc -O1 -D_GNU_SOURCE -shared -fPIC $< -o $@
programs: $(PROGRAMS) $(H)/libfake.so $(H)/libfakealsa.so
test: programs
	RIMAKATA_DECODER=$(H)/libfake.so RIMAKATA_ALSA=$(H)/libfakealsa.so bash tests/run.sh $(H)

clean:
	rm -rf $(BUILD)

-include $(wildcard $(O)/*.d $(H)/*.d)
