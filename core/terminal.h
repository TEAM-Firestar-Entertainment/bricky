#ifndef TERMINAL_H
#define TERMINAL_H

#include "vm.h"

enum { TERMINAL_STAY, TERMINAL_EXIT, TERMINAL_RUN, TERMINAL_SORT };

void terminal_init(const Cart *carts, const char **files, int count);
void terminal_open(void);
void terminal_draw(void);
void terminal_type(char c);
void terminal_history(int step);
int terminal_enter(int *cart);
int terminal_hidden(const char *file);

#endif
