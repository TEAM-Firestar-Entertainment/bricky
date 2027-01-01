CC      := gcc
HOSTCC  := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -ffreestanding -fno-stack-protector -fno-pic -fno-pie \
           -mno-red-zone -mgeneral-regs-only -fno-tree-loop-distribute-patterns \
           -fno-asynchronous-unwind-tables -Icore
LDFLAGS := -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,-z,noexecstack -T arch/x86_64/linker.ld

CORE    := core/main.c core/vm.c core/gfx.c core/sound.c core/library.c core/arena.c core/fat.c core/favorites.c core/account.c core/sha256.c core/install.c core/terminal.c
OBJS    := build/boot.o build/hal.o build/ata.o build/disk.o build/mmio.o build/string.o $(CORE:core/%.c=build/%.o)
CARTS   := $(patsubst carts/%.basm,build/GAMES/%.brick,$(wildcard carts/*.basm))
ifeq ($(FULL),1)
CARTS   += $(patsubst games/%.basm,build/GAMES/%.brick,$(wildcard games/*.basm))
endif
MODULES := iso9660 multiboot2 normal configfile search search_fs_file regexp test part_msdos part_gpt fat gzio

all: build/bricky.iso $(CARTS)

build:
	mkdir -p $@

build/boot.o: arch/x86_64/boot.asm | build
	nasm -f elf64 $< -o $@

build/ata.o build/disk.o build/mmio.o: build/%.o: arch/x86_64/%.c arch/x86_64/*.h core/hal.h | build
	$(CC) $(CFLAGS) -c $< -o $@

build/hal.o: arch/x86_64/hal.c arch/x86_64/*.h core/*.h | build
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: core/%.c core/*.h | build
	$(CC) $(CFLAGS) -c $< -o $@

build/GAMES/%.brick: games/%.basm build/brickc | build
	@mkdir -p build/GAMES
	build/brickc $< $@

build/bricky.elf: $(OBJS) arch/x86_64/linker.ld
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJS) -o $@
	strip $@

build/brickc: tools/brickc.c core/brick.h | build
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Icore $< -o $@

build/GAMES/%.brick: carts/%.basm build/brickc | build
	@mkdir -p build/GAMES
	build/brickc $< $@

build/eltorito.img: boot/early.cfg Makefile | build
	grub-mkimage -O i386-pc-eltorito -p /boot/grub -c $< -o $@ biosdisk vbe vga video $(MODULES)

build/efi.img: boot/early.cfg Makefile | build
	grub-mkimage -O x86_64-efi -p /boot/grub -c $< -o build/BOOTX64.EFI efi_gop efi_uga video $(MODULES)
	rm -f $@
	mformat -C -i $@ -h 2 -s 32 -t 32 ::
	mmd -i $@ ::/EFI ::/EFI/BOOT
	mcopy -i $@ build/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI

build/mkimage: tools/mkimage.c | build
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra $< -o $@

build/install.img.gz: build/bricky.elf build/mkimage boot/installed.cfg boot/installed-early.cfg $(CARTS)
	grub-mkimage -O i386-pc -p /boot/grub -c boot/installed-early.cfg -o build/core-bios.img biosdisk vbe vga video $(MODULES)
	grub-mkimage -O x86_64-efi -p /boot/grub -c boot/installed-early.cfg -o build/BOOTX64-installed.EFI efi_gop efi_uga video $(MODULES)
	rm -f build/esp.img
	mformat -C -F -c 1 -i build/esp.img -h 64 -s 32 -t 44 -v BRICKY ::
	mmd -i build/esp.img ::/EFI ::/EFI/BOOT ::/boot ::/boot/grub ::/GAMES
	mcopy -i build/esp.img build/BOOTX64-installed.EFI ::/EFI/BOOT/BOOTX64.EFI
	mcopy -i build/esp.img build/bricky.elf ::/boot/bricky.elf
	mcopy -i build/esp.img boot/installed.cfg ::/boot/grub/grub.cfg
	mcopy -i build/esp.img boot/installed-early.cfg ::/boot/bricky.installed
	mcopy -i build/esp.img $(CARTS) ::/GAMES/
	head -c 4096 /dev/zero | tr '\0' '\n' > build/blank-favorites
	head -c 512 /dev/zero | tr '\0' '\n' > build/blank-account
	mcopy -i build/esp.img build/blank-favorites ::/GAMES/favorites.txt
	mcopy -i build/esp.img build/blank-account ::/GAMES/account.dat
	build/mkimage /usr/lib/grub/i386-pc/boot.img build/core-bios.img build/esp.img build/install.img
	gzip -9nf build/install.img

build/bricky.iso: build/bricky.elf boot/grub.cfg build/eltorito.img build/efi.img build/install.img.gz
	rm -rf build/iso
	mkdir -p build/iso/boot/grub
	cp build/bricky.elf build/install.img.gz build/iso/boot/
	mkdir -p build/iso/GAMES
	cp $(CARTS) build/iso/GAMES/
	cp boot/grub.cfg build/eltorito.img build/iso/boot/grub/
	xorriso -as mkisofs -R -o $@ \
	    -b boot/grub/eltorito.img -no-emul-boot -boot-load-size 4 -boot-info-table \
	    --grub2-boot-info --grub2-mbr /usr/lib/grub/i386-pc/boot_hybrid.img \
	    -eltorito-alt-boot -e --interval:appended_partition_2:all:: -no-emul-boot \
	    -append_partition 2 0xef build/efi.img -appended_part_as_gpt \
	    build/iso

AUDIO := pa
OVMF  := /usr/share/ovmf/OVMF.fd
QEMU  = qemu-system-x86_64 -m 256M -cdrom build/bricky.iso -boot d \
        -audiodev $(AUDIO),id=snd -machine pcspk-audiodev=snd \
        -drive file=fat:rw:build/disk,format=raw

disk: $(CARTS)
	mkdir -p build/disk/GAMES
	rm -f build/disk/GAMES/*.brick
	cp $(CARTS) build/disk/GAMES/
	test -f build/disk/GAMES/favorites.txt || head -c 4096 /dev/zero | tr '\0' '\n' > build/disk/GAMES/favorites.txt
	test -f build/disk/GAMES/account.dat || head -c 512 /dev/zero | tr '\0' '\n' > build/disk/GAMES/account.dat

run: build/bricky.iso disk
	$(QEMU)

run-uefi: build/bricky.iso disk
	$(QEMU) -bios $(OVMF)

test: $(CARTS)
	$(HOSTCC) -std=c11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover -Icore \
	    tests/host.c core/vm.c core/gfx.c core/sound.c -o build/host
	build/host $(CARTS)

clean:
	rm -rf build

.PHONY: all run run-uefi test clean

include rpi.mk
