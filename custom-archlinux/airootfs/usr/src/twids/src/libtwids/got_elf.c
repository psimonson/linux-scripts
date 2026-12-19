/*
 * TWIDS - ELF GOT hook engine (x86_64, aarch64, i386, arm).
 *
 * The engine walks every loaded ELF object with dl_iterate_phdr(), parses its
 * dynamic section and rewrites matching .got.plt / .rela.dyn entries so that
 * calls made through the PLT land in a TWIDS wrapper.  Original code pages
 * keep their protection; only the page containing the entry is briefly made
 * writable.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#include "twids/got.h"

#ifndef TWIDS_OS_WINDOWS

#include <dlfcn.h>
#include <errno.h>
#include <elf.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef RTLD_NEXT
# define RTLD_NEXT ((void *)-1l)
#endif

#if defined(__x86_64__)
# define TWIDS_R_JUMP R_X86_64_JUMP_SLOT
# define TWIDS_R_GLOB R_X86_64_GLOB_DAT
# define TWIDS_USE_RELA 1
#elif defined(__aarch64__)
# define TWIDS_R_JUMP R_AARCH64_JUMP_SLOT
# define TWIDS_R_GLOB R_AARCH64_GLOB_DAT
# define TWIDS_USE_RELA 1
#elif defined(__i386__)
# define TWIDS_R_JUMP R_386_JMP_SLOT
# define TWIDS_R_GLOB R_386_GLOB_DAT
# define TWIDS_USE_RELA 0
#elif defined(__arm__)
# define TWIDS_R_JUMP R_ARM_JUMP_SLOT
# define TWIDS_R_GLOB R_ARM_GLOB_DAT
# define TWIDS_USE_RELA 0
#else
# error "twids GOT hooking is not implemented for this architecture"
#endif

#if defined(__LP64__)
# define TWIDS_R_SYM(i) ELF64_R_SYM(i)
# define TWIDS_R_TYPE(i) ELF64_R_TYPE(i)
#else
# define TWIDS_R_SYM(i) ELF32_R_SYM(i)
# define TWIDS_R_TYPE(i) ELF32_R_TYPE(i)
#endif

struct twids_patch_rec {
    void *addr;
    void *old;
    struct twids_hook_target *target;
};

static struct twids_patch_rec *g_recs = NULL;
static int g_nrecs = 0;
static int g_caprecs = 0;
static int g_last_errno = 0;

struct walk_ctx {
    struct twids_hook_target *targets;
    int count;
    int patched_entries;
    int patched_targets;
};

static int page_prot(void *addr)
{
    FILE *fp;
    char line[512];
    unsigned long start;
    unsigned long end;
    char perms[8];
    unsigned long a = (unsigned long)addr;
    int prot = PROT_READ | PROT_WRITE;

    fp = fopen("/proc/self/maps", "r");
    if (fp == NULL) {
        return prot;
    }
    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        if (sscanf(line, "%lx-%lx %7s", &start, &end, perms) == 3) {
            if (a >= start && a < end) {
                prot = 0;
                if (perms[0] == 'r') prot |= PROT_READ;
                if (perms[1] == 'w') prot |= PROT_WRITE;
                if (perms[2] == 'x') prot |= PROT_EXEC;
                break;
            }
        }
    }
    fclose(fp);
    return prot;
}

static int rec_add(void *addr, void *old, struct twids_hook_target *t)
{
    int i;

    for (i = 0; i < g_nrecs; i++) {
        if (g_recs[i].addr == addr) {
            return 0;
        }
    }
    if (g_nrecs >= g_caprecs) {
        int ncap = g_caprecs == 0 ? 128 : g_caprecs * 2;
        struct twids_patch_rec *p;
        p = (struct twids_patch_rec *)realloc(
                g_recs, (size_t)ncap * sizeof(*p));
        if (p == NULL) {
            return -1;
        }
        g_recs = p;
        g_caprecs = ncap;
    }
    g_recs[g_nrecs].addr = addr;
    g_recs[g_nrecs].old = old;
    g_recs[g_nrecs].target = t;
    g_nrecs++;
    return 0;
}

static int write_ptr(void *addr, void *value)
{
    long pagesize = sysconf(_SC_PAGESIZE);
    unsigned long page;
    int orig;
    int rc;

    if (pagesize <= 0) {
        pagesize = 4096;
    }
    page = (unsigned long)addr & ~((unsigned long)pagesize - 1UL);
    orig = page_prot(addr);
    if (mprotect((void *)page, (size_t)pagesize,
                 orig | PROT_READ | PROT_WRITE) != 0) {
        g_last_errno = errno;
        return -1;
    }
    *(void * volatile *)addr = value;
    rc = mprotect((void *)page, (size_t)pagesize, orig);
    if (rc != 0) {
        g_last_errno = errno;
    }
    return rc;
}

static int patch_reloc(void *reloc_table, size_t bytes, int is_rela,
                       ElfW(Addr) base, const ElfW(Sym) *symtab,
                       const char *strtab, struct walk_ctx *ctx)
{
    size_t entsize;
    size_t i;
    size_t n;

    if (reloc_table == NULL || symtab == NULL || strtab == NULL) {
        return 0;
    }
#if TWIDS_USE_RELA
    entsize = sizeof(ElfW(Rela));
    (void)is_rela;
#else
    entsize = is_rela ? sizeof(ElfW(Rela)) : sizeof(ElfW(Rel));
#endif
    if (entsize == 0) {
        return 0;
    }
    n = bytes / entsize;
    for (i = 0; i < n; i++) {
        ElfW(Addr) r_offset;
        ElfW(Xword) r_info;
        unsigned long symidx;
        unsigned int rtype;
        const ElfW(Sym) *sym;
        const char *name;
        void **slot;
        int t;
        void *old;

#if TWIDS_USE_RELA
        {
            const ElfW(Rela) *r = (const ElfW(Rela) *)reloc_table + i;
            r_offset = r->r_offset;
            r_info = r->r_info;
        }
#else
        if (is_rela) {
            const ElfW(Rela) *r = (const ElfW(Rela) *)reloc_table + i;
            r_offset = r->r_offset;
            r_info = r->r_info;
        } else {
            const ElfW(Rel) *r = (const ElfW(Rel) *)reloc_table + i;
            r_offset = r->r_offset;
            r_info = r->r_info;
        }
#endif
        rtype = (unsigned int)TWIDS_R_TYPE(r_info);
        if (rtype != TWIDS_R_JUMP && rtype != TWIDS_R_GLOB) {
            continue;
        }
        symidx = (unsigned long)TWIDS_R_SYM(r_info);
        if (symidx == 0) {
            continue;
        }
        sym = &symtab[symidx];
        if (sym->st_name == 0) {
            continue;
        }
        name = strtab + sym->st_name;
        for (t = 0; t < ctx->count; t++) {
            struct twids_hook_target *tgt = &ctx->targets[t];
            if (strcmp(tgt->name, name) != 0) {
                continue;
            }
            slot = (void **)(base + r_offset);
            old = *slot;
            if (old == tgt->replacement) {
                continue;
            }
            if (rec_add(slot, old, tgt) != 0) {
                return -1;
            }
            if (write_ptr(slot, tgt->replacement) != 0) {
                return -1;
            }
            tgt->patched++;
            ctx->patched_entries++;
            break;
        }
    }
    return 0;
}

static ElfW(Addr) fix_ptr(ElfW(Addr) base, ElfW(Addr) p)
{
    /*
     * Depending on the loader, dynamic tags may contain link-time virtual
     * addresses or already relocated absolute addresses.  A link-time vaddr
     * is always below the load bias of a PIE/shared object.
     */
    if (base != 0 && p < base) {
        return base + p;
    }
    return p;
}

static int patch_object(struct dl_phdr_info *info, size_t size, void *data)
{
    struct walk_ctx *ctx = (struct walk_ctx *)data;
    const ElfW(Phdr) *ph;
    int i;
    const ElfW(Dyn) *dyn = NULL;
    ElfW(Addr) symtab_a = 0;
    ElfW(Addr) strtab_a = 0;
    ElfW(Addr) jmprel_a = 0;
    ElfW(Addr) rela_a = 0;
    ElfW(Addr) rel_a = 0;
    size_t pltrelsz = 0;
    size_t relasz = 0;
    size_t relsz = 0;
    long pltrel = 0;
    const ElfW(Sym) *symtab;
    const char *strtab;
    ElfW(Addr) base = info->dlpi_addr;

    (void)size;
    for (i = 0; i < info->dlpi_phnum; i++) {
        ph = &info->dlpi_phdr[i];
        if (ph->p_type == PT_DYNAMIC) {
            dyn = (const ElfW(Dyn) *)(base + ph->p_vaddr);
            break;
        }
    }
    if (dyn == NULL) {
        return 0;
    }
    for (; dyn->d_tag != DT_NULL; dyn++) {
        switch (dyn->d_tag) {
        case DT_SYMTAB:  symtab_a = fix_ptr(base, dyn->d_un.d_ptr); break;
        case DT_STRTAB:  strtab_a = fix_ptr(base, dyn->d_un.d_ptr); break;
        case DT_JMPREL:  jmprel_a = fix_ptr(base, dyn->d_un.d_ptr); break;
        case DT_RELA:    rela_a = fix_ptr(base, dyn->d_un.d_ptr); break;
        case DT_REL:     rel_a = fix_ptr(base, dyn->d_un.d_ptr); break;
        case DT_PLTRELSZ: pltrelsz = (size_t)dyn->d_un.d_val; break;
        case DT_RELASZ:   relasz = (size_t)dyn->d_un.d_val; break;
        case DT_RELSZ:    relsz = (size_t)dyn->d_un.d_val; break;
        case DT_PLTREL:   pltrel = (long)dyn->d_un.d_val; break;
        default: break;
        }
    }
    if (symtab_a == 0 || strtab_a == 0) {
        return 0;
    }
    symtab = (const ElfW(Sym) *)symtab_a;
    strtab = (const char *)strtab_a;

    if (jmprel_a != 0 && pltrelsz != 0) {
        int is_rela =
#if TWIDS_USE_RELA
            1;
#else
            pltrel == DT_RELA;
#endif
        (void)pltrel;
        if (patch_reloc((void *)jmprel_a, pltrelsz, is_rela, base,
                        symtab, strtab, ctx) != 0) {
            return 1;
        }
    }
    if (rela_a != 0 && relasz != 0) {
        if (patch_reloc((void *)rela_a, relasz, 1, base,
                        symtab, strtab, ctx) != 0) {
            return 1;
        }
    }
    if (rel_a != 0 && relsz != 0) {
        if (patch_reloc((void *)rel_a, relsz, 0, base,
                        symtab, strtab, ctx) != 0) {
            return 1;
        }
    }
    return 0;
}

int twids_hook_install(struct twids_hook_target *targets, int count,
                       char *err, size_t errlen)
{
    struct walk_ctx ctx;
    int i;
    int rc;

    if (targets == NULL || count <= 0) {
        twids_strlcpy(err, "no hook targets", errlen);
        return 0;
    }
    for (i = 0; i < count; i++) {
        targets[i].patched = 0;
        if (targets[i].original == NULL) {
            /* Callers such as the preloaded hook library may have resolved
             * the originals already (RTLD_NEXT is relative to the caller). */
            targets[i].original = dlsym(RTLD_NEXT, targets[i].name);
        }
        /* Optional symbols (X11, Wayland, ...) may not be loaded. */
    }
    ctx.targets = targets;
    ctx.count = count;
    ctx.patched_entries = 0;
    ctx.patched_targets = 0;
    g_last_errno = 0;
    rc = dl_iterate_phdr(patch_object, &ctx);
    if (rc != 0) {
        twids_snprintf(err, errlen, "GOT write failed: %s (errno %d)",
                       strerror(g_last_errno), g_last_errno);
        return -1;
    }
    if (ctx.patched_entries == 0) {
        twids_strlcpy(err, "no matching GOT entries found", errlen);
        return -1;
    }
    for (i = 0; i < count; i++) {
        if (targets[i].patched > 0) {
            ctx.patched_targets++;
        }
    }
    return ctx.patched_targets;
}

int twids_hook_uninstall(struct twids_hook_target *targets, int count,
                         char *err, size_t errlen)
{
    int i;
    int j;
    int w = 0;
    int restored = 0;

    (void)count;
    if (!twids_hook_supported()) {
        twids_strlcpy(err, "not supported", errlen);
        return -1;
    }
    for (i = 0; i < g_nrecs; i++) {
        int match = 0;
        for (j = 0; j < count; j++) {
            if (g_recs[i].target == &targets[j]) {
                match = 1;
                break;
            }
        }
        if (match) {
            if (write_ptr(g_recs[i].addr, g_recs[i].old) != 0) {
                twids_snprintf(err, errlen, "cannot restore GOT entry: %s",
                               strerror(g_last_errno));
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

static long fake_getpid(void)
{
    return 4242;
}

int twids_hook_self_test(char *err, size_t errlen)
{
    struct twids_hook_target t;
    long before;
    long during;
    long after;
    union {
        long (*f)(void);
        void *p;
    } cvt;

    if (!twids_hook_supported()) {
        twids_strlcpy(err, "GOT hooking not supported on this architecture",
                      errlen);
        return -1;
    }
    before = twids_getpid();
    memset(&t, 0, sizeof(t));
    t.name = "getpid";
    cvt.f = fake_getpid;
    t.replacement = cvt.p;
    if (twids_hook_install(&t, 1, err, errlen) < 0) {
        return -1;
    }
    during = (long)getpid();
    if (twids_hook_uninstall(&t, 1, err, errlen) < 0) {
        return -1;
    }
    after = (long)getpid();
    if (during != 4242 || after != before) {
        twids_snprintf(err, errlen,
                       "GOT self-test mismatch (before=%ld during=%ld after=%ld)",
                       before, during, after);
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
#if defined(__x86_64__)
    return "ELF-GOT/x86_64";
#elif defined(__aarch64__)
    return "ELF-GOT/aarch64";
#elif defined(__i386__)
    return "ELF-GOT/i386";
#elif defined(__arm__)
    return "ELF-GOT/arm";
#else
    return "ELF-GOT/unknown";
#endif
}

#endif /* !TWIDS_OS_WINDOWS */
