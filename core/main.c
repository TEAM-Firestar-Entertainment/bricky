#include "account.h"
#include "favorites.h"
#include "gfx.h"
#include "hal.h"
#include "install.h"
#include "sound.h"
#include "terminal.h"
#include "vm.h"

#define FRAME_US 16667
#define VISIBLE 8

#define KEY_COLUMNS 10
#define KEY_DELETE 36
#define KEY_OK 37
#define KEY_CELLS 38

enum { MENU, PLAY, PAUSED, OVER, FAULT, HOME, LOGIN, SETUP_NAME, SETUP_PASSWORD, SETUP_CONFIRM,
       PICK_DRIVE, CONFIRM_ERASE, INSTALLED, TERMINAL };

static Cart *carts;
static int32_t *best;
static const char **files;
static int *order;
static uint8_t *starred;
static const char *notice;
static int notice_frames;
static int cart_count, menu_count, selected, top, state;
static int playing, from_terminal, secret;
static Vm vm;
static uint32_t held, pressed;
static const char keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
static char entry[PASSWORD_LIMIT + 1], new_name[NAME_LIMIT + 1], new_password[PASSWORD_LIMIT + 1];
static const char *message;
static int entry_length, cursor, choice, has_account;

static int typing(void)
{
    return (state >= LOGIN && state <= SETUP_CONFIRM) || state == CONFIRM_ERASE || state == TERMINAL;
}

static int accepts(char c)
{
    return state == TERMINAL || c == '\b' || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static void check_secret(void)
{
    const char *name = account_name();
    static const char word[] = "SYSTEM";
    int i = 0;

    while (word[i] && name[i] == word[i])
        i++;
    secret = has_account && !word[i] && !name[i] && account_check(word);
}

static void type_text(char c)
{
    int limit = state == SETUP_NAME ? NAME_LIMIT : PASSWORD_LIMIT;

    if (c == '\b') {
        if (entry_length)
            entry[--entry_length] = 0;
    } else if (entry_length < limit) {
        entry[entry_length++] = c;
        entry[entry_length] = 0;
    }
    message = 0;
}

static void read_input(void)
{
    HalEvent e;
    while (hal_poll(&e)) {
        if (e.down && e.text && typing() && accepts(e.text)) {
            if (state == TERMINAL)
                terminal_type(e.text);
            else
                type_text(e.text);
            continue;
        }
        if (e.key >= KEY_NONE)
            continue;
        if (e.down) {
            if (e.key <= KEY_RIGHT || !((held >> e.key) & 1))
                pressed |= 1u << e.key;
            held |= 1u << e.key;
        } else {
            held &= ~(1u << e.key);
        }
    }
}

static int hit(int key)
{
    return (pressed >> key) & 1;
}

static int text_length(const char *text)
{
    int length = 0;
    while (text[length])
        length++;
    return length;
}

static void centered(int y, const char *text, uint8_t color, int size)
{
    gfx_text((GFX_W - 6 * size * text_length(text)) / 2, y, text, color, size);
}

static void draw_header(void)
{
    gfx_clear(C_BG);
    gfx_text(79, 18, "BRICKY OS", C_YELLOW, 3);
    gfx_text(244, 32, "1.5", C_DIM, 1);
}

static void draw_entry(void)
{
    static const char *const prompts[] = {
        "ENTER YOUR PASSWORD", "NEW ACCOUNT: CHOOSE A NAME", "CHOOSE A PASSWORD", "TYPE THE PASSWORD AGAIN"
    };
    char shown[PASSWORD_LIMIT + 2];
    int i;

    draw_header();
    centered(48, prompts[state - LOGIN], C_WHITE, 1);
    for (i = 0; i < entry_length; i++)
        shown[i] = state == SETUP_NAME ? entry[i] : '*';
    shown[i++] = '-';
    shown[i] = 0;
    gfx_rect(56, 62, 208, 15, C_GHOST);
    centered(66, shown, C_YELLOW, 1);
    if (message)
        centered(84, message, C_RED, 1);
    for (i = 0; i < KEY_CELLS; i++) {
        int x = 60 + (i % KEY_COLUMNS) * 20, y = 100 + (i / KEY_COLUMNS) * 20;
        uint8_t color = i == cursor ? C_YELLOW : C_GRAY;
        char one[2] = {i < KEY_DELETE ? keys[i] : 0, 0};

        if (i == cursor)
            gfx_rect(x + 2, y - 4, 16, 15, C_GHOST);
        if (i == KEY_DELETE)
            gfx_text(x + 1, y, "DEL", color, 1);
        else if (i == KEY_OK)
            gfx_text(x + 4, y, "OK", color, 1);
        else
            gfx_text(x + 7, y, one, color, 1);
    }
    centered(196, "TYPE, OR USE ARROWS AND SPACE", C_DIM, 1);
    centered(208, "ENTER: OK   BACKSPACE: DELETE", C_DIM, 1);
    if (state == SETUP_NAME)
        centered(220, has_account ? "ESC: CANCEL" : "ESC: SKIP", C_DIM, 1);
    else if (state != LOGIN)
        centered(220, "ESC: BACK", C_DIM, 1);
}

static int home_items(void)
{
    return secret ? 4 : has_account ? 3 : 2;
}

static void draw_home(void)
{
    static const char *const items[] = {"GAMES", "NEW ACCOUNT", "LOCK", "TERMINAL"};
    char hello[NAME_LIMIT + 8] = "HELLO, ";
    const char *name = account_name();
    int at = 7;

    draw_header();
    while (*name && at < NAME_LIMIT + 7)
        hello[at++] = *name++;
    hello[at] = 0;
    centered(52, hello, C_WHITE, 1);
    if (notice_frames)
        centered(70, notice, C_GREEN, 1);
    for (int i = 0; i < home_items(); i++) {
        int y = 96 + i * 28;

        if (i == choice)
            gfx_rect(80, y - 7, 160, 21, C_GHOST);
        centered(y, items[i], i == choice ? C_YELLOW : C_GRAY, 1);
    }
    gfx_text(250, 208, "VOL", C_DIM, 1);
    gfx_number(274, 208, sound_level(), C_WHITE);
    centered(222, "ARROWS: MOVE   ENTER: OPEN   -/+: VOLUME", C_DIM, 1);
}

static void open_entry(int next)
{
    state = next;
    entry_length = 0;
    entry[0] = 0;
    cursor = 0;
    message = 0;
}

static void open_home(void)
{
    sound_stop();
    state = HOME;
    choice = 0;
}

static void submit(void)
{
    if (state == LOGIN) {
        if (account_check(entry)) {
            open_home();
        } else {
            open_entry(LOGIN);
            message = "WRONG PASSWORD";
        }
    } else if (state == SETUP_NAME) {
        if (!entry_length) {
            message = "TYPE A NAME FIRST";
            return;
        }
        for (int i = 0; i <= entry_length; i++)
            new_name[i] = entry[i];
        open_entry(SETUP_PASSWORD);
    } else if (state == SETUP_PASSWORD) {
        if (entry_length < PASSWORD_MINIMUM) {
            message = "USE AT LEAST 4 CHARACTERS";
            return;
        }
        for (int i = 0; i <= entry_length; i++)
            new_password[i] = entry[i];
        open_entry(SETUP_CONFIRM);
    } else {
        int i = 0;

        while (entry[i] && entry[i] == new_password[i])
            i++;
        if (entry[i] != new_password[i]) {
            open_entry(SETUP_PASSWORD);
            message = "PASSWORDS DID NOT MATCH";
            return;
        }
        notice = account_create(new_name, entry, (uint32_t)hal_micros())
                     ? "ACCOUNT SAVED" : "NOT SAVED: LASTS UNTIL RESTART";
        notice_frames = 240;
        has_account = 1;
        check_secret();
        for (i = 0; i <= PASSWORD_LIMIT; i++)
            new_password[i] = entry[i] = 0;
        open_home();
    }
}

static void step_entry(void)
{
    int rows = (KEY_CELLS + KEY_COLUMNS - 1) / KEY_COLUMNS;

    if (hit(KEY_LEFT))
        cursor = (cursor + KEY_CELLS - 1) % KEY_CELLS;
    if (hit(KEY_RIGHT))
        cursor = (cursor + 1) % KEY_CELLS;
    if (hit(KEY_UP))
        cursor = cursor >= KEY_COLUMNS ? cursor - KEY_COLUMNS : cursor + KEY_COLUMNS * (rows - 1);
    if (hit(KEY_DOWN))
        cursor = cursor + KEY_COLUMNS < KEY_CELLS ? cursor + KEY_COLUMNS : cursor % KEY_COLUMNS;
    if (cursor >= KEY_CELLS)
        cursor = KEY_CELLS - 1;
    if (hit(KEY_B))
        type_text('\b');
    if (hit(KEY_BACK)) {
        if (state == SETUP_NAME)
            open_home();
        else if (state != LOGIN)
            open_entry(state - 1);
    } else if (hit(KEY_START) || (hit(KEY_A) && cursor == KEY_OK)) {
        submit();
    } else if (hit(KEY_A)) {
        type_text(cursor == KEY_DELETE ? '\b' : keys[cursor]);
    }
    if (typing())
        draw_entry();
    else
        draw_home();
}

static const uint8_t *image;
static size_t image_size;
static int drive, installed;

static void leave_installer(void)
{
    open_entry(has_account ? LOGIN : SETUP_NAME);
    draw_entry();
}

static void drive_line(int y, int index, uint8_t color)
{
    const char *model = hal_disk_name(index);
    char name[29];
    int i;

    for (i = 0; i < 28 && model[i]; i++)
        name[i] = model[i] >= 'a' && model[i] <= 'z' ? (char)(model[i] - 32) : model[i];
    name[i] = 0;
    gfx_text(34, y, name, color, 1);
    gfx_number(226, y, (int32_t)(hal_disk_sectors(index) * 512 / 1000000000u), color);
    gfx_text(268, y, "GB", color, 1);
}

static void draw_drives(void)
{
    int count = hal_disk_count();

    draw_header();
    centered(52, "INSTALL TO WHICH DRIVE?", C_WHITE, 1);
    if (!count) {
        centered(96, "NO SATA OR NVME DRIVE FOUND", C_RED, 1);
        centered(112, "SET THE BIOS DISK MODE TO AHCI", C_GRAY, 1);
    }
    for (int i = 0; i < count && i < 8; i++) {
        int y = 76 + i * 16;

        if (i == drive)
            gfx_rect(30, y - 4, 260, 15, C_GHOST);
        drive_line(y, i, i == drive ? C_YELLOW : C_GRAY);
    }
    if (message)
        centered(208, message, C_RED, 1);
    centered(222, "ENTER: CHOOSE   ESC: DO NOT INSTALL", C_DIM, 1);
}

static void draw_erase(void)
{
    char shown[PASSWORD_LIMIT + 2];
    int i;

    draw_header();
    centered(56, "EVERYTHING ON THIS DRIVE WILL BE LOST", C_RED, 1);
    drive_line(80, drive, C_WHITE);
    centered(112, "TYPE ERASE AND PRESS ENTER", C_WHITE, 1);
    for (i = 0; i < entry_length; i++)
        shown[i] = entry[i];
    shown[i++] = '-';
    shown[i] = 0;
    gfx_rect(56, 128, 208, 15, C_GHOST);
    centered(132, shown, C_YELLOW, 1);
    centered(222, "ESC: BACK", C_DIM, 1);
}

static void show_progress(int percent)
{
    draw_header();
    centered(80, "INSTALLING. DO NOT TURN OFF.", C_WHITE, 1);
    gfx_rect(58, 108, 204, 16, C_GRAY);
    gfx_rect(60, 110, 200, 12, C_BG);
    gfx_rect(60, 110, percent * 2, 12, C_GREEN);
    gfx_number(150, 136, percent, C_YELLOW);
    gfx_present();
}

static void erase_and_install(void)
{
    static const char word[] = "ERASE";
    int i = 0;

    while (word[i] && entry[i] == word[i])
        i++;
    if (word[i] || entry[i]) {
        open_entry(CONFIRM_ERASE);
        return;
    }
    show_progress(0);
    installed = install_run(drive, image, image_size, show_progress);
    state = INSTALLED;
    draw_header();
    centered(92, installed ? "INSTALLED" : "INSTALL FAILED", installed ? C_GREEN : C_RED, 2);
    centered(128, installed ? "REMOVE THE USB AND RESTART" : "THE DRIVE MAY BE HALF WRITTEN", C_WHITE, 1);
    if (!installed)
        centered(144, "RESTART AND TRY AGAIN", C_WHITE, 1);
}

static void step_drives(void)
{
    int count = hal_disk_count() < 8 ? hal_disk_count() : 8;

    if (count && hit(KEY_UP))
        drive = (drive + count - 1) % count;
    if (count && hit(KEY_DOWN))
        drive = (drive + 1) % count;
    if (hit(KEY_UP) || hit(KEY_DOWN))
        message = 0;
    if (hit(KEY_BACK)) {
        leave_installer();
        return;
    }
    if (count && hit(KEY_START)) {
        if (install_fits(drive, image_size)) {
            open_entry(CONFIRM_ERASE);
            draw_erase();
            return;
        }
        message = "THAT DRIVE IS TOO SMALL";
    }
    draw_drives();
}

static void step_erase(void)
{
    if (hit(KEY_BACK)) {
        state = PICK_DRIVE;
        message = 0;
        draw_drives();
        return;
    }
    if (hit(KEY_START))
        erase_and_install();
    if (state == CONFIRM_ERASE)
        draw_erase();
}

static void step_home(void)
{
    if (hit(KEY_UP))
        choice = (choice + home_items() - 1) % home_items();
    if (hit(KEY_DOWN))
        choice = (choice + 1) % home_items();
    if (notice_frames)
        notice_frames--;
    if (hit(KEY_START) || hit(KEY_A)) {
        notice_frames = 0;
        if (choice == 0) {
            state = MENU;
        } else if (choice == 1) {
            open_entry(SETUP_NAME);
            draw_entry();
            return;
        } else if (choice == 2) {
            open_entry(LOGIN);
            draw_entry();
            return;
        } else {
            state = TERMINAL;
            terminal_open();
            return;
        }
    }
    draw_home();
}

static void draw_menu(void)
{
    gfx_clear(C_BG);
    gfx_text(79, 18, "BRICKY OS", C_YELLOW, 3);
    gfx_text(244, 32, "1.5", C_DIM, 1);
    if (notice_frames) {
        int length = 0;
        while (notice[length])
            length++;
        gfx_text((GFX_W - 6 * length) / 2, 46, notice, C_GREEN, 1);
    } else {
        gfx_text(97, 46, "CARTRIDGE SELECT", C_DIM, 1);
    }
    if (!menu_count)
        gfx_text(61, 110, "NO .BRICK FILES IN /GAMES", C_RED, 1);
    if (selected < top)
        top = selected;
    if (selected >= top + VISIBLE)
        top = selected - VISIBLE + 1;
    for (int i = top; i < menu_count && i < top + VISIBLE; i++) {
        int y = 66 + (i - top) * 18;
        uint8_t color = i == selected ? C_WHITE : C_GRAY;
        int cart = order[i];
        if (i == selected) {
            gfx_rect(56, y - 4, 208, 15, C_GHOST);
            gfx_rect(62, y, 7, 7, C_YELLOW);
        }
        gfx_text(78, y, carts[cart].head->title, color, 1);
        if (starred[cart])
            gfx_text(204, y, "*", C_YELLOW, 1);
        if (best[cart] > 0)
            gfx_number(216, y, best[cart], C_GREEN);
    }
    if (menu_count) {
        int digits = 1;
        for (int n = selected + 1; n >= 10; n /= 10)
            digits++;
        gfx_number(150 - 6 * digits, 208, selected + 1, C_WHITE);
        gfx_text(154, 208, "OF", C_DIM, 1);
        gfx_number(170, 208, menu_count, C_WHITE);
    }
    gfx_text(250, 208, "VOL", C_DIM, 1);
    gfx_number(274, 208, sound_level(), C_WHITE);
    gfx_text(28, 218, "ARROWS: MOVE   ENTER/SPACE: PLAY   ESC: BACK", C_DIM, 1);
    gfx_text(52, 228, "F: FAVORITE   P: PAUSE   -/+: VOLUME", C_DIM, 1);
}

static void sort_menu(void)
{
    int at = 0;

    for (int i = 0; i < cart_count; i++)
        starred[i] = (uint8_t)favorites_has(files[i]);
    for (int wanted = 1; wanted >= 0; wanted--)
        for (int i = 0; i < cart_count; i++)
            if (starred[i] == wanted && !terminal_hidden(files[i]))
                order[at++] = i;
    menu_count = at;
}

static void toggle_favorite(void)
{
    static const char *const messages[] = {
        "SAVED", "NOT SAVED: CANNOT WRITE THIS DISK", "NOT SAVED: NO FAVORITES.TXT", "FAVORITES.TXT IS FULL"
    };
    int cart = order[selected];

    notice = messages[favorites_toggle(files[cart])];
    notice_frames = 150;
    sort_menu();
    for (int i = 0; i < menu_count; i++)
        if (order[i] == cart)
            selected = i;
}

static void start_game(int cart)
{
    playing = cart;
    vm_reset(&vm, &carts[cart], (uint32_t)hal_micros());
    sound_stop();
    gfx_clear(C_BG);
    state = PLAY;
}

static void to_menu(void)
{
    sound_stop();
    if (from_terminal) {
        state = TERMINAL;
        terminal_draw();
        return;
    }
    state = MENU;
    draw_menu();
}

static void step_terminal(void)
{
    int cart = 0;

    if (hit(KEY_UP))
        terminal_history(-1);
    if (hit(KEY_DOWN))
        terminal_history(1);
    if (hit(KEY_BACK)) {
        open_home();
        draw_home();
        return;
    }
    if (hit(KEY_START)) {
        switch (terminal_enter(&cart)) {
        case TERMINAL_EXIT:
            open_home();
            draw_home();
            return;
        case TERMINAL_RUN:
            from_terminal = 1;
            start_game(cart);
            return;
        case TERMINAL_SORT:
            sort_menu();
            selected = 0;
            top = 0;
            break;
        }
    }
    terminal_draw();
}

static void banner(const char *title, const char *hint, int x_title, int x_hint)
{
    gfx_rect(40, 88, 240, 64, C_GRAY);
    gfx_rect(42, 90, 236, 60, C_BG);
    gfx_text(x_title, 102, title, C_YELLOW, 2);
    gfx_text(x_hint, 132, hint, C_WHITE, 1);
}

static void pause_banner(void)
{
    banner("PAUSED", "P: RESUME   ESC: MENU", 124, 97);
    gfx_text(136, 142, "VOL", C_DIM, 1);
    gfx_number(160, 142, sound_level(), C_WHITE);
}

static void change_volume(void)
{
    int change = (hit(KEY_VOLUME_UP) - hit(KEY_VOLUME_DOWN)) * VOLUME_STEP;

    if (!change)
        return;
    sound_volume(change);
    if (state == PAUSED) {
        pause_banner();
        return;
    }
    sound_beep(880, 60);
}

static void step(void)
{
    if (state == INSTALLED)
        return;
    if (state == PICK_DRIVE) {
        step_drives();
        return;
    }
    if (state == CONFIRM_ERASE) {
        step_erase();
        return;
    }
    if (state == TERMINAL) {
        step_terminal();
        return;
    }
    change_volume();
    if (typing()) {
        step_entry();
        return;
    }
    if (state == HOME) {
        step_home();
        return;
    }
    if (state == MENU) {
        if (hit(KEY_BACK)) {
            open_home();
            draw_home();
            return;
        }
        if (menu_count && hit(KEY_UP))
            selected = (selected + menu_count - 1) % menu_count;
        if (menu_count && hit(KEY_DOWN))
            selected = (selected + 1) % menu_count;
        if (menu_count && hit(KEY_LEFT))
            selected = selected > VISIBLE ? selected - VISIBLE : 0;
        if (menu_count && hit(KEY_RIGHT))
            selected = selected + VISIBLE < menu_count ? selected + VISIBLE : menu_count - 1;
        if (notice_frames)
            notice_frames--;
        if (menu_count && hit(KEY_FAVORITE))
            toggle_favorite();
        if (menu_count && (hit(KEY_START) || hit(KEY_A))) {
            from_terminal = 0;
            start_game(order[selected]);
        } else {
            draw_menu();
        }
        return;
    }
    if (hit(KEY_BACK)) {
        to_menu();
        return;
    }
    if (state == PLAY) {
        if (hit(KEY_PAUSE)) {
            state = PAUSED;
            sound_pause();
            gfx_save();
            pause_banner();
            return;
        }
        vm.held = held;
        vm.pressed = pressed;
        if (hit(KEY_START))
            vm.pressed |= 1u << KEY_A;
        switch (vm_run(&vm)) {
        case VM_OVER:
            state = OVER;
            if (vm.score > best[playing])
                best[playing] = vm.score;
            sound_stop();
            sound_beep(110, 400);
            banner("GAME OVER", "ENTER: AGAIN   ESC: MENU", 106, 88);
            break;
        case VM_QUIT:
            to_menu();
            break;
        case VM_FAULT:
            state = FAULT;
            sound_stop();
            banner("BAD CART", "ESC: MENU", 112, 133);
            break;
        }
    } else if (state == PAUSED) {
        if (hit(KEY_PAUSE)) {
            state = PLAY;
            gfx_restore();
        }
    } else if (state == OVER && hit(KEY_START)) {
        start_game(playing);
    }
}

void core_main(const HalBlob *blobs, int count)
{
    uint64_t next;

    while (count > 0) {
        carts = hal_alloc((size_t)count * sizeof(*carts));
        best = hal_alloc((size_t)count * sizeof(*best));
        files = hal_alloc((size_t)count * sizeof(*files));
        order = hal_alloc((size_t)count * sizeof(*order));
        starred = hal_alloc((size_t)count * sizeof(*starred));
        if (carts && best && files && order && starred)
            break;
        count /= 2;
    }
    for (int i = 0; i < count; i++)
        best[i] = 0;
    for (int i = 0; i < count; i++)
        if (cart_open(&carts[cart_count], blobs[i].data, blobs[i].size))
            files[cart_count++] = blobs[i].name;

    favorites_load();
    sort_menu();
    gfx_init();
    sound_volume(0);
    has_account = account_load();
    check_secret();
    terminal_init(carts, files, cart_count);
    image = hal_install_image(&image_size);
    if (image) {
        state = PICK_DRIVE;
        draw_drives();
    } else {
        leave_installer();
    }
    next = hal_micros();
    for (;;) {
        pressed = 0;
        read_input();
        step();
        gfx_present();
        if (state != PAUSED)
            sound_update(FRAME_US);
        next += FRAME_US;
        if (hal_micros() > next + 4 * FRAME_US)
            next = hal_micros();
        while (hal_micros() < next)
            hal_idle();
    }
}
