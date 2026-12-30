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
    wchar_t name[64], path[MAX_PATH + 300];
    void *storage_file; /* the .carpatch as DirectStorage has it open */
    uint64_t archive_size;
    uint32_t flags;
    int first, count;
    volatile LONG state; /* 0 not checked yet, 1 in use, 2 refused */
} Patch;

typedef struct {
    Patch *patch;
    uint64_t offset, old_length, new_length;
    uint64_t in_file; /* where the new bytes are in the .carpatch */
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
static ReadFn g_read;             /* ntdll's own NtReadFile */
static ReadFn g_next[3];          /* what our hook calls: ntdll's, or another mod's hook that was there */
static void **g_slot[3];          /* the import slots we sit in: the launcher's, kernelbase's and larp_runtime's */
static DWORD g_inside = TLS_OUT_OF_INDEXES; /* set while another mod's hook runs, so two hooks cannot go round */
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

/* ---- telling the player ---- */

static DWORD WINAPI problem_window(LPVOID text) {
    MessageBoxA(NULL, text, "hazeyloader", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    return 0;
}

/* Something that keeps the added cars out of the game: a line in the log, and once a message on the screen. */
static void problem(const char *what) {
    static volatile LONG shown;
    static char text[900];
    say("PROBLEM: %s", what);
    if (InterlockedExchange(&shown, 1) || GetEnvironmentVariableW(L"HAZEYLOADER_QUIET", NULL, 0)) return;
    snprintf(text, sizeof text, "The add-on cars will not be in the game this time.\n\n%s\n\n"
             "The game itself works as usual. More is in mods\\hazeyloader\\hazeyloader.log: "
             "send that file along when you ask for help.", what);
    HANDLE t = CreateThread(NULL, 0, problem_window, text, 0, NULL);
    if (t) CloseHandle(t);
}

/* ---- the swap ---- */

static int signature_check_off(void);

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
        /* tried again here, and looked at again: the game may have been mapped in a way that was not noticed, and
         * another mod may have changed the same place since */
        if ((p->flags & NEEDS_UNSIGNED) && !signature_check_off()) why = "the signature check is still on";
        HANDLE own = why ? INVALID_HANDLE_VALUE : ReOpenFile(file, GENERIC_READ, FILE_SHARE_READ, 0);
        if (!why && own == INVALID_HANDLE_VALUE) why = "the archive cannot be checked";
        for (int i = p->first; !why && i < p->first + p->count; i++)
            if (!holds_original(own, &g_parts[i])) why = "not the expected bytes (other game version?)";
        if (own != INVALID_HANDLE_VALUE) CloseHandle(own);
        InterlockedExchange(&p->state, why ? 2 : 1);
        if (why) {
            say("%ls: %s, the original stays", p->name, why);
            if (wcsncmp(p->name, L"s21_", 4) == 0)
                problem(why[0] == 't' && why[4] == 's' ? "Another mod changed the place in the game that this loader needs. Take the other "
                        "mods out of the mods folder one by one to find it." : why[0] == 'n' ?
                        "The game's files are not the ones of version 1.0.2.1 as they were installed. Another car mod or "
                        "installer may have changed them." : "A game file could not be read.");
        }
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

/* the read itself, through the hook of another mod when there is one: its files keep working too */
static NTSTATUS read_on(int which, HANDLE file, HANDLE event, PIO_APC_ROUTINE apc, PVOID ctx, PIO_STATUS_BLOCK io,
                        PVOID buffer, ULONG length, PLARGE_INTEGER offset, PULONG key) {
    ReadFn next = g_next[which];
    if (next == g_read) return g_read(file, event, apc, ctx, io, buffer, length, offset, key);
    TlsSetValue(g_inside, (void *)1);
    NTSTATUS status = next(file, event, apc, ctx, io, buffer, length, offset, key);
    DWORD error = GetLastError();
    TlsSetValue(g_inside, NULL);
    SetLastError(error);
    return status;
}

static NTSTATUS read_with_cars(int which, HANDLE file, HANDLE event, PIO_APC_ROUTINE apc, PVOID ctx, PIO_STATUS_BLOCK io,
                               PVOID buffer, ULONG length, PLARGE_INTEGER offset, PULONG key) {
    DWORD before = GetLastError(); /* TlsGetValue clears it */
    int inside = TlsGetValue(g_inside) != NULL;
    SetLastError(before);
    if (inside) return g_read(file, event, apc, ctx, io, buffer, length, offset, key);
    /* copied before the call: the caller may reuse it. Without one, the file's own position is used */
    int64_t at = offset ? offset->QuadPart : -1;
    NTSTATUS status = read_on(which, file, event, apc, ctx, io, buffer, length, offset, key);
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

static NTSTATUS NTAPI read_hook_launcher(HANDLE file, HANDLE event, PIO_APC_ROUTINE apc, PVOID ctx, PIO_STATUS_BLOCK io,
                                         PVOID buffer, ULONG length, PLARGE_INTEGER offset, PULONG key) {
    return read_with_cars(0, file, event, apc, ctx, io, buffer, length, offset, key);
}
static NTSTATUS NTAPI read_hook_windows(HANDLE file, HANDLE event, PIO_APC_ROUTINE apc, PVOID ctx, PIO_STATUS_BLOCK io,
                                        PVOID buffer, ULONG length, PLARGE_INTEGER offset, PULONG key) {
    return read_with_cars(1, file, event, apc, ctx, io, buffer, length, offset, key);
}
static NTSTATUS NTAPI read_hook_runtime(HANDLE file, HANDLE event, PIO_APC_ROUTINE apc, PVOID ctx, PIO_STATUS_BLOCK io,
                                        PVOID buffer, ULONG length, PLARGE_INTEGER offset, PULONG key) {
    return read_with_cars(2, file, event, apc, ctx, io, buffer, length, offset, key);
}
static const ReadFn k_hook[3] = {read_hook_launcher, read_hook_windows, read_hook_runtime};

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
        r->in_file = (uint64_t)(r->new_bytes - d);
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
    _snwprintf(p->path, MAX_PATH + 299, L"%ls", path);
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

/* ---- DirectStorage ----
 *
 * larp-more-better 0.9 reads the archives through Microsoft's DirectStorage (dstorage.dll), and that does not pass the
 * read functions above. There a request says "these bytes of this file". For the bytes of an added car it is told to
 * take them from the .carpatch file, which holds them in one piece. All other requests stay as they are. */

typedef struct {
    uint64_t compression, types; /* types: bit 0 is 0 when the source is a file */
    void *file;
    uint64_t offset;
    uint32_t size, pad;
    uint8_t rest[64];
} StorageRequest; /* DSTORAGE_REQUEST */
typedef char request_is_104_bytes[sizeof(StorageRequest) == 104 ? 1 : -1];
typedef struct { uint64_t source; uint16_t capacity; int8_t priority; const char *name; void *device; } StorageQueueDesc;
typedef HRESULT(WINAPI *StorageOpen)(void *factory, const wchar_t *path, const GUID *iid, void **out);
typedef void(WINAPI *StorageEnqueue)(void *queue, const StorageRequest *request);

enum { MAX_ARCHIVES = 32, MAX_MIXED = 512 };
static struct { void *file; HANDLE own; uint64_t size; } g_archive[MAX_ARCHIVES];
static struct { uint64_t archive, at; uint32_t size; void *file; } g_mixed[MAX_MIXED];
static int g_mixed_count;
static void *g_storage; /* the factory */
static StorageOpen g_storage_open;
static StorageEnqueue g_storage_enqueue;
static HANDLE g_storage_ready; /* set when the queue is followed too, or cannot be */
static wchar_t g_cache[MAX_PATH + 40];
static SRWLOCK g_storage_lock = SRWLOCK_INIT;
static const GUID k_factory = {0x6924ea0c, 0xc3cd, 0x4826, {0xb1, 0x0a, 0xf6, 0x4f, 0x4e, 0xd9, 0x27, 0xc1}};
static const GUID k_file = {0x5de95e7b, 0x955a, 0x4868, {0xa7, 0x3c, 0x24, 0x3b, 0x29, 0xf4, 0xb8, 0xda}};
static const GUID k_queue = {0xb1c9d643, 0x3a49, 0x44a2, {0xb4, 0x6f, 0x65, 0x36, 0x49, 0x47, 0x0d, 0x18}}; /* IDStorageQueue2 */

static void *method(void *object, int i) { return (*(void ***)object)[i]; }

static int replace_method(void *object, int i, void *by, void **was) {
    void **at = &(*(void ***)object)[i];
    DWORD old;
    if (!VirtualProtect(at, sizeof *at, PAGE_READWRITE, &old)) return 0;
    *was = *at;
    InterlockedExchangePointer(at, by);
    VirtualProtect(at, sizeof *at, old, &old);
    return 1;
}

/* the game's archives, as they are opened: only those that a patch is for are remembered */
static HRESULT WINAPI storage_open(void *factory, const wchar_t *path, const GUID *iid, void **out) {
    if (g_storage_ready) WaitForSingleObject(g_storage_ready, 5000);
    HRESULT hr = g_storage_open(factory, path, iid, out);
    if (hr < 0 || !out || !*out || !path) return hr;
    HANDLE own = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size = {0};
    int ours = 0, free_at = -1;
    if (own != INVALID_HANDLE_VALUE && GetFileSizeEx(own, &size))
        for (int i = 0; i < g_patch_count; i++) ours |= g_patches[i].archive_size == (uint64_t)size.QuadPart;
    AcquireSRWLockExclusive(&g_storage_lock);
    for (int i = 0; i < MAX_ARCHIVES; i++) {
        if (g_archive[i].file == *out) { /* an earlier file that is closed now was at the same address */
            CloseHandle(g_archive[i].own);
            g_archive[i].file = NULL;
        }
        if (!g_archive[i].file && free_at < 0) free_at = i;
    }
    if (ours && free_at >= 0) {
        g_archive[free_at].own = own;
        g_archive[free_at].size = (uint64_t)size.QuadPart;
        g_archive[free_at].file = *out;
    }
    ReleaseSRWLockExclusive(&g_storage_lock);
    if (ours && free_at < 0) say("DirectStorage: too many archives open, %ls is not followed", path);
    if ((!ours || free_at < 0) && own != INVALID_HANDLE_VALUE) CloseHandle(own);
    return hr;
}

static void *open_for_storage(const wchar_t *path) {
    void *file = NULL;
    HRESULT hr = g_storage_open(g_storage, path, &k_file, &file);
    if (hr >= 0 && file) return file;
    say("DirectStorage: %ls cannot be opened (%08lX)", path, (unsigned long)hr);
    problem("Windows' DirectStorage could not open the files of the cars in mods\\hazeyloader\\cache.");
    return NULL;
}

/* A request that is partly the car's and partly the game's: put together once, in a small file. g_storage_lock is held. */
static void *mixed_file(HANDLE own, uint64_t archive, uint64_t at, uint32_t size) {
    for (int i = 0; i < g_mixed_count; i++)
        if (g_mixed[i].at == at && g_mixed[i].size == size && g_mixed[i].archive == archive) return g_mixed[i].file;
    if (g_mixed_count == MAX_MIXED) return NULL;
    uint8_t *b = malloc(size);
    uint32_t done = 0;
    while (b && done < size) {
        IO_STATUS_BLOCK io = {0};
        LARGE_INTEGER from;
        from.QuadPart = (LONGLONG)(at + done);
        if (g_read(own, NULL, NULL, NULL, &io, b + done, size - done, &from, NULL) != 0 || !io.Information) break;
        done += (uint32_t)io.Information;
    }
    void *file = NULL;
    if (b && done == size) {
        wchar_t path[MAX_PATH + 80];
        DWORD wrote = 0;
        swap(own, b, at, size);
        _snwprintf(path, MAX_PATH + 80, L"%ls\\stream_%lu_%d.tmp", g_cache, GetCurrentProcessId(), g_mixed_count);
        HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        int ok = f != INVALID_HANDLE_VALUE && WriteFile(f, b, size, &wrote, NULL) && wrote == size;
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        if (ok) file = open_for_storage(path);
        else say("DirectStorage: %ls cannot be written (%lu)", path, GetLastError());
    }
    free(b);
    g_mixed[g_mixed_count].archive = archive; /* a failure is remembered as well: it is not tried for every request */
    g_mixed[g_mixed_count].at = at;
    g_mixed[g_mixed_count].size = size;
    g_mixed[g_mixed_count++].file = file;
    return file;
}

/* 1 when the request is to be read from another place, which is then in *file and *offset */
static int elsewhere(HANDLE own, uint64_t archive, uint64_t at, uint32_t size, void **file, uint64_t *offset) {
    Part *one = NULL;
    int parts = 0;
    for (int i = 0; i < g_count; i++) {
        Part *r = &g_parts[i];
        if (r->patch->archive_size != archive || at >= r->offset + r->new_length || at + size <= r->offset) continue;
        if ((r->start_count && !starts_at(r, at)) || !usable(own, r->patch)) continue;
        one = r;
        parts++;
    }
    if (!parts) return 0;
    if (parts > 1 || at < one->offset || at + size > one->offset + one->new_length) {
        *file = mixed_file(own, archive, at, size);
        *offset = 0;
    } else {
        if (!one->patch->storage_file) one->patch->storage_file = open_for_storage(one->patch->path);
        *file = one->patch->storage_file;
        *offset = one->in_file + (at - one->offset);
        if (InterlockedIncrement(&one->hits) <= 8)
            say("%ls: part %d given (%u bytes at +%llu, DirectStorage)", one->patch->name, (int)(one - &g_parts[one->patch->first]),
                size, (unsigned long long)(at - one->offset));
    }
    return *file != NULL;
}

static void WINAPI storage_enqueue(void *queue, const StorageRequest *request) {
    if (request && !(request->types & 1) && request->size && request->offset < g_last && request->offset + request->size > g_first) {
        HANDLE own = NULL;
        uint64_t archive = 0, offset = 0;
        void *file = NULL;
        DWORD error = GetLastError();
        AcquireSRWLockExclusive(&g_storage_lock);
        for (int i = 0; i < MAX_ARCHIVES; i++)
            if (g_archive[i].file && g_archive[i].file == request->file) own = g_archive[i].own, archive = g_archive[i].size;
        int other = own && elsewhere(own, archive, request->offset, request->size, &file, &offset);
        ReleaseSRWLockExclusive(&g_storage_lock);
        SetLastError(error);
        if (other) {
            StorageRequest changed = *request;
            changed.file = file;
            changed.offset = offset;
            g_storage_enqueue(queue, &changed);
            return;
        }
    }
    g_storage_enqueue(queue, request);
}

/* All queues share one table of methods. To find it a queue of our own is made, which may not be done while Windows is
 * still loading this DLL: a thread of its own does it, and the first archive to be opened waits for that. */
static DWORD WINAPI follow_queue(LPVOID x) {
    (void)x;
    StorageQueueDesc desc = {0, 0x80, 0, "hazeyloader", NULL};
    void *queue = NULL;
    HRESULT hr = ((HRESULT(WINAPI *)(void *, const StorageQueueDesc *, const GUID *, void **))method(g_storage, 3))(g_storage, &desc, &k_queue, &queue);
    int ok = hr >= 0 && queue && replace_method(queue, 3, (void *)storage_enqueue, (void **)&g_storage_enqueue);
    if (queue) ((ULONG(WINAPI *)(void *))method(queue, 2))(queue);
    if (ok) say("DirectStorage is followed too");
    else {
        say("DirectStorage: no queue (%08lX)", (unsigned long)hr);
        problem("This launcher reads the game through DirectStorage, and the loader could not follow that.");
    }
    SetEvent(g_storage_ready);
    return 0;
}

/* Only where larp-more-better has it running already: then its settings are made, and asking for it changes nothing. */
static void follow_storage(const wchar_t *mods) {
    wchar_t v[8] = L"";
    GetEnvironmentVariableW(L"LARP_PC_DSTORAGE", v, 8);
    HMODULE dll = GetModuleHandleW(L"dstorage.dll");
    if (wcscmp(v, L"1") != 0 || !dll || !GetModuleHandleW(L"dstoragecore.dll")) return;
    WIN32_FIND_DATAW fd; /* the small files of an earlier run */
    wchar_t path[MAX_PATH + 300];
    _snwprintf(g_cache, MAX_PATH + 40, L"%ls\\hazeyloader\\cache", mods);
    _snwprintf(path, MAX_PATH + 300, L"%ls\\stream_*.tmp", g_cache);
    HANDLE find = FindFirstFileW(path, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            _snwprintf(path, MAX_PATH + 300, L"%ls\\%ls", g_cache, fd.cFileName);
            DeleteFileW(path);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    HRESULT(WINAPI *get)(const GUID *, void **) = (void *)GetProcAddress(dll, "DStorageGetFactory");
    HRESULT hr = get ? get(&k_factory, &g_storage) : E_FAIL;
    HANDLE thread = NULL;
    if (hr >= 0 && g_storage) {
        g_storage_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        g_storage_open = (StorageOpen)method(g_storage, 4);
        void *was;
        if (g_storage_ready && replace_method(g_storage, 4, (void *)storage_open, &was)) thread = CreateThread(NULL, 0, follow_queue, NULL, 0, NULL);
    }
    if (thread) CloseHandle(thread);
    else {
        if (g_storage_ready) SetEvent(g_storage_ready);
        say("DirectStorage: cannot be followed (%08lX)", (unsigned long)hr);
        problem("This launcher reads the game through DirectStorage, and the loader could not follow that.");
    }
}

/* ---- the signature check ---- */

/* mov al,[rdx+8]; test al,1; sete dl; jmp: "check this archive's signature?" (vicerpf, vicerpf_mods.cpp).
 * The three bytes of "sete dl" are what this loader, and others like it, change. Whoever comes first does it, so the
 * place is known by the bytes around them, and "already off" is as good as doing it. */
enum { TIJD = 0x6AF783D4, GROOTTE = 184995840 /* or more: larp-more-better 0.9 adds its own parts to the game */, CHECK_AT = 0x8EC200, CHECK_GOES_TO = 0x8EC210 }; /* game 1.0.2.1 */
static const uint8_t k_check[9] = {0x8A, 0x42, 0x08, 0xA8, 0x01, 0x0F, 0x94, 0xC2, 0xE9};
static uint8_t *volatile g_game;  /* the game, once it is mapped */
static uint8_t *volatile g_check; /* the place, once it is found */
static uint8_t *vind_spel(void);

static int is_known_game(const uint8_t *b) {
    const uint8_t *pe = b + *(const uint32_t *)(b + 60);
    return *(const uint32_t *)(pe + 8) == TIJD && *(const uint32_t *)(pe + 80) >= GROOTTE;
}

/* the ways to write "dl = 0" in three bytes */
static int says_no(const uint8_t *p) {
    if (p[0] >= 0x30 && p[0] <= 0x33 && p[1] == 0xD2 && p[2] == 0x90) return 1; /* xor dl,dl / xor edx,edx; nop */
    if (p[0] == 0x90 && p[1] >= 0x30 && p[1] <= 0x33 && p[2] == 0xD2) return 1; /* nop; xor */
    return p[0] == 0xB2 && p[1] == 0x00 && p[2] == 0x90;                         /* mov dl,0; nop */
}
static int is_check(const uint8_t *p) {
    return memcmp(p, k_check, 5) == 0 && p[8] == 0xE9 && (memcmp(p + 5, k_check + 5, 3) == 0 || says_no(p + 5));
}

static uint8_t *find_check(uint8_t *base) {
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    uint8_t *found = NULL;
    int matches = 0;
    if (is_known_game(base)) { /* there the place is known, also when another mod has put a jump at its start */
        uint8_t *p = base + CHECK_AT;
        int32_t to;
        memcpy(&to, p + 9, 4);
        if (p[8] == 0xE9 && p + 13 + to == base + CHECK_GOES_TO && (memcmp(p + 5, k_check + 5, 3) == 0 || says_no(p + 5))) {
            if (memcmp(p, k_check, 5) != 0) say("signature check: another mod is at this place too (%02X at its start)", p[0]);
            return p;
        }
        say("signature check: other bytes at game +0x%X: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X", CHECK_AT,
            p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]);
        return NULL;
    }
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (!(s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) || s[i].Misc.VirtualSize < sizeof k_check) continue;
        uint8_t *p = base + s[i].VirtualAddress, *end = p + s[i].Misc.VirtualSize - sizeof k_check + 1;
        MEMORY_BASIC_INFORMATION mem;
        if (!VirtualQuery(p, &mem, sizeof mem) || mem.State != MEM_COMMIT) continue;
        while (p < end && (p = memchr(p, k_check[0], (size_t)(end - p)))) {
            if (is_check(p)) found = p, matches++;
            p++;
        }
    }
    if (matches == 1) return found;
    say("signature check: found %d times in the game, left alone", matches);
    return NULL;
}

/* 1 when the check is off, by us or by another mod. May be asked again at any time. */
static int signature_check_off(void) {
    int ok = 0;
    EnterCriticalSection(&g_lock);
    if (!g_game) g_game = vind_spel();
    if (!g_game) say("signature check: the game is not found in memory");
    if (g_game && !g_check) g_check = find_check(g_game);
    uint8_t *p = g_check;
    if (p && says_no(p + 5)) {
        if (!g_unsigned_ok) say("signature check: already off, by another mod (game +0x%llX)", (unsigned long long)(p - g_game));
        ok = 1;
    } else if (p && memcmp(p + 5, k_check + 5, 3) == 0) {
        static const uint8_t no[3] = {0x30, 0xD2, 0x90}; /* xor dl,dl; nop: "no" */
        DWORD old;
        if (VirtualProtect(p + 5, sizeof no, PAGE_EXECUTE_READWRITE, &old)) {
            memcpy(p + 5, no, sizeof no);
            VirtualProtect(p + 5, sizeof no, old, &old);
            FlushInstructionCache(GetCurrentProcess(), p + 5, sizeof no);
            say("signature check off in memory%s (game +0x%llX)", g_unsigned_ok ? ", again" : "", (unsigned long long)(p - g_game));
            ok = 1;
        } else say("signature check: VirtualProtect failed (%lu)", GetLastError());
    } else if (p) say("signature check: changed by another mod to %02X %02X %02X", p[5], p[6], p[7]);
    InterlockedExchange(&g_unsigned_ok, ok);
    LeaveCriticalSection(&g_lock);
    return ok;
}

/* ---- the game being mapped ---- */

typedef struct {
    ULONG flags;
    const UNICODE_STRING *full_name, *base_name;
    PVOID base;
    ULONG size;
} DllLoaded;

/* The other mods in the log: which ones are there is the first question when something does not work. */
static void list_mods(void) {
    static HMODULE all[1024];
    static char line[1500];
    DWORD bytes = 0;
    int at = 0;
    if (!g_log || !K32EnumProcessModules(GetCurrentProcess(), all, sizeof all, &bytes)) return;
    if (bytes > sizeof all) bytes = sizeof all;
    for (DWORD i = 0; i < bytes / sizeof *all && at < (int)sizeof line - 100; i++) {
        wchar_t path[MAX_PATH * 2];
        DWORD n = GetModuleFileNameW(all[i], path, MAX_PATH * 2);
        if (!n || n >= MAX_PATH * 2) continue;
        wchar_t *name = wcsrchr(path, L'\\');
        if (!name) continue;
        *name++ = 0;
        wchar_t *folder = wcsrchr(path, L'\\');
        const wchar_t *dot = wcsrchr(name, L'.');
        if (folder && (!_wcsicmp(folder + 1, L"mods") || !_wcsicmp(folder + 1, L"plugins") || (dot && !_wcsicmp(dot, L".asi"))))
            at += snprintf(line + at, sizeof line - at, "%s%.60ls", at ? ", " : "", name);
        if (at < 0) return;
    }
    say("mods loaded: %s", at ? line : "none seen");
}

static void stay_first(void);

/* a module of the program: if it is the game, as the launchers map it, it is prepared, once */
static void module_seen(const wchar_t *name, size_t length, void *base, ULONG size) {
    static volatile LONG done;
    if (done || size < (64u << 20)) return;
    int named = (length >= 11 && !_wcsnicmp(name, L"larp-image-", 11)) || (length >= 13 && !_wcsnicmp(name, L"darner-image-", 13)) ||
                (length >= 14 && !_wcsnicmp(name, L"victory-image-", 14));
    if (!named && !is_known_game(base)) return; /* a launcher may give it any name */
    if (InterlockedExchange(&done, 1)) return;
    say("the game is mapped as %.*ls", (int)(length > 80 ? 80 : length), name);
    g_game = base;
    list_mods();
    stay_first();
    signature_check_off();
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

enum { PLEK = 0xdef2c3, DOEL = 0xdef480 };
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
                if (pe < 0x300 && *(uint32_t *)(b + pe) == 0x4550 && *(uint32_t *)(b + pe + 8) == TIJD && *(uint32_t *)(b + pe + 80) >= GROOTTE) {
                    MEMORY_BASIC_INFORMATION c; /* the game that runs, not a copy of the file that something reads */
                    if (VirtualQuery(b + CHECK_AT, &c, sizeof c) && c.State == MEM_COMMIT && (c.Protect & 0xF0)) return b;
                }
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

/* VISE's menu reads the added cars from this list. Written right away and always: many launchers load VISE after this
 * loader, so whether it is there cannot be asked yet. Only our own lines are added. */
static void menu_lines(void) {
    wchar_t p[MAX_PATH + 64]; DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", p, MAX_PATH);
    if (!n || n > MAX_PATH - 32) return;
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
    CloseHandle(f); say("menu: %d of %d car(s) new in the list for VISE", added, g_cars);
}

static DWORD WINAPI werk(void *x) {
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
static int watch_reads(int which, HMODULE module) {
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
            g_next[which] = *slot && *slot != (void *)k_hook[which] ? (ReadFn)*slot : g_read;
            g_slot[which] = slot;
            InterlockedExchangePointer(slot, (void *)k_hook[which]);
            VirtualProtect(slot, sizeof *slot, old, &old);
            return 1;
        }
    }
    return 0;
}

/* A mod loaded after this one may have put its own hook over ours, and then no car reaches the game: ours goes in
 * front again and calls the other one. */
static void stay_first(void) {
    static volatile LONG times;
    for (int i = 0; i < 3; i++) {
        void *now = g_slot[i] ? *g_slot[i] : NULL;
        DWORD old;
        if (!now || now == (void *)k_hook[i] || times >= 8) continue;
        wchar_t path[MAX_PATH] = L"?"; /* asked before the lock: Windows has a lock of its own there */
        HMODULE of;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, now, &of))
            GetModuleFileNameW(of, path, MAX_PATH);
        wchar_t *name = wcsrchr(path, L'\\');
        int done = 0;
        EnterCriticalSection(&g_lock);
        if (*g_slot[i] == now && VirtualProtect(g_slot[i], sizeof(void *), PAGE_READWRITE, &old)) {
            g_next[i] = (ReadFn)now;
            InterlockedExchangePointer(g_slot[i], (void *)k_hook[i]);
            VirtualProtect(g_slot[i], sizeof(void *), old, &old);
            InterlockedIncrement(&times);
            done = 1;
        }
        LeaveCriticalSection(&g_lock);
        if (done) say("%ls reads the game's files too and had taken over: both are used now", name ? name + 1 : path);
    }
}

static DWORD WINAPI keep_first(LPVOID x) {
    (void)x;
    for (int i = 0; i < 240; i++) { Sleep(250); stay_first(); } /* the first minute: later ones load with the game */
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
    if (g_cars) menu_lines(); /* before the other mods load */
    if (g_cars) { /* a thread: it starts when this DLL is loaded, and waits for the game */
        HMODULE stay;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)(void *)DllMain, &stay);
        HANDLE t = CreateThread(NULL, 0, werk, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    g_read = (ReadFn)(void *)GetProcAddress(ntdll, "NtReadFile");
    g_inside = TlsAlloc();
    if (!g_read || g_inside == TLS_OUT_OF_INDEXES) return TRUE;
    int streamed = watch_reads(0, GetModuleHandleW(NULL)), tables = watch_reads(1, GetModuleHandleW(L"kernelbase.dll"));
    streamed |= watch_reads(2, GetModuleHandleW(L"larp_runtime.dll")); /* larp-more-better 0.9: there the program is the game itself */
    follow_storage(dir);
    uint32_t flags = 0;
    for (int i = 0; i < g_patch_count; i++) flags |= g_patches[i].flags;
    if (flags & NEEDS_UNSIGNED) {
        typedef LONG(NTAPI * Register)(ULONG, VOID(CALLBACK *)(ULONG, const DllLoaded *, PVOID), PVOID, PVOID *);
        Register reg = (Register)(void *)GetProcAddress(ntdll, "LdrRegisterDllNotification");
        PVOID cookie;
        if (!reg || reg(0, on_dll, NULL, &cookie) != 0) say("the game's loading cannot be followed");
        game_already_there();
    }
    say("ready (streamed reads: %s, table reads: %s)", streamed ? "yes" : "NO", tables ? "yes" : "NO");
    if (!streamed && !tables) problem("Windows did not let the loader follow how the game reads its files.");
    HMODULE stay2;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)(void *)DllMain, &stay2);
    HANDLE keep = CreateThread(NULL, 0, keep_first, NULL, 0, NULL);
    if (keep) CloseHandle(keep);
    return TRUE;
}
