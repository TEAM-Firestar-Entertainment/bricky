#ifndef SOUND_H
#define SOUND_H

#include "brick.h"

#define VOLUME_START 10
#define VOLUME_MAX 50
#define VOLUME_STEP 5

void sound_music(const BrickNote *notes, uint32_t count);
void sound_volume(int change);
int sound_level(void);
void sound_beep(uint32_t freq, uint32_t ms);
void sound_stop(void);
void sound_pause(void);
void sound_update(uint32_t elapsed_us);

#endif
