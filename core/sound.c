#include "sound.h"
#include "hal.h"

static const BrickNote *track;
static uint32_t length, position, note_left, beep_left, beep_freq;
static int volume = VOLUME_START;

void sound_music(const BrickNote *notes, uint32_t count)
{
    track = notes;
    length = count;
    position = 0;
    note_left = count ? notes[0].ms * 1000u : 0;
}

int sound_level(void)
{
    return volume;
}

void sound_volume(int change)
{
    volume += change;
    if (volume < 0)
        volume = 0;
    if (volume > VOLUME_MAX)
        volume = VOLUME_MAX;
    hal_volume(volume);
}

void sound_beep(uint32_t freq, uint32_t ms)
{
    beep_freq = freq;
    beep_left = (ms > 2000 ? 2000 : ms) * 1000u;
}

void sound_stop(void)
{
    sound_music(0, 0);
    beep_left = 0;
    hal_tone(0);
}

void sound_pause(void)
{
    hal_tone(0);
}

void sound_update(uint32_t elapsed_us)
{
    uint32_t freq = 0;

    if (length) {
        uint32_t left = elapsed_us, empty = 0;

        while (left >= note_left && empty < length) {
            left -= note_left;
            position = (position + 1) % length;
            note_left = track[position].ms * 1000u;
            empty = note_left ? 0 : empty + 1;
        }
        if (note_left > left) {
            note_left -= left;
            freq = track[position].freq;
        }
    }
    if (beep_left) {
        freq = beep_freq;
        beep_left = beep_left > elapsed_us ? beep_left - elapsed_us : 0;
    }
    hal_tone(volume ? freq : 0);
}
