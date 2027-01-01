# Bricky OS 

A tiny operating system written in C that boots straight into a retro brick-game menu.
No Linux, no desktop, no drivers to install. Games are small `.brick` cartridges you drop into a folder.

By **Firestar Entertainment**. MIT licensed.

# NOTE

THIS WAS ONLY TESTED ON QEMU, REAL COMPUTERS MAY NOT WORK. PIS WERE ONLY TESTED ON QEMU, AND HAVE A BETTER CHANCE OF NOT WORKING, IF YOU FIND A BUG, PLEASE REPORT IT TO US.

# Put it on a Raspberry Pi

Works for Pi Zero, 1, 2, 3, Zero 2 W, 4 and 400. Pi 5 and Pico do not work.

1. On Ubuntu, or [WSL](https://learn.microsoft.com/windows/wsl/install) on Windows, install the tools:

        sudo apt update
        sudo apt install build-essential curl gcc-arm-none-eabi gcc-aarch64-linux-gnu

2. Unzip `bricky-os-source.zip`, open a terminal in the `bricky-os` folder and run:

        make pi-card

3. Format an SD card (32 GB or less) as FAT32.
4. Copy everything inside `build/sdcard/` to the card, so `config.txt` is at the top.
5. Put your `.brick` games in the card's `GAMES` folder.
6. Plug in HDMI and buttons or a serial cable, then power on.

USB keyboards and controllers do not work on the Pi. For a serial cable, use a **3.3 V** USB adapter at 115200 baud: adapter RX to pin 8, TX to pin 10, GND to pin 6.

# Put it on a PC

**Installing erases the whole drive you choose, including Windows and every file on it.** Back up anything you want first.

1. Unzip `bricky-64.zip`.
2. Write `bricky.iso` to a USB stick with [Rufus](https://rufus.ie) in **DD Image** mode. This erases the stick.
3. Turn off Secure Boot, set the disk mode to AHCI in the BIOS, and boot from the stick.
4. Choose **run without installing** first. Check that your keyboard works.
5. Restart, choose **Install Bricky OS**, pick the drive, type `ERASE` and press Enter.
6. Remove the stick and restart.

Once installed, favorites and your account are saved on the drive. Extra games can go in a `GAMES` folder on a FAT32 USB stick that is plugged in at startup.

The installer works with SATA and NVMe drives that use 512 byte sectors. Intel RST or VMD mode hides NVMe drives, so turn it off. The keyboard must be PS/2, a built-in laptop keyboard that acts as PS/2, or USB with Legacy USB support turned on.

# Try it in QEMU

Install [QEMU](https://www.qemu.org/download/), unzip `bricky-64.zip`, then run `run.bat` on Windows or `sh run.sh` on Linux and macOS. Games go in `disk/GAMES`. Pick **run without installing** in the start menu.

# Account

The first start asks for a name and a password. Later starts ask for the password, then open the home screen with Games, New account and Lock. Type on a keyboard, or use the arrows and the action button on the on-screen keyboard. Names are up to 12 letters or numbers and passwords are 4 to 16. Capitals do not matter.

The account is saved in `account.dat` in the `GAMES` folder, under the same rules as favorites below. If saving does not work, Bricky OS asks you to set up again after every restart, and you can press Esc to skip.

Forgot your password? Delete the text inside `account.dat` but keep the file, or replace it with the one from the download. The account only locks the menu. It does not protect the files on your disk or card.

# Favorites

Press F on a game in the menu to move it to the top with a star. Press F again to remove it.

Favorites are saved in `favorites.txt` in the `GAMES` folder. You can also edit it yourself, one file name per line, such as `01_stackyard.brick`.

Saving works on the Pi, on a PC with Bricky OS installed, and in QEMU. A PC running from the USB stick without installing cannot save.

# Controls

| Action | Keyboard | Pi button (GPIO) |
| --- | --- | --- |
| Up, Down | Arrows | 5, 6 |
| Left, Right | Arrows | 13, 19 |
| Action | Space or Z | 26 |
| B | X | 21 |
| Start | Enter | 20 |
| Back | Esc | 16 |
| Delete a letter | Backspace or B button | 21 |
| Pause | P | 12 |
| Volume down | - | 23 |
| Volume up | + | 24 |
| Favorite (in menu) | F | 25 |

Pi buttons connect the GPIO pin to ground.

# Lots of games

A FAT32 folder can hold only about 65,000 directory entries, and each game file uses two or more. To go past that, put your games into one `.brickpack` file:

```
./brickc pack all.brickpack folder-with-games
```

Copy `all.brickpack` into `GAMES`. It can sit next to normal `.brick` files. One pack can be up to 512 MB, and you can use several. Packs also load faster than thousands of separate files. How many games load depends on the machine's memory.

# Make a .brick

## 1. Write `dodge.basm`

```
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
```

## 2. Build the compiler

In the source folder, with any C compiler:

```
gcc -Icore tools/brickc.c -o brickc
```

## 3. Compile your game

```
./brickc dodge.basm dodge.brick
```

On Windows use `.\brickc dodge.basm dodge.brick`.

## 4. Play it

Copy `dodge.brick` into the `GAMES` folder and restart.

## Setup lines

| Line | Meaning |
| --- | --- |
| `title NAME` | Menu name, up to 15 characters |
| `const NAME value` | Named number |
| `reg a b c` | Variables, up to 64, starting at 0 |
| `data address v1 v2` | Starting values in memory, addresses 0 to 1023 |
| `name:` | Label to jump to |
| `track C4:200 D#4:200 -:100` | Music as note and milliseconds, numbered from 0 |
| `sprite name` | Followed by 8 rows of 8 pixels |
| `tilemap width height` | Followed by that many rows, up to 64 by 64 |

`.basm` files have no comments.

## Instructions

`r` is a variable, `v` is a variable or number, `l` is a label.

| Instruction | Effect |
| --- | --- |
| `mov r v` | Set |
| `add sub mul div mod r v` | Math, dividing by zero gives 0 |
| `and or xor shl shr r v` | Bit math |
| `load r address` | Read memory |
| `store address v` | Write memory |
| `jmp l`, `call l`, `ret` | Jump and call, up to 16 deep |
| `jeq jne jlt jge jgt jle v v l` | Compare and jump |
| `rnd r v` | Random number from 0 to v-1 |
| `key r v` | 1 while a key is held |
| `press r v` | 1 when a key is newly pressed |
| `frame` | Show the picture and wait, 60 per second |
| `cls color` | Clear the screen |
| `board` | Draw the empty board |
| `cell x y color` | One brick |
| `shape x y mask width color` | Bricks from the bits of `mask`, width 1 to 8 |
| `map` | Draw the tilemap |
| `mget r x y` | Read a tilemap cell |
| `rect x y w h color` | Rectangle |
| `spr x y sprite` | Sprite |
| `text x y "TEXT" color` | Text |
| `num x y value color` | Number |
| `beep freq ms` | Sound effect |
| `music track` | Play a track, `music -1` stops |
| `over score` | Game over screen |
| `halt` | Back to the menu |

`brickc check dodge.basm` looks for mistakes without writing a file. `brickc info` shows what is in a game or pack.

**Keys:** 0 up, 1 down, 2 left, 3 right, 4 action, 5 B.

**Colors:** 0 background, 1 ghost, 2 white, 3 red, 4 orange, 5 yellow, 6 green, 7 cyan, 8 blue, 9 purple, 10 gray, 11 dim. In sprites and tilemaps use `a` for 10, `b` for 11 and `.` for empty.

**Screen:** 320 by 240. The board is 10 wide and 20 tall. `cell` and `shape` use board positions, the other drawing instructions use pixels.

See `carts/01_stackyard.basm` for a full game.

# All 35 games

Download `Bricky-Full.zip` from the releases page, or build from source with `make FULL=1`. Run `make clean` first if you already built without it.

# License

MIT, by Firestar Entertainment.
