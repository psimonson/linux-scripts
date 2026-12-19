/*
 * TWIDS - Windows Import Address Table hook engine.
 *
 * Walks the import directory of every module loaded in the current process
 * and redirects matching IAT slots to TWIDS wrappers.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/got.h"

#ifdef TWIDS_OS_WINDOWS

#include <psapi.h>
#include <stdlib.h>
#include <string.h>

struct twids_patch_rec {
    void **slot;
    void *old;
    struct twids_hook_target *target;
};

static struct twids_patch_rec *g_recs = NULL;
static int g_nrecs = 0;
static int g_caprecs = 0;

static int rec_add(void **slot, void *old, struct twids_hook_target *t)
{
    int i;

    for (i = 0; i < g_nrecs; i++) {
        if (g_recs[i].slot == slot) {
            return 0;
        }
    }
    if (g_nrecs >= g_caprecs) {
        int ncap = g_caprecs == 0 ? 128 : g_caprecs * 2;
        struct twids_patch_rec *p;
        p = (struct twids_patch_rec *)realloc(g_recs,
                                              (size_t)ncap * sizeof(*p));
        if (p == NULL) {
            return -1;
        }
        g_recs = p;
        g_caprecs = ncap;
    }
    g_recs[g_nrecs].slot = slot;
    g_recs[g_nrecs].old = old;
    g_recs[g_nrecs].target = t;
    g_nrecs++;
    return 0;
}

static int write_slot(void **slot, void *value)
{
    DWORD old_prot = 0;
    SIZE_T size = sizeof(void *);
    void *page = (void *)((ULONG_PTR)slot & ~(ULONG_PTR)4095);

    if (!VirtualProtect(page, 4096, PAGE_READWRITE, &old_prot)) {
        return -1;
    }
    *slot = value;
    VirtualProtect(page, 4096, old_prot, &old_prot);
    (void)size;
    return 0;
}

static HMODULE self_module(void)
{
    HMODULE h = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&self_module, &h);
    return h;
}

static int patch_module(HMODULE base, struct twids_hook_target *targets,
                        int count, int *entries, int *targets_hit)
{
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS *nt;
    IMAGE_DATA_DIRECTORY *dir;
    IMAGE_IMPORT_DESCRIPTOR *desc;

    if (base == NULL) {
        return 0;
    }
    dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    nt = (IMAGE_NT_HEADERS *)((BYTE *)base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }
    dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir->VirtualAddress == 0 || dir->Size == 0) {
        return 0;
    }
    desc = (IMAGE_IMPORT_DESCRIPTOR *)((BYTE *)base + dir->VirtualAddress);
    for (; desc->Name != 0; desc++) {
        const char *dll = (const char *)((BYTE *)base + desc->Name);
        HMODULE imp = GetModuleHandleA(dll);
        IMAGE_THUNK_DATA *oft;
        IMAGE_THUNK_DATA *ft;
        int idx;

        if (imp == NULL) {
            continue;
        }
        oft = desc->OriginalFirstThunk != 0
              ? (IMAGE_THUNK_DATA *)((BYTE *)base + desc->OriginalFirstThunk)
              : (IMAGE_THUNK_DATA *)((BYTE *)base + desc->FirstThunk);
        ft = (IMAGE_THUNK_DATA *)((BYTE *)base + desc->FirstThunk);
        for (idx = 0; oft[idx].u1.AddressOfData != 0; idx++) {
            const char *name;
            int t;

            if (IMAGE_SNAP_BY_ORDINAL(oft[idx].u1.Ordinal)) {
                continue;
            }
            name = (const char *)((BYTE *)base +
                    (oft[idx].u1.AddressOfData & 0x7fffffffUL) + 2);
            for (t = 0; t < count; t++) {
                struct twids_hook_target *tgt = &targets[t];
                void **slot;
                void *old;
                void *orig;
                if (strcmp(tgt->name, name) != 0) {
                    continue;
                }
                slot = (void **)&ft[idx].u1.Function;
                old = *slot;
                if (old == tgt->replacement) {
                    continue;
                }
                if (rec_add(slot, old, tgt) != 0) {
                    return -1;
                }
                if (write_slot(slot, tgt->replacement) != 0) {
                    return -1;
                }
                if (tgt->original == NULL) {
                    orig = (void *)GetProcAddress(imp, name);
                    if (orig == NULL) {
                        orig = old;
                    }
                    tgt->original = orig;
                }
                tgt->patched++;
                (*entries)++;
                (*targets_hit)++;
                break;
            }
        }
    }
    return 0;
}

int twids_hook_install(struct twids_hook_target *targets, int count,
                       char *err, size_t errlen)
{
    HMODULE mods[512];
    HMODULE self;
    DWORD needed = 0;
    DWORD n;
    DWORD i;
    int entries = 0;
    int targets_hit = 0;

    if (targets == NULL || count <= 0) {
        twids_strlcpy(err, "no hook targets", errlen);
        return 0;
    }
    for (i = 0; (int)i < count; i++) {
        targets[i].patched = 0;
        targets[i].original = NULL;
    }
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        twids_snprintf(err, errlen, "EnumProcessModules: %lu",
                       (unsigned long)GetLastError());
        return -1;
    }
    self = self_module();
    n = needed / (DWORD)sizeof(HMODULE);
    if (n > (DWORD)(sizeof(mods) / sizeof(mods[0]))) {
        n = (DWORD)(sizeof(mods) / sizeof(mods[0]));
    }
    for (i = 0; i < n; i++) {
        if (mods[i] == self) {
            continue;
        }
        if (patch_module(mods[i], targets, count, &entries, &targets_hit) != 0) {
            twids_strlcpy(err, "IAT patch failed", errlen);
            return -1;
        }
    }
    if (entries == 0) {
        twids_strlcpy(err, "no matching IAT entries found", errlen);
        return -1;
    }
    return targets_hit;
}

int twids_hook_uninstall(struct twids_hook_target *targets, int count,
                         char *err, size_t errlen)
{
    int i;
    int j;
    int w = 0;
    int restored = 0;

    for (i = 0; i < g_nrecs; i++) {
        int match = 0;
        for (j = 0; j < count; j++) {
            if (g_recs[i].target == &targets[j]) {
                match = 1;
                break;
            }
        }
        if (match) {
            if (write_slot(g_recs[i].slot, g_recs[i].old) != 0) {
                twids_strlcpy(err, "cannot restore IAT slot", errlen);
                return -1;
            }
            restored++;
        } else {
            if (w != i) {
                g_recs[w] = g_recs[i];
            }
            w++;
        }
    }
    g_nrecs = w;
    for (j = 0; j < count; j++) {
        targets[j].patched = 0;
        targets[j].original = NULL;
    }
    return restored;
}

int twids_hook_self_test(char *err, size_t errlen)
{
    HMODULE mods[8];
    DWORD needed = 0;

    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        twids_snprintf(err, errlen, "IAT engine unavailable: %lu",
                       (unsigned long)GetLastError());
        return -1;
    }
    return 0;
}

int twids_hook_supported(void)
{
    return 1;
}

const char *twids_hook_engine_name(void)
{
    return "PE-IAT/x86";
}

#endif /* TWIDS_OS_WINDOWS */
