#ifndef ACCOUNT_H
#define ACCOUNT_H

#include <stdint.h>

#define NAME_LIMIT 12
#define PASSWORD_LIMIT 16
#define PASSWORD_MINIMUM 4

int account_load(void);
const char *account_name(void);
int account_check(const char *password);
int account_create(const char *name, const char *password, uint32_t salt);

#endif
