ARMCC    := arm-none-eabi-gcc
OBJCOPY  := arm-none-eabi-objcopy
ARM64CC  := aarch64-linux-gnu-gcc
ARM64OBJCOPY := aarch64-linux-gnu-objcopy
PI64FLAGS := -std=c11 -O2 -Wall -Wextra -ffreestanding -mgeneral-regs-only -mstrict-align -mno-outline-atomics \
            -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-pic -fno-asynchronous-unwind-tables \
            -Icore -Iarch/rpi
PIFLAGS  := -std=c11 -O2 -Wall -Wextra -ffreestanding -marm -mfloat-abi=soft -mno-unaligned-access \
            -fno-stack-protector -fno-tree-loop-distribute-patterns -fno-pic -Icore -Iarch/rpi
PILINK   := -nostdlib -static -Wl,--build-id=none -Wl,-z,max-page-size=4096 -T arch/rpi/linker.ld
PICOMMON := arch/rpi/hal.c arch/rpi/sd.c core/main.c core/vm.c core/gfx.c core/sound.c \
            core/library.c core/terminal.c core/arena.c core/favorites.c core/account.c core/sha256.c core/install.c core/fat.c core/string.c
PISRC    := arch/rpi/boot.S arch/rpi/cache32.c $(PICOMMON)
PI64SRC  := arch/rpi/boot64.S arch/rpi/cache64.c $(PICOMMON)
PIDEPS   := $(PISRC) arch/rpi/io.h arch/rpi/linker.ld $(wildcard core/*.h) rpi.mk
FIRMWARE := bootcode.bin start.elf fixup.dat start4.elf fixup4.dat LICENCE.broadcom
FWURL    := https://raw.githubusercontent.com/raspberrypi/firmware/stable/boot

build/pi/kernel.elf:   PIARCH := -mcpu=arm1176jzf-s -DPERIPHERAL=0x20000000u
build/pi/kernel7.elf:  PIARCH := -march=armv7-a -DPERIPHERAL=0x3f000000u
build/pi/kernel7l.elf: PIARCH := -march=armv7-a -DPERIPHERAL=0xfe000000u

PIELF := build/pi/kernel.elf build/pi/kernel7.elf build/pi/kernel7l.elf
PIIMG := $(PIELF:.elf=.img) build/pi/kernel8.img

$(PIELF): $(PIDEPS)
	@mkdir -p build/pi
	$(ARMCC) $(PIARCH) $(PIFLAGS) $(PILINK) $(PISRC) -lgcc -o $@

build/pi/kernel8.elf: $(PI64SRC) arch/rpi/io.h arch/rpi/linker64.ld $(wildcard core/*.h) rpi.mk
	@mkdir -p build/pi
	$(ARM64CC) $(PI64FLAGS) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,--no-warn-rwx-segments \
	    -T arch/rpi/linker64.ld $(PI64SRC) -lgcc -o $@

build/pi/kernel8.img: build/pi/kernel8.elf
	$(ARM64OBJCOPY) -O binary $< $@

build/pi/%.img: build/pi/%.elf
	$(OBJCOPY) -O binary $< $@

build/firmware/%:
	@mkdir -p build/firmware
	curl -sSfL -o $@ $(FWURL)/$*

pi: $(PIIMG)

pi-card: $(PIIMG) $(CARTS) $(FIRMWARE:%=build/firmware/%) arch/rpi/config.txt
	rm -rf build/sdcard
	mkdir -p build/sdcard/GAMES
	cp $(PIIMG) arch/rpi/config.txt $(FIRMWARE:%=build/firmware/%) build/sdcard/
	cp $(CARTS) build/sdcard/GAMES/
	head -c 4096 /dev/zero | tr '\0' '\n' > build/sdcard/GAMES/favorites.txt
	head -c 512 /dev/zero | tr '\0' '\n' > build/sdcard/GAMES/account.dat

build/pi-test.img: pi-card
	rm -f $@
	truncate -s 64M $@
	mkfs.vfat -F 16 $@
	mcopy -s -i $@ build/sdcard/* ::/

QEMUPI := qemu-system-arm -drive file=build/pi-test.img,if=sd,format=raw -serial stdio

run-pi3: build/pi-test.img
	qemu-system-aarch64 -M raspi3b -kernel build/pi/kernel8.elf -drive file=build/pi-test.img,if=sd,format=raw -serial stdio

run-pi1: build/pi-test.img
	$(QEMUPI) -M raspi1ap -kernel build/pi/kernel.elf

run-pi2: build/pi-test.img
	$(QEMUPI) -M raspi2b -kernel build/pi/kernel7.elf

test-fat: $(CARTS)
	$(HOSTCC) -std=c11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover -Icore \
	    tests/fat.c core/fat.c -o build/fat-test
	for bits in 16:4 32:1; do \
	    rm -f build/fat$${bits%:*}.img; truncate -s 64M build/fat$${bits%:*}.img; \
	    mkfs.vfat -F $${bits%:*} -s $${bits#*:} build/fat$${bits%:*}.img >/dev/null; \
	    mmd -i build/fat$${bits%:*}.img ::/GAMES; \
	    mcopy -i build/fat$${bits%:*}.img $(CARTS) ::/GAMES/; \
	    build/fat-test build/fat$${bits%:*}.img || exit 1; \
	done

.PHONY: pi pi-card run-pi1 run-pi2 run-pi3 test-fat
