/* hazeyloader: adds cars to the game, in memory only (offline play). The game's files are never written.
 * A shortened version of s21carloader 1.3 by S21 (https://github.com/Parricidium/s21carloader): the read hook, the
 * patch format, the checks and the builder are S21's. Changed: works from <launcher>\\plugins too, stays out when
 * s21carloader or LNcarLoader is there, gives added cars the sound of their donor and a line in VISE's menu, and the parts made for S21's own cars are left out.
 *
 * Build: gcc -O2 -Wall -Wextra -shared -static -s -o hazeyloader.dll hazeyloader.c -luser32 -lpsapi
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <psapi.h>
#include <winternl.h>

#define MAX_PATCHES 64
#define MAX_PARTS 2048
#define NEEDS_UNSIGNED 1u

typedef struct {
    wchar_t name[64];
    uint64_t archive_size;
    uint32_t flags;
    int first, count;
    volatile LONG state; /* 0 not checked yet, 1 in use, 2 refused */
} Patch;

typedef struct {
    Patch *patch;
    uint64_t offset, old_length, new_length;
    uint32_t start_count; /* 0: replaced in place, for any read */
    const uint8_t *starts, *old_bytes, *new_bytes;
    volatile LONG hits;
} Part;

typedef NTSTATUS(NTAPI *ReadFn)(HANDLE, HANDLE, PIO_APC_ROUTINE, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG,
                                PLARGE_INTEGER, PULONG);

static Patch g_patches[MAX_PATCHES];
static Part g_parts[MAX_PARTS];
static int g_patch_count, g_count;
static uint64_t g_first = UINT64_MAX, g_last;
static ReadFn g_read;
static FILE *g_log;
static CRITICAL_SECTION g_lock;
static volatile LONG g_unsigned_ok, g_pending;

static void say(const char *fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_lock);
    va_list ap;
    SYSTEMTIME now;
    GetLocalTime(&now); /* the clock: to match a line with what was seen in the game */
    fprintf(g_log, "%02u:%02u:%02u.%03u ", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
    LeaveCriticalSection(&g_lock);
}

/* ---- the swap ---- */

static int holds_original(HANDLE own, const Part *r) {
    uint8_t *now = malloc(r->old_length);
    uint64_t done = 0;
    while (now && done < r->old_length) {
        IO_STATUS_BLOCK io = {0};
        LARGE_INTEGER at;
        at.QuadPart = (LONGLONG)(r->offset + done);
        /* the real function: this handle is synchronous, and these bytes must not be swapped */
        NTSTATUS s = g_read(own, NULL, NULL, NULL, &io, now + done, (ULONG)(r->old_length - done), &at, NULL);
        if (s != 0 || !io.Information) break;
        done += io.Information;
    }
    int same = now && done == r->old_length && memcmp(now, r->old_bytes, r->old_length) == 0;
    free(now);
    return same;
}

/* Whether the patch may be used on this archive; decided once. */
static int usable(HANDLE file, Patch *p) {
    if (p->state) return p->state == 1;
    EnterCriticalSection(&g_lock);
    if (!p->state) {
        const char *why = NULL;
        if ((p->flags & NEEDS_UNSIGNED) && !g_unsigned_ok) why = "the signature check is still on";
        HANDLE own = why ? INVALID_HANDLE_VALUE : ReOpenFile(file, GENERIC_READ, FILE_SHARE_READ, 0);
        if (!why && own == INVALID_HANDLE_VALUE) why = "the archive cannot be checked";
        for (int i = p->first; !why && i < p->first + p->count; i++)
            if (!holds_original(own, &g_parts[i])) why = "not the expected bytes (other game version?)";
        if (own != INVALID_HANDLE_VALUE) CloseHandle(own);
        InterlockedExchange(&p->state, why ? 2 : 1);
        if (why) say("%ls: %s, the original stays", p->name, why);
        else say("%ls: archive checked, in use", p->name);
    }
    LeaveCriticalSection(&g_lock);
    return p->state == 1;
}

static int starts_at(const Part *r, uint64_t at) {
    /* a read that goes on inside an entry which was replaced where it stood (an added one has 16 old bytes) */
    if (r->old_length > 16 && at > r->offset && at < r->offset + r->old_length) return 1;
    for (uint32_t i = 0; i < r->start_count; i++) {
        uint64_t s;
        memcpy(&s, r->starts + 8 * i, 8);
        if (s == at) return 1;
    }
    return 0;
}

static void swap(HANDLE file, uint8_t *buffer, uint64_t at, uint64_t got) {
    LARGE_INTEGER size;
    size.QuadPart = -1;
    for (int i = 0; i < g_count; i++) {
        Part *r = &g_parts[i];
        uint64_t from = at > r->offset ? at : r->offset;
        uint64_t to = at + got < r->offset + r->new_length ? at + got : r->offset + r->new_length;
        if (from >= to || (r->start_count && !starts_at(r, at))) continue;
        if (size.QuadPart < 0 && !GetFileSizeEx(file, &size)) return;
        if ((uint64_t)size.QuadPart != r->patch->archive_size || !usable(file, r->patch)) continue;
        memcpy(buffer + (from - at), r->new_bytes + (from - r->offset), to - from);
        if (InterlockedIncrement(&r->hits) <= (wcsstr(r->patch->name, L"livree") ? 400 : 8))
            say("%ls: part %d given (%llu bytes at +%llu)", r->patch->name, i - r->patch->first,
                (unsigned long long)(to - from), (unsigned long long)(from - r->offset));
    }
}

static NTSTATUS NTAPI read_hook(HANDLE file, HANDLE event, PIO_APC_ROUTINE apc, PVOID ctx, PIO_STATUS_BLOCK io,
                                PVOID buffer, ULONG length, PLARGE_INTEGER offset, PULONG key) {
    /* copied before the call: the caller may reuse it. Without one, the file's own position is used */
    int64_t at = offset ? offset->QuadPart : -1;
    NTSTATUS status = g_read(file, event, apc, ctx, io, buffer, length, offset, key);
    if (status == 0x103 && at >= 0 && (uint64_t)at < g_last && (uint64_t)at + length > g_first) {
        LARGE_INTEGER size; /* still under way: its bytes cannot be swapped here */
        DWORD error = GetLastError();
        if (GetFileSizeEx(file, &size) && (uint64_t)size.QuadPart == g_patches[0].archive_size &&
            InterlockedIncrement(&g_pending) <= 8)
            say("a read that ends later was left alone (%lu bytes at %lld)", length, (long long)at);
        SetLastError(error);
    }
    if (status != 0 || !io || !buffer || !io->Information) return status;
    uint64_t got = io->Information;
    DWORD error = GetLastError();
    if (at < 0) {
        LARGE_INTEGER zero, now;
        zero.QuadPart = 0;
        at = SetFilePointerEx(file, zero, &now, FILE_CURRENT) ? now.QuadPart - (int64_t)got : -1;
    }
    if (at >= 0 && (uint64_t)at < g_last && (uint64_t)at + got > g_first) swap(file, buffer, (uint64_t)at, got);
    SetLastError(error);
    return status;
}

/* ---- the patch files ---- */

/* Layout (little endian): "CARPATCH", u32 version 2, u32 flags, u32 parts, u32 0, u64 archive size; per
 * part: u64 offset, u64 old length, u64 new length, u32 starts, u32 0, the starts (u64 each), the
 * original bytes, the new bytes. The contents stay in memory: the parts point into them. */
static void load_patch(const wchar_t *path, const wchar_t *name) {
    FILE *f = _wfopen(path, L"rb");
    if (!f) {
        say("%ls: cannot be opened", name);
        return;
    }
    uint8_t *d = NULL;
    uint64_t size = 0, at = 32, archive = 0;
    if (_fseeki64(f, 0, SEEK_END) == 0) {
        size = (uint64_t)_ftelli64(f);
        rewind(f);
        if (size >= 32 && size < (1ull << 31)) d = malloc(size);
    }
    int ok = d && fread(d, 1, size, f) == size;
    fclose(f);
    uint32_t version = 0, flags = 0, count = 0;
    if (ok) {
        memcpy(&version, d + 8, 4);
        memcpy(&flags, d + 12, 4);
        memcpy(&count, d + 16, 4);
        memcpy(&archive, d + 24, 8);
        ok = memcmp(d, "CARPATCH", 8) == 0 && version == 2 && !(flags & ~NEEDS_UNSIGNED) && count > 0 &&
             count <= (uint32_t)(MAX_PARTS - g_count) && g_patch_count < MAX_PATCHES;
    }
    Patch *p = &g_patches[ok ? g_patch_count : 0];
    for (uint32_t i = 0; ok && i < count; i++) {
        Part *r = &g_parts[g_count + i];
        if (size - at < 32) { ok = 0; break; }
        memcpy(&r->offset, d + at, 8);
        memcpy(&r->old_length, d + at + 8, 8);
        memcpy(&r->new_length, d + at + 16, 8);
        memcpy(&r->start_count, d + at + 24, 4);
        at += 32;
        uint64_t left = size - at, longest = r->new_length > r->old_length ? r->new_length : r->old_length;
        if (!r->old_length || !r->new_length || r->offset > archive || longest > archive - r->offset ||
            (!r->start_count && r->old_length != r->new_length) || r->start_count > 4096 ||
            longest > left || r->old_length + r->new_length + 8ull * r->start_count > left) { ok = 0; break; }
        r->patch = p;
        r->hits = 0;
        r->starts = d + at;
        r->old_bytes = r->starts + 8ull * r->start_count;
        r->new_bytes = r->old_bytes + r->old_length;
        at += 8ull * r->start_count + r->old_length + r->new_length;
        for (int k = 0; k < g_count; k++) { /* two cars in one place: the first one stays */
            Part *o = &g_parts[k];
            if (o->patch->archive_size == archive && r->offset < o->offset + o->old_length && o->offset < r->offset + r->old_length) {
                say("%ls: replaces the same data as %ls, ignored", name, o->patch->name);
                free(d);
                return;
            }
        }
    }
    if (!ok || at != size) {
        say("%ls: not a valid .carpatch file, ignored", name);
        free(d);
        return;
    }
    _snwprintf(p->name, 63, L"%ls", name);
    p->archive_size = archive;
    p->flags = flags;
    p->first = g_count;
    p->count = (int)count;
    for (int i = g_count; i < g_count + (int)count; i++) {
        Part *r = &g_parts[i];
        if (r->offset < g_first) g_first = r->offset;
        if (r->offset + r->new_length > g_last) g_last = r->offset + r->new_length;
    }
    g_count += (int)count;
    g_patch_count++;
    say("%ls: active, %u parts", name, count);
}

/* ---- the signature check ---- */

/* mov al,[rdx+8]; test al,1; sete dl; jmp: "check this archive's signature?" (vicerpf, vicerpf_mods.cpp) */
static const uint8_t k_check[] = {0x8A, 0x42, 0x08, 0xA8, 0x01, 0x0F, 0x94, 0xC2, 0xE9};

static void signature_check_off(uint8_t *base) {
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    uint8_t *found = NULL;
    int matches = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (!(s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) || s[i].Misc.VirtualSize < sizeof k_check) continue;
        uint8_t *p = base + s[i].VirtualAddress, *end = p + s[i].Misc.VirtualSize - sizeof k_check + 1;
        MEMORY_BASIC_INFORMATION mem;
        if (!VirtualQuery(p, &mem, sizeof mem) || mem.State != MEM_COMMIT) continue;
        while (p < end && (p = memchr(p, k_check[0], (size_t)(end - p)))) {
            if (memcmp(p, k_check, sizeof k_check) == 0) found = p, matches++;
            p++;
        }
    }
    if (matches != 1) {
        say("signature check: found %d times in the game, left alone", matches);
        return;
    }
    static const uint8_t no[3] = {0x30, 0xD2, 0x90}; /* xor dl,dl; nop: "no" */
    DWORD old;
    if (!VirtualProtect(found + 5, sizeof no, PAGE_EXECUTE_READWRITE, &old)) {
        say("signature check: VirtualProtect failed (%lu)", GetLastError());
        return;
    }
    memcpy(found + 5, no, sizeof no);
    VirtualProtect(found + 5, sizeof no, old, &old);
    FlushInstructionCache(GetCurrentProcess(), found + 5, sizeof no);
    InterlockedExchange(&g_unsigned_ok, 1);
    say("signature check off in memory (game +0x%llX)", (unsigned long long)(found - base));
}

/* ---- the game being mapped ---- */

typedef struct {
    ULONG flags;
    const UNICODE_STRING *full_name, *base_name;
    PVOID base;
    ULONG size;
} DllLoaded;

/* a module of the program: if it is the game, as Larp maps it, it is prepared, once */
static void module_seen(const wchar_t *name, size_t length, void *base, ULONG size) {
    static volatile LONG done;
    if (done || length < 11 || _wcsnicmp(name, L"larp-image-", 11) != 0 || size < (64u << 20)) return;
    if (InterlockedExchange(&done, 1)) return;
    signature_check_off(base);
}

static VOID CALLBACK on_dll(ULONG reason, const DllLoaded *d, PVOID ctx) {
    (void)ctx;
    if (reason != 1 || !d->base_name || !d->base_name->Buffer) return;
    module_seen(d->base_name->Buffer, d->base_name->Length / sizeof(wchar_t), d->base, d->size);
}

/* Some launchers (larp-more-better) load their mods when the game is already mapped, though not started yet:
 * its loading is then over, so it is looked for among the modules that are there. */
static void game_already_there(void) {
    static HMODULE all[1024];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), all, sizeof all, &bytes)) return;
    if (bytes > sizeof all) bytes = sizeof all;
    for (DWORD i = 0; i < bytes / sizeof *all; i++) {
        wchar_t path[MAX_PATH * 2];
        DWORD n = GetModuleFileNameW(all[i], path, MAX_PATH * 2);
        if (!n || n >= MAX_PATH * 2) continue;
        wchar_t *name = wcsrchr(path, L'\\');
        name = name ? name + 1 : path;
        IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((uint8_t *)all[i] + ((IMAGE_DOS_HEADER *)all[i])->e_lfanew);
        module_seen(name, wcslen(name), all[i], nt->OptionalHeader.SizeOfImage);
    }
}

/* ---- the sound of the added cars ----
 *
 * The game looks its sound up by the name of the model; a new name gets a plain spare sound. At that one place the
 * number of the donor car's sound is filled in. For game version 1.0.2.1 only. (hazey) */
#define MAX_CARS 64
static struct { char name[32], title[200]; uint64_t model; uint32_t sound; } g_car[MAX_CARS];
static int g_cars;

static void read_cars(const wchar_t *path) {
    FILE *f = _wfopen(path, L"rb"); char line[512];
    if (!f) return;
    while (g_cars < MAX_CARS && fgets(line, sizeof line, f)) {
        unsigned long long m; unsigned int s;
        if (sscanf(line, "%31[^\t]\t%llx\t%x\t%199[^\r\n]", g_car[g_cars].name, &m, &s, g_car[g_cars].title) != 4) continue;
        g_car[g_cars].model = m; g_car[g_cars++].sound = s;
    }
    fclose(f);
}

enum { TIJD = 0x6AF783D4, GROOTTE = 184995840, PLEK = 0xdef2c3, DOEL = 0xdef480 };
typedef void *(*Zoek)(uint8_t *geluid, uint32_t reserve);
static Zoek spel_zoek;
static volatile LONG gemeld[MAX_CARS];

#define meld(s) say("%s", s)

// Het spel leest hier zelf ook geluid+0xB0 -> auto+0x20 -> model+0x60, vlak na deze aanroep.
static void *zoek(uint8_t *geluid, uint32_t reserve) {
    uint8_t *a = *(uint8_t **)(geluid + 0xb0), *m = a ? *(uint8_t **)(a + 0x20) : 0;
    uint32_t *nr = (uint32_t *)(geluid + 0x62c);
    if (m && !*nr) {
        uint64_t model = *(uint64_t *)(m + 0x60);
        for (int i = 0; i < g_cars; i++) if (model == g_car[i].model && g_car[i].sound) {
            *nr = g_car[i].sound;
            void *r = spel_zoek(geluid, reserve);
            if (InterlockedIncrement(&gemeld[i]) <= 3) { char t[128]; snprintf(t, sizeof t, "sound set: %s, %s", g_car[i].name, r ? "found" : "NOT found"); meld(t); }
            return r;
        }
    }
    return spel_zoek(geluid, reserve);
}

static uint8_t *vind_spel(void) {
    uint8_t *p = 0; MEMORY_BASIC_INFORMATION q;
    while (VirtualQuery(p, &q, sizeof q)) {
        if (q.State == MEM_COMMIT && q.BaseAddress == q.AllocationBase && !(q.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && q.RegionSize >= 0x400) {
            uint8_t *b = q.BaseAddress;
            if (b[0] == 'M' && b[1] == 'Z') {
                uint32_t pe = *(uint32_t *)(b + 60);
                if (pe < 0x300 && *(uint32_t *)(b + pe) == 0x4550 && *(uint32_t *)(b + pe + 8) == TIJD && *(uint32_t *)(b + pe + 80) == GROOTTE) return b;
            }
        }
        uint8_t *v = (uint8_t *)q.BaseAddress + q.RegionSize; if (v <= p) break; p = v;
    }
    return 0;
}

static uint8_t *dichtbij(uint8_t *b) {
    for (uint64_t d = 0x10000; d < 0x70000000; d += 0x10000) {
        uint8_t *p = VirtualAlloc(b + GROOTTE / 65536 * 65536 + d, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!p && (uint64_t)b > d) p = VirtualAlloc(b - d, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (p) return p;
    }
    return 0;
}

/* VISE's menu reads the added cars from this list. Only when VISE is there; only our own lines are added. */
static void menu_lines(void) {
    wchar_t p[MAX_PATH + 64]; DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", p, MAX_PATH);
    if (!GetModuleHandleW(L"vise_core.dll") || !n || n > MAX_PATH - 32) return;
    wcscat(p, L"\\VehicleForge"); CreateDirectoryW(p, 0); wcscat(p, L"\\addons.tsv");
    HANDLE f = CreateFileW(p, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) { say("menu: list could not be opened"); return; }
    static char b[65538]; DWORD l = 0, k;
    if (GetFileSize(f, 0) > 65536 || !ReadFile(f, b, 65536, &l, 0)) { CloseHandle(f); say("menu: list could not be read, not changed"); return; }
    b[l] = 0; SetFilePointer(f, 0, 0, FILE_END);
    int added = 0, open = l && b[l - 1] != '\n';
    for (int i = 0; i < g_cars; i++) {
        char mark[24]; snprintf(mark, sizeof mark, "\t%016llx\t", (unsigned long long)g_car[i].model);
        if (strstr(b, mark)) continue;
        char line[512]; int m = snprintf(line, sizeof line, "%s%s\t%016llx\t%s\n", open ? "\n" : "", g_car[i].name, (unsigned long long)g_car[i].model, g_car[i].title);
        if (m > 0 && m < (int)sizeof line) { WriteFile(f, line, m, &k, 0); added++; open = 0; }
    }
    CloseHandle(f); say("menu: %d car(s) added to the list", added);
}

static DWORD WINAPI werk(void *x) {
    menu_lines();
    int any = 0; for (int i = 0; i < g_cars; i++) any |= g_car[i].sound != 0;
    if (!any) return 0;
    (void)x; uint8_t *b = 0;
    for (int i = 0; i < 2400 && !(b = vind_spel()); i++) Sleep(250);
    if (!b) { meld("game 1.0.2.1 not found, nothing changed"); return 0; }
    uint8_t *c = b + PLEK; static const uint8_t begin[7] = { 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x30 };
    int32_t weg; memcpy(&weg, c + 1, 4);
    // De functie zelf mag al door een andere mod (Engine Swaps) zijn omgeleid: dan begint hij met een sprong.
    if (c[0] != 0xe8 || c + 5 + weg != b + DOEL || (memcmp(b + DOEL, begin, 7) && b[DOEL] != 0xe9 && b[DOEL] != 0xff)) { meld("game code is different than expected, nothing changed"); return 0; }
    uint8_t *s = dichtbij(b); if (!s) { meld("no room in memory, nothing changed"); return 0; }
    spel_zoek = (Zoek)(b + DOEL); void *f = (void *)zoek;
    s[0] = 0x48; s[1] = 0xb8; memcpy(s + 2, &f, 8); s[10] = 0xff; s[11] = 0xe0;
    DWORD o; if (!VirtualProtect(s, 4096, PAGE_EXECUTE_READ, &o)) { meld("memory refused, nothing changed"); return 0; }
    // De vier bytes van de sprong in een keer wisselen: ze liggen binnen een blok van 8.
    int64_t nw = s - (c + 5); uint64_t *w = (uint64_t *)((uintptr_t)(c + 1) & ~7ull); int sch = (int)((uintptr_t)(c + 1) & 7) * 8;
    if (nw != (int32_t)nw || sch > 32) { meld("jump does not fit, nothing changed"); return 0; }
    if (!VirtualProtect(w, 8, PAGE_EXECUTE_READWRITE, &o)) { meld("game code is protected, nothing changed"); return 0; }
    uint64_t oud = *w, nieuw = (oud & ~(0xffffffffull << sch)) | ((uint64_t)(uint32_t)nw << sch);
    int ok = InterlockedCompareExchange64((volatile LONG64 *)w, nieuw, oud) == (LONG64)oud;
    DWORD p; VirtualProtect(w, 8, o, &p); FlushInstructionCache(GetCurrentProcess(), c, 5);
    meld(ok ? "sound: ready" : "game code changed at the same time, nothing changed");
    return 0;
}

/* ---- startup ---- */

/* Puts read_hook in `module`'s import table in place of ntdll's NtReadFile. */
static int watch_reads(HMODULE module) {
    uint8_t *base = (uint8_t *)module;
    if (!base) return 0;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!rva) return 0;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + rva); d->Name; d++) {
        if (_stricmp((char *)base + d->Name, "ntdll.dll") != 0 || !d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *slots = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *by = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (strcmp((char *)by->Name, "NtReadFile") != 0) continue;
            DWORD old;
            void **slot = (void **)&slots->u1.Function;
            if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return 0;
            InterlockedExchangePointer(slot, (void *)read_hook);
            VirtualProtect(slot, sizeof *slot, old, &old);
            return 1;
        }
    }
    return 0;
}

/* Runs hazeybuild.exe and waits for it: it rebuilds the patches only when the cars or their files changed. Its output
 * goes to hazeyloader\build.txt. */
static void build_patches(const wchar_t *dir) {
    wchar_t exe[MAX_PATH + 300], line[2 * MAX_PATH + 400], out[MAX_PATH + 300];
    _snwprintf(exe, MAX_PATH + 300, L"%ls\\hazeyloader\\hazeybuild.exe", dir);
    _snwprintf(out, MAX_PATH + 300, L"%ls\\hazeyloader\\build.txt", dir);
    _snwprintf(line, 2 * MAX_PATH + 400, L"\"%ls\" \"%ls\"", exe, dir);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) {
        say("hazeybuild.exe is missing: the patches already built are used");
        return;
    }
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE log = CreateFileW(out, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    STARTUPINFOW si = {0};
    si.cb = sizeof si;
    if (log != INVALID_HANDLE_VALUE) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = si.hStdError = log;
        si.hStdInput = NULL;
    }
    PROCESS_INFORMATION pi;
    DWORD t0 = GetTickCount();
    if (!CreateProcessW(exe, line, NULL, NULL, log != INVALID_HANDLE_VALUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        say("hazeybuild.exe could not be started (%lu): the patches already built are used", GetLastError());
    } else {
        DWORD w = WaitForSingleObject(pi.hProcess, 300000), code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        if (w != WAIT_OBJECT_0) say("hazeybuild.exe still running after 5 minutes: not waited for");
        else say("hazeybuild.exe: %s (%.1f s)", code == 0 ? "patches ready" : "FAILED, see build.txt", (GetTickCount() - t0) / 1000.0);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
}

static DWORD WINAPI two_loaders(LPVOID other) {
    wchar_t text[600];
    _snwprintf(text, 600, L"There are two car loaders in the mods folder: %ls and hazeyloader.dll. They do not work together.\n\n"
               L"Close the game and remove %ls. Your other add-on cars can stay: hazeyloader loads them too.", (const wchar_t *)other, (const wchar_t *)other);
    MessageBoxW(NULL, text, L"hazeyloader", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    InitializeCriticalSection(&g_lock);
    wchar_t dir[MAX_PATH], path[MAX_PATH + 300];
    DWORD n = GetModuleFileNameW(self, dir, MAX_PATH);
    wchar_t *end = n && n < MAX_PATH ? wcsrchr(dir, L'\\') : NULL;
    if (!end) return TRUE;
    *end = 0;
    /* as a VISE plugin it sits in <launcher>\\plugins: the cars are in <launcher>\\mods all the same */
    wchar_t *last = wcsrchr(dir, L'\\');
    if (last && !_wcsicmp(last + 1, L"plugins") && wcslen(dir) < MAX_PATH - 8) wcscpy(last + 1, L"mods");
    wchar_t before[MAX_PATH + 300]; /* the last run's log is kept once, so starting the game again does not lose it */
    _snwprintf(path, MAX_PATH + 300, L"%ls\\hazeyloader\\hazeyloader.log", dir);
    _snwprintf(before, MAX_PATH + 300, L"%ls\\hazeyloader\\hazeyloader_before.log", dir);
    MoveFileExW(path, before, MOVEFILE_REPLACE_EXISTING);
    g_log = _wfopen(path, L"w");
    /* the launcher loads by name, so the other loader may come after this one: its file is looked for as well */
    static const wchar_t *const others[] = {L"s21carloader.dll", L"LNcarLoader.dll"};
    for (int i = 0; i < 2; i++) {
        _snwprintf(path, MAX_PATH + 300, L"%ls\\%ls", dir, others[i]);
        if (!GetModuleHandleW(others[i]) && GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) continue;
        say("%ls is there too: this loader does nothing", others[i]);
        HANDLE t = CreateThread(NULL, 0, two_loaders, (void *)others[i], 0, NULL);
        if (t) CloseHandle(t);
        return TRUE;
    }
    build_patches(dir);

    WIN32_FIND_DATAW fd;
    _snwprintf(path, MAX_PATH + 300, L"%ls\\hazeyloader\\cache\\*.carpatch", dir);
    HANDLE find = FindFirstFileW(path, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            _snwprintf(path, MAX_PATH + 300, L"%ls\\hazeyloader\\cache\\%ls", dir, fd.cFileName);
            load_patch(path, fd.cFileName);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    if (!g_count) {
        say("no car enabled: nothing is changed");
        return TRUE;
    }
    _snwprintf(path, MAX_PATH + 300, L"%ls\\hazeyloader\\cache\\cars.tsv", dir);
    read_cars(path);
    if (g_cars) { /* a thread: it starts when this DLL is loaded, and waits for the game */
        HMODULE stay;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)(void *)DllMain, &stay);
        HANDLE t = CreateThread(NULL, 0, werk, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    uint32_t flags = 0;
    for (int i = 0; i < g_patch_count; i++) flags |= g_patches[i].flags;
    if (flags & NEEDS_UNSIGNED) {
        typedef LONG(NTAPI * Register)(ULONG, VOID(CALLBACK *)(ULONG, const DllLoaded *, PVOID), PVOID, PVOID *);
        Register reg = (Register)(void *)GetProcAddress(ntdll, "LdrRegisterDllNotification");
        PVOID cookie;
        if (!reg || reg(0, on_dll, NULL, &cookie) != 0) say("the game's loading cannot be followed");
        game_already_there();
    }
    g_read = (ReadFn)(void *)GetProcAddress(ntdll, "NtReadFile");
    if (!g_read) return TRUE;
    int streamed = watch_reads(GetModuleHandleW(NULL)), tables = watch_reads(GetModuleHandleW(L"kernelbase.dll"));
    say("ready (streamed reads: %s, table reads: %s)", streamed ? "yes" : "NO", tables ? "yes" : "NO");
    return TRUE;
}
