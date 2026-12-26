# Bricky OS 1.0

A tiny operating system written in C that boots straight into a retro brick-game menu.
No Linux, no desktop, no drivers to install. Games are small `.brick` cartridges you drop into a folder.

By **Firestar Entertainment**. MIT licensed.

## Contents

- [What it runs on](#what-it-runs-on)
- [Downloads](#downloads)
- [Controls](#controls)
- [Run on Windows](#run-on-windows)
- [Run on Linux or macOS](#run-on-linux-or-macos)
- [Run on a real PC](#run-on-a-real-pc)
- [Run on a Raspberry Pi](#run-on-a-raspberry-pi)
- [Moving games between PC and Pi](#moving-games-between-pc-and-pi)
- [Make your own game](#make-your-own-game)
- [Build from source](#build-from-source)
- [Troubleshooting](#troubleshooting)
- [Project layout](#project-layout)
- [License](#license)

## What it runs on

| Machine | Build | Status |
| --- | --- | --- |
| 64-bit PC (x86_64) | `bricky.iso` | Tested in QEMU, not yet on real hardware |
| Pi Zero, Zero W, 1 | `kernel.img` | Zero and 1 A+ tested in QEMU |
| Pi 2 | `kernel7.img` | 2B tested in QEMU |
| Pi 3, Zero 2 W | `kernel7.img` | Untested |
| Pi 4, 400 | `kernel7l.img` | Untested |
| Pi 5 | None | Not supported |
| Pi Pico | None | Not supported |

The Raspberry Pi version is experimental. Reports from real boards are welcome.

## Downloads

From the Releases page:

| File | Use |
| --- | --- |
| `bricky-64.zip` | PC version: `bricky.iso` and a `GAMES` folder with Tetris |
| `bricky-pi-qemu.zip` | Raspberry Pi version for QEMU |
| `bricky-os-source.zip` | Source code, needed to build a real Pi SD card |

## Controls

| Action | Keyboard | Pi serial |
| --- | --- | --- |
| Move | Arrows or WASD | Arrows or WASD |
| Rotate, shoot, gas, drop | Space or Z | Space or Z |
| Start, play again | Enter | Enter |
| Pause | P | P |
| Back to menu | Esc or Backspace | Esc, Backspace or Q |

Pi buttons are listed under [Buttons](#buttons).

## Run on Windows

1. Install [QEMU for Windows](https://www.qemu.org/download/#windows).
2. Unzip `bricky-64.zip`.
3. Open PowerShell in that folder and run:

    & "C:\Program Files\qemu\qemu-system-x86_64.exe" -m 256M -boot d -cdrom bricky.iso -drive file=fat:rw:GAMES,format=raw

The folder must look like this:

    bricky.iso
    GAMES/
        1_tetris.brick

To start it with a double-click and with sound, copy `run.bat` from the source into the folder.

Click the window to use the keyboard. Ctrl+Alt+G releases it, Ctrl+Alt+F toggles full screen,
and View > Zoom To Fit makes the picture bigger.

## Run on Linux or macOS

Install QEMU, unzip `bricky-64.zip`, copy `run.sh` from the source into the folder, then inside it:

    sh run.sh

For UEFI mode on Linux, install OVMF and run:

    qemu-system-x86_64 -m 256M -bios /usr/share/ovmf/OVMF.fd -cdrom bricky.iso -drive file=fat:rw:GAMES,format=raw

UEFI mode can take up to a minute to load games.

## Run on a real PC

You need two USB sticks: one to boot and one for games.

1. Write `bricky.iso` to the first stick. **This erases it.**
   - Windows: use [Rufus](https://rufus.ie) and pick **DD Image** mode when asked.
   - Linux: `sudo dd if=bricky.iso of=/dev/sdX bs=1M conv=fsync`, replacing `sdX` with the stick.
2. Format the second stick as FAT32, make a `GAMES` folder on it and copy your `.brick` files there.
3. Turn Secure Boot off, plug in both sticks and boot from the first one.

Keyboard input is PS/2 only. A USB keyboard works only if the firmware emulates PS/2,
often called Legacy USB or CSM. Sound needs a PC speaker.

## Run on a Raspberry Pi

### SD card

1. Use a card of 32 GB or less and format it as FAT32. exFAT is not supported.
2. Run `make pi-card` (see [Build from source](#build-from-source)) and copy everything in `build/sdcard/`
   to the card, so `config.txt` is at the top level.
3. Put your `.brick` files in the `GAMES` folder.
4. Connect HDMI, then buttons or a serial cable, and power on.

**USB keyboards and USB controllers do not work on the Pi.**

### Buttons

Each button connects a GPIO pin to ground.

| Button | GPIO | Header pin |
| --- | --- | --- |
| Up | 5 | 29 |
| Down | 6 | 31 |
| Left | 13 | 33 |
| Right | 19 | 35 |
| Action | 26 | 37 |
| B | 21 | 40 |
| Start | 20 | 38 |
| Back | 16 | 36 |
| Pause | 12 | 32 |

Pin 39 is a ground pin next to them.

### Serial cable

Use a **3.3 V** USB serial adapter at 115200 baud. Never use 5 V signals.

| Adapter | Pi header pin |
| --- | --- |
| RX | 8 |
| TX | 10 |
| GND | 6 |

Open the serial port in a terminal such as PuTTY and press keys there.

### Sound

Sound is sent to the headphone jack. On Pi Zero to 3 it is also sent to GPIO 18 for a piezo buzzer.
Sound has not been tested on real hardware.

### Try it in QEMU

Unzip `bricky-pi-qemu.zip`, then inside the folder:

    qemu-system-arm -M raspi2b -kernel kernel7.elf -drive file=pi-test.img,if=sd,format=raw -serial stdio

For Pi 1 use `-M raspi1ap -kernel kernel.elf`. On Windows, start the command with
`& "C:\Program Files\qemu\qemu-system-arm.exe"` instead of `qemu-system-arm`.

**Press keys in the terminal, not in the QEMU window.** Ctrl+C quits.

QEMU needs the `.elf` files. A real Pi uses the `.img` files.

## Moving games between PC and Pi

A `.brick` file is the same on both. Nothing needs converting or rebuilding.

- **PC to Pi:** copy the file into `GAMES` on the SD card.
- **Pi to PC:** copy it from the SD card into `GAMES` next to `bricky.iso`, or onto your games stick.

Games are read at boot, so restart after changing them. The menu sorts them by file name,
shows identical files once and holds up to 64. On the Pi, all games together must fit in 8 MB.

## Make your own game

You write a `.basm` text file, compile it with `brickc` and get a `.brick` file.

### 1. Write `dodge.basm`

    title DODGE
    const LEFT 2
    const RIGHT 3
    reg x bx by timer score t

        mov x 4
        rnd bx 10

    loop:
        press t LEFT
        jeq t 0 noleft
        jle x 0 noleft
        sub x 1
    noleft:
        press t RIGHT
        jeq t 0 noright
        jge x 9 noright
        add x 1
    noright:
        add timer 1
        jlt timer 8 draw
        mov timer 0
        add by 1
        jlt by 19 draw
        jne bx x safe
        over score
    safe:
        add score 1
        beep 880 30
        mov by 0
        rnd bx 10
    draw:
        cls 0
        board
        cell x 19 6
        cell bx by 3
        text 190 30 "DODGE" 5
        num 190 50 score 2
        frame
        jmp loop

### 2. Compile it

After [building from source](#build-from-source):

    build/brickc dodge.basm dodge.brick

Or put `dodge.basm` in `carts/` and run `make`. The result is `build/GAMES/dodge.brick`.

### 3. Play it

Copy `dodge.brick` into any `GAMES` folder and restart.

### Source format

| Line | Meaning |
| --- | --- |
| `title NAME` | Menu name, up to 15 characters |
| `const NAME value` | Named number |
| `reg a b c` | Registers, up to 64, starting at 0 |
| `data address v1 v2` | Initial values in RAM, addresses 0 to 1023 |
| `name:` | Label |
| `track C4:200 D#4:200 -:100` | Looping music as note and milliseconds, numbered from 0 |
| `sprite name` | Followed by 8 rows of 8 characters |
| `tilemap width height` | Followed by that many rows, up to 64 by 64 |

The source format has no comment syntax.

In sprite and tilemap rows, `.` is empty and `0` to `9`, `a` to `f` are colors:

| Value | Color | Value | Color |
| --- | --- | --- | --- |
| 0 | Background | 6 | Green |
| 1 | Ghost | 7 | Cyan |
| 2 | White | 8 | Blue |
| 3 | Red | 9 | Purple |
| 4 | Orange | a | Gray |
| 5 | Yellow | b | Dim |

### Screen

The screen is 320 by 240 pixels. The brick board is 10 wide and 20 tall, on the left side.
`cell` and `shape` use board positions. `rect`, `spr`, `text` and `num` use screen pixels.
Text shows in capitals.

### Instructions

`r` is a register, `v` is a register or number, `l` is a label.

| Instruction | Effect |
| --- | --- |
| `mov r v` | Set |
| `add sub mul div mod r v` | Math, dividing by zero gives 0 |
| `and or xor shl shr r v` | Bit math |
| `load r address` | Read RAM |
| `store address v` | Write RAM |
| `jmp l`, `call l`, `ret` | Flow, calls nest 16 deep |
| `jeq jne jlt jge jgt jle v v l` | Compare and jump |
| `rnd r v` | Random number from 0 to v-1 |
| `key r v` | 1 while a key is held |
| `press r v` | 1 when a key is newly pressed |
| `frame` | Show the picture and wait, 60 per second |
| `cls color` | Clear the screen |
| `board` | Draw the empty board |
| `map` | Draw the tilemap on the board |
| `mget r x y` | Read a tilemap cell |
| `cell x y color` | One brick |
| `shape x y mask width color` | Bricks from the bits of `mask`, width 1 to 8 |
| `rect x y w h color` | Rectangle |
| `spr x y sprite` | Sprite |
| `text x y "TEXT" color` | Text |
| `num x y value color` | Number |
| `beep freq ms` | Sound effect |
| `music track` | Play a track, `music -1` stops |
| `over score` | Game over screen |
| `halt` | Return to the menu |

Key numbers: 0 up, 1 down, 2 left, 3 right, 4 action, 5 B (the X key).

A game that runs 100,000 instructions without `frame` is paused until the next frame,
so a broken game can still be left with Esc. High scores last until power off.

The games in `carts/` are full examples: Tetris, Tank, Snake, Racing, Breakout and Stacker.

## Build from source

Use Ubuntu, Debian or [WSL](https://learn.microsoft.com/windows/wsl/install) on Windows.

    sudo apt update
    sudo apt install build-essential curl nasm grub-pc-bin grub-efi-amd64-bin grub-common xorriso mtools dosfstools gcc-arm-none-eabi qemu-system-x86 qemu-system-arm ovmf

| Command | Result |
| --- | --- |
| `make` | `build/bricky.iso` and `build/GAMES/` |
| `make run` | Build and start the PC version |
| `make run-uefi` | Same in UEFI mode |
| `make pi-card` | `build/sdcard/`, ready to copy to a Pi SD card |
| `make run-pi1` | Start the Pi 1 version in QEMU |
| `make run-pi2` | Start the Pi 2 version in QEMU |
| `make test` | Stress test the games and virtual machine |
| `make test-fat` | Test the SD card file reader |
| `make clean` | Remove `build/` |

`make pi-card` downloads the Raspberry Pi boot firmware, so it needs internet.

## Troubleshooting

| Problem | Fix |
| --- | --- |
| `NO .BRICK FILES IN /GAMES` | Check the `GAMES` folder, the `.brick` ending and FAT32, then restart |
| `qemu-system-x86_64` is not recognized | Use the full path to QEMU shown above |
| Controls do nothing in Pi QEMU | Click the terminal, not the QEMU window |
| Picture is small in a black window | View > Zoom To Fit |
| Real PC keyboard does nothing | Enable Legacy USB or use a PS/2 keyboard |
| Pi shows a black screen | Recheck FAT32 and that all files are at the top of the card |

## Project layout

| Path | Contents |
| --- | --- |
| `core/` | Menu, game virtual machine, graphics, sound, FAT reader |
| `core/hal.h` | What a port to new hardware has to provide |
| `arch/x86_64/` | PC boot code and hardware layer |
| `arch/rpi/` | Raspberry Pi boot code, SD card and hardware layer |
| `carts/` | Game sources |
| `tools/brickc.c` | Game compiler |
| `tests/` | Tests |

## License

Bricky OS is released under the [MIT License](LICENSE), copyright (c) 2026 Firestar Entertainment.

Release downloads also contain other software under its own terms:

- `bricky.iso` uses the [GNU GRUB](https://www.gnu.org/software/grub/) boot loader, licensed under GPL version 3 or later.
- `bricky-pi-qemu.zip`, and SD cards made with `make pi-card`, include Raspberry Pi boot firmware from
  [raspberrypi/firmware](https://github.com/raspberrypi/firmware), under the terms in `LICENCE.broadcom`.
