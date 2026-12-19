/*
 * TWIDS - GOT (ELF) / IAT (PE) hook engine.
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_GOT_H
#define TWIDS_GOT_H

#include "twids/platform.h"

struct twids_hook_target {
    const char *name;
    void       *replacement;
    void       *original;       /* filled in by the engine */
    int         patched;        /* number of call sites patched */
};

int  twids_hook_install(struct twids_hook_target *targets, int count,
                        char *err, size_t errlen);
int  twids_hook_uninstall(struct twids_hook_target *targets, int count,
                          char *err, size_t errlen);
int  twids_hook_self_test(char *err, size_t errlen);
int  twids_hook_supported(void);
const char *twids_hook_engine_name(void);

#endif /* TWIDS_GOT_H */
