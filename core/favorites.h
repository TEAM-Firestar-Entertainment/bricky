#ifndef FAVORITES_H
#define FAVORITES_H

enum { FAVORITE_SAVED, FAVORITE_UNSAVED, FAVORITE_NO_FILE, FAVORITE_FULL };

void favorites_load(void);
int favorites_has(const char *name);
int favorites_toggle(const char *name);

#endif
