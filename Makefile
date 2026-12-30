# make        mission-replay.elf (needs PS5_PAYLOAD_SDK; firmware 14.42 needs an SDK from 2026-12-17 or later)
# make test   the whole thing against a made-up game, on this computer
PYTHON ?= python3
HOST_CC ?= clang
STUB_CC ?= clang
STUB_LD ?= ld.lld
OBJCOPY_X86 ?= llvm-objcopy
ifdef PS5_PAYLOAD_SDK
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
endif
WARN := -std=gnu17 -Wall -Wextra -Werror
CORE := core/actions.c core/car.c core/conditions.c core/contacts.c core/doors.c core/engine.c core/events.c core/favorites.c core/menu_link.c core/missions.c core/session.c core/stub_link.c core/text.c core/web.c \
        build/missions.c build/embedded.c
# The menu in the game: build it first (in replay-menu, "make release RELEASE_FILE=build/release/replay-menu.elf").
MENU ?= replay-menu/build/release/replay-menu.elf
STUB_C := --target=x86_64-unknown-linux-gnu -std=gnu17 -Wall -Wextra -Werror -Os -ffreestanding -fpie \
          -fno-stack-protector -fno-asynchronous-unwind-tables -fcf-protection=none
HEADERS := $(wildcard core/*.h ps5/*.h)

mission-replay.elf: $(CORE) $(HEADERS) ps5/main.c ps5/launch.c ps5/menu.S ps5/kmem.c $(MENU)
	$(CC) $(WARN) -O2 -Icore -Ips5 -DMENU_ELF='"$(MENU)"' -o $@ $(CORE) ps5/main.c ps5/launch.c ps5/menu.S ps5/kmem.c -lkernel_sys

build/missions.c: tools/gen_missions.py data/missions.tsv data/side.tsv
	mkdir -p build
	$(PYTHON) -I tools/gen_missions.py data/missions.tsv data/side.tsv $@

# Linked where it runs in the game: core/addresses.h has the same numbers.
build/stub.bin: stub/stub.S stub/door.c stub/car.c stub/stub.ld core/door_link.h core/car_link.h
	mkdir -p build
	$(STUB_CC) --target=x86_64-unknown-linux-gnu -c stub/stub.S -o build/stub.o
	$(STUB_CC) $(STUB_C) -c stub/door.c -o build/door.o
	$(STUB_CC) $(STUB_C) -c stub/car.c -o build/car.o
	$(STUB_LD) -static --no-pie -T stub/stub.ld -e script_hook build/stub.o build/door.o build/car.o -o build/stub.elf
	$(OBJCOPY_X86) -O binary -j .text build/stub.elf $@

build/embedded.c: tools/embed.py web.html build/stub.bin
	$(PYTHON) -I tools/embed.py web.html build/stub.bin $@

test: $(CORE) $(HEADERS) tests/test_replay.c
	$(HOST_CC) $(WARN) -g -O1 -fsanitize=address,undefined -Icore -o build/test_replay tests/test_replay.c $(CORE) -lm
	./build/test_replay

clean:
	rm -rf build mission-replay.elf
.PHONY: test clean
