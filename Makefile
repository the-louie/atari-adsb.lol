# Mega STE ADS-B radar — Atari build and all tests.
#
#   make            dist/ADSB.PRG, and dist/ADSB.ST: a 720 KB floppy image
#                   with ADSB.PRG and SWEDEN.MAP
#   make test       host unit tests, ESP32 host tests, Hatari tests
#   make maps       dist/SWEDEN.MAP and dist/EUROPE.MAP
#   make share      lay the build out for the user (tools/publish.sh)
#   make mappack    dist/pack/: WORLD.MAP and country maps (ALL=1: every country)
#   make esp32-maps the map pack into esp32-fw/data/ for the ESP32's map store
#   make clean
#
# Layout:
#   atari-prg/src/crt0.S tos.S rt.c      runtime linked into every program
#   atari-prg/src/main.c                 the application entry point
#   atari-prg/src/*.c, *.S (the rest)    modules, shared by the app and tests
#   atari-prg/tests/atari/t_*.c          one Hatari test program each; writes
#                                        C:\RESULT.TXT ending in "PASS"
#   atari-prg/tests/host/test_*.c        host unit tests; each #includes the
#                                        pure atari-prg/src/*.c modules it tests
#   esp32-fw/                            the ESP32 firmware (PlatformIO)
#   utils/sim/, utils/maps/              the simulator and the map makers,
#                                        with their Python unit tests
#   tools/                               build and test helpers
#
# Built with a Linux-targeted m68k gcc: -ffreestanding -nostdlib means only
# its code generation is used. vlink turns the ELF objects into a TOS .PRG.

CROSS   ?= m68k-linux-gnu-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
OBJDUMP := $(CROSS)objdump
AR      := $(CROSS)ar
VLINK   ?= vlink
HOSTCC  ?= cc
HOSTCXX ?= c++

A    := atari-prg/src
T    := atari-prg/tests
FW   := esp32-fw
SIM  := utils/sim
MAPS := utils/maps

CFLAGS  := -m68000 -mstrict-align -fno-store-merging -fno-expensive-optimizations \
           -fno-jump-tables -Os -std=gnu11 -ffreestanding -nostdlib -fomit-frame-pointer \
           --param=min-pagesize=0 -Wall -Wextra -Werror -I$(A) -MMD -MP
ASFLAGS := -m68000
LDFLAGS := -b ataritos
HOSTCFLAGS := -std=gnu11 -Wall -Wextra -Werror -O1 -g -I$(A) -DHOST_TEST

B := build

RT_SRC   := $(wildcard $(A)/crt0.S $(A)/tos.S $(A)/rt.c)
MAIN_SRC := $(wildcard $(A)/main.c)
MOD_SRC  := $(filter-out $(RT_SRC) $(MAIN_SRC),$(wildcard $(A)/*.c $(A)/*.S))

obj = $(patsubst %,$(B)/%.o,$(basename $(1)))
RT_OBJ   := $(call obj,$(RT_SRC))
MAIN_OBJ := $(call obj,$(MAIN_SRC))
MOD_OBJ  := $(call obj,$(MOD_SRC))

ATARI_TESTS := $(patsubst $(T)/atari/%.c,$(B)/tests/%.PRG,$(wildcard $(T)/atari/t_*.c))
HOST_TESTS  := $(patsubst $(T)/host/%.c,$(B)/host/%,$(wildcard $(T)/host/test_*.c))

.SECONDARY:
.PHONY: share maps mappack esp32-maps all test host-test py-test atari-test esp32-test hatari-selftest hello-test clean
all: $(if $(MAIN_SRC),dist/ADSB.PRG dist/ADSB.ST) dist/HELLO.PRG

# gcc calls libgcc for 32-bit multiply/divide/modulo and 64-bit shifts.
# The Debian libgcc is built for 68020+: __muldi3/__divdi3 use mul.l/div.l,
# and __divsi3/__modsi3/__umodsi3 call helpers with bsr.l. We link only the
# objects below, which tools/check-68000.sh passes; rt.c supplies the signed
# and modulo helpers. A 64-bit multiply or divide fails at link time instead
# of bombing. Every program's objects are checked again at link time.
LIBGCC      := $(shell $(CC) -print-libgcc-file-name)
LIBGCC_OBJS := _mulsi3.o _udivsi3.o _ashldi3.o _ashrdi3.o _lshrdi3.o
RTLIB       := $(B)/libgcc68000.a

$(RTLIB): $(LIBGCC) tools/check-68000.sh
	@rm -rf $(B)/libgcc68000 && mkdir -p $(B)/libgcc68000
	cd $(B)/libgcc68000 && $(AR) x $(LIBGCC) $(LIBGCC_OBJS)
	for o in $(addprefix $(B)/libgcc68000/,$(LIBGCC_OBJS)); do \
	    $(OBJCOPY) -R .note.GNU-stack -R .comment $$o || exit 1; done
	OBJDUMP=$(OBJDUMP) tools/check-68000.sh $(addprefix $(B)/libgcc68000/,$(LIBGCC_OBJS))
	$(AR) rcs $@ $(addprefix $(B)/libgcc68000/,$(LIBGCC_OBJS))

dist/ADSB.PRG: $(RT_OBJ) $(MOD_OBJ) $(MAIN_OBJ) $(RTLIB)
	@mkdir -p $(@D)
	@OBJDUMP=$(OBJDUMP) tools/check-68000.sh $^
	$(VLINK) $(LDFLAGS) -o $@ $^

# The floppy: the program and the map in the root of a 720 KB disk
dist/ADSB.ST: dist/ADSB.PRG dist/SWEDEN.MAP tools/mkst.py
	python3 tools/mkst.py -o $@ dist/ADSB.PRG dist/SWEDEN.MAP

# Standalone programs for trying by hand: $(T)/prg/<name>.c -> dist/<NAME>.PRG
dist/HELLO.PRG: $(B)/$(T)/prg/hello.o $(RT_OBJ) $(MOD_OBJ) $(RTLIB)
	@mkdir -p $(@D)
	@OBJDUMP=$(OBJDUMP) tools/check-68000.sh $^
	$(VLINK) $(LDFLAGS) -o $@ $(RT_OBJ) $(MOD_OBJ) $< $(RTLIB)

$(B)/tests/%.PRG: $(B)/$(T)/atari/%.o $(RT_OBJ) $(MOD_OBJ) $(RTLIB)
	@mkdir -p $(@D)
	@ALLOW_NATFEATS=1 OBJDUMP=$(OBJDUMP) tools/check-68000.sh $^
	$(VLINK) $(LDFLAGS) -o $@ $(RT_OBJ) $(MOD_OBJ) $< $(RTLIB)

# gcc 14 ignores -mstrict-align in two passes and emits word/long accesses
# at odd addresses, an address error (bombs) on the 68000:
#   -fno-store-merging            adjacent byte stores -> one word store
#   -fno-expensive-optimizations  byte loads shifted together (rd16/rd32)
#                                 -> one word/long load (the bswap pass)
# -fno-jump-tables keeps switch tables out of .text, where
# tools/check-68000.sh would see their offsets as unknown opcodes.
# --param=min-pagesize=0: TOS system variables live at low absolute
# addresses, which gcc otherwise flags as out-of-bounds pointer use.
#
# tools/fix-object.sh strips sections vlink's ataritos script rejects and
# marks .rodata writable, which keeps vlink's warnings meaningful.
$(B)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
	@OBJCOPY=$(OBJCOPY) OBJDUMP=$(OBJDUMP) tools/fix-object.sh $@

$(B)/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS) -c $< -o $@

# Host tests #include the pure module .c files they test (a unity build),
# so each test chooses its own modules and the host libc supplies rt.h.
$(B)/host/%: $(T)/host/%.c $(wildcard $(A)/*.c $(A)/*.h $(T)/host/*.h)
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTCFLAGS) $< -o $@ -lm

test: host-test py-test esp32-test hatari-selftest hello-test atari-test

# A small v2 map from Python, read by host and Hatari tests
$(B)/SAMPLE2.MAP: $(T)/make_sample_v2.py $(MAPS)/mapv2.py
	@mkdir -p $(@D)
	python3 $(T)/make_sample_v2.py $@

host-test: $(HOST_TESTS) $(B)/SAMPLE2.MAP
	@for t in $(HOST_TESTS); do echo "$$t"; $$t || exit 1; done

py-test: $(B)/host/crosscheck
	python3 tools/check-errors.py --all
	cd $(SIM) && CROSSCHECK=$(abspath $(B)/host/crosscheck) python3 -m unittest -q
	cd $(MAPS) && python3 -m unittest -q

# ESP32 codec helper for utils/sim/test_crosscheck.py
$(B)/host/crosscheck: $(FW)/test/crosscheck.cpp $(wildcard $(FW)/src/proto.* $(FW)/src/aircraft.*)
	@mkdir -p $(@D)
	$(HOSTCXX) -std=c++17 -Wall -I$(FW)/src -o $@ $< $(FW)/src/proto.cpp $(FW)/src/aircraft.cpp $(FW)/src/area.cpp -lm

esp32-test:
	@mkdir -p $(B)/host
	$(HOSTCXX) -std=c++17 -Wall -I$(FW)/src -o $(B)/host/esp32_test \
	    $(FW)/test/test_host.cpp $(FW)/src/proto.cpp $(FW)/src/aircraft.cpp $(FW)/src/area.cpp $(FW)/src/baud.cpp \
	    $(FW)/src/mapstore.cpp -lm
	$(B)/host/esp32_test
	@if [ -d $(FW)/.pio/libdeps/esp32dev/ArduinoJson/src ]; then \
	    $(HOSTCXX) -std=c++17 -Wall -I$(FW)/src -I$(FW)/.pio/libdeps/esp32dev/ArduinoJson/src \
	        -o $(B)/host/esp32_stream $(FW)/test/test_stream.cpp && $(B)/host/esp32_stream && \
	    $(HOSTCXX) -std=c++17 -Wall -I$(FW)/src -I$(FW)/.pio/libdeps/esp32dev/ArduinoJson/src \
	        -o $(B)/host/esp32_route $(FW)/test/test_route.cpp && $(B)/host/esp32_route; \
	else echo "esp32 stream test skipped: run 'pio run' in $(FW)/ once for ArduinoJson"; fi

hatari-selftest:
	tools/hatari-selftest.sh

hello-test: dist/HELLO.PRG
	tools/hello-test.sh

# A country map in 200 m units for t_country (needs the Natural Earth
# cache in $(MAPS)/.necache, fetched the first time)
$(B)/RU.MAP: $(MAPS)/mkcountry.py $(MAPS)/countries.py $(MAPS)/mksweden.py $(MAPS)/mapv2.py
	@mkdir -p $(@D)
	cd $(MAPS) && python3 mkcountry.py RU -o $(abspath $@)

atari-test: $(ATARI_TESTS) $(B)/SAMPLE2.MAP $(B)/RU.MAP
	@for t in $(ATARI_TESTS); do tools/run-atari-test.sh $$t || exit 1; done

share: all
	tools/publish.sh $(SHARE)

# SWEDEN.MAP with every Swedish airport with scheduled service, and
# EUROPE.MAP with Europe's large airports (needs
# network the first time: Natural Earth + OurAirports).
maps:
	cd $(MAPS) && python3 mksweden.py -o ../../dist/SWEDEN.MAP
	cd $(MAPS) && python3 mkeurope.py -o ../../dist/EUROPE.MAP

# The ESP32 map store's contents: pio run -e esp32dev16 -t uploadfs in
# $(FW)/ puts them on the board
esp32-maps: mappack
	@mkdir -p $(FW)/data
	cp dist/pack/*.MAP $(FW)/data/

# The map pack: WORLD.MAP and country maps (utils/maps/mkpack.py; the
# default set, or every country with ALL=1)
mappack:
	cd $(MAPS) && python3 mkpack.py -o ../../dist/pack $(if $(ALL),--all)

clean:
	rm -rf $(B) dist/*.PRG

# Header dependencies written by -MMD
-include $(shell find $(B) -name '*.d' 2>/dev/null)
