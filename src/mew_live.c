#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "mew_live.h"

/* MSVC x64 Release std::string (32 bytes, SSO threshold = 15) */
typedef struct {
    union {
        char buf[16];
        const char* ptr;
    } u;
    uint64_t size;
    uint64_t cap;
} MsvcString;

typedef void*       (__fastcall *FnGetConsole)(void* mew_director);
typedef void        (__fastcall *FnExecuteCmd)(void* debug_console, MsvcString* cmd);
typedef MsvcString* (__fastcall *FnStrCtor)(MsvcString* out, const char* s);
typedef BOOL        (WINAPI *FnSwapBuffers)(HDC hdc);

#define CMD_Q_CAP 32
#define CMD_MAX_LEN 160

static CRITICAL_SECTION g_cs;
static int g_cs_init = 0;
static char g_q[CMD_Q_CAP][CMD_MAX_LEN];
static volatile LONG g_q_head = 0;
static volatile LONG g_q_tail = 0;
static volatile LONG g_q_count = 0;

static volatile LONG g_pending_gold = 0;
static volatile LONG g_pending_food = 0;
static volatile LONG g_live_gold = -1;
static volatile LONG g_live_food = -1;

static void**        g_director_slot = NULL;
static FnGetConsole  g_fn_get_console = NULL;
static FnExecuteCmd  g_fn_exec_cmd = NULL;
static FnStrCtor     g_fn_str_ctor = NULL;
static FnSwapBuffers g_orig_swap = NULL;

static uint32_t g_house_state_off = 0;
static uint32_t g_house_food_off  = 0;
static uint32_t g_house_gold_off  = 0;

static volatile LONG g_hooked = 0;
static volatile LONG g_console_seen = 0;
static volatile LONG g_exec_count = 0;
static char g_diag[192] = "not_init";
static char g_last_log[160] = "";

static const uint8_t* find_mem_bytes(const uint8_t* hay, size_t hlen, const uint8_t* ndl, size_t nlen) {
    if (!hay || !ndl || nlen == 0 || hlen < nlen) return NULL;
    for (size_t i = 0; i <= hlen - nlen; i++) {
        if (hay[i] == ndl[0] && memcmp(hay + i, ndl, nlen) == 0) return hay + i;
    }
    return NULL;
}

static uintptr_t find_lea_xref(const uint8_t* text_base, size_t text_sz, uintptr_t target_va) {
    if (!text_base || text_sz < 8) return 0;
    for (size_t i = 1; i + 6 <= text_sz; i++) {
        if (text_base[i] != 0x8D) continue;
        uint8_t rex = text_base[i - 1];
        if (rex != 0x48 && rex != 0x4C && rex != 0x44 && rex != 0x49) continue;
        if ((text_base[i + 1] & 0xC7) != 0x05) continue;
        int32_t disp = 0;
        memcpy(&disp, text_base + i + 2, 4);
        uintptr_t rip = (uintptr_t)(text_base + i + 6);
        if (rip + (intptr_t)disp == target_va) {
            return (uintptr_t)(text_base + i - 1);
        }
    }
    return 0;
}

static uintptr_t find_movsd_xref(const uint8_t* start, size_t len, uintptr_t target_va, size_t after_off) {
    if (!start || len < 10) return 0;
    for (size_t i = after_off; i + 8 <= len; i++) {
        if (start[i] == 0xF2 && start[i + 1] == 0x0F && start[i + 2] == 0x10 && start[i + 3] == 0x05) {
            int32_t disp = 0;
            memcpy(&disp, start + i + 4, 4);
            uintptr_t rip = (uintptr_t)(start + i + 8);
            if (rip + (intptr_t)disp == target_va) {
                return (uintptr_t)(start + i);
            }
        }
    }
    return 0;
}

static uintptr_t func_start_from_va(uintptr_t va) {
    DWORD64 base = 0;
    PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry((DWORD64)va, &base, NULL);
    if (!rf || !base) return 0;
    return (uintptr_t)(base + rf->BeginAddress);
}

static uint32_t find_mov_rsi_eax_off(const uint8_t* p, size_t max_scan) {
    for (size_t k = 0; k + 6 <= max_scan; k++) {
        if (p[k] == 0x89 && p[k + 1] == 0x86) {
            uint32_t off = 0;
            memcpy(&off, p + k + 2, 4);
            if (off > 0 && off < 0x1000) return off;
        }
    }
    return 0;
}

static void resolve_house_resource_offsets(const uint8_t* text_p, size_t text_sz,
                                           const uint8_t* rdata_p, size_t rdata_sz) {
    static const char kGoldStr[] = "house_gold";
    static const char kFoodStr[] = "house_food";
    const uint8_t* s_gold = find_mem_bytes(rdata_p, rdata_sz, (const uint8_t*)kGoldStr, sizeof(kGoldStr));
    const uint8_t* s_food = find_mem_bytes(rdata_p, rdata_sz, (const uint8_t*)kFoodStr, sizeof(kFoodStr));
    if (!s_gold || !s_food) return;

    size_t scan_off = 0;
    uintptr_t loader_fn = 0;
    uint32_t gold_off = 0;
    while (scan_off + 16 < text_sz) {
        uintptr_t ref = find_movsd_xref(text_p, text_sz, (uintptr_t)s_gold, scan_off);
        if (!ref) break;
        uint32_t cand = find_mov_rsi_eax_off((const uint8_t*)ref, 96);
        if (cand) {
            gold_off = cand;
            loader_fn = func_start_from_va(ref);
            break;
        }
        scan_off = (size_t)(ref - (uintptr_t)text_p) + 8;
    }
    if (!loader_fn || !gold_off) return;

    uintptr_t food_ref = find_movsd_xref((const uint8_t*)loader_fn, 0xA00, (uintptr_t)s_food, 0);
    uint32_t food_off = food_ref ? find_mov_rsi_eax_off((const uint8_t*)food_ref, 96) : 0;
    if (!food_off) return;

    /* Find caller of loader_fn and read `48 8B 8F/8E disp32` (mov rcx, [reg + house_state_off]) right before call */
    uint32_t state_off = 0;
    for (size_t i = 16; i + 5 <= text_sz; i++) {
        if (text_p[i] != 0xE8) continue;
        int32_t disp = 0;
        memcpy(&disp, text_p + i + 1, 4);
        uintptr_t tgt = (uintptr_t)(text_p + i + 5) + (intptr_t)disp;
        if (tgt != loader_fn) continue;
        for (size_t back = 7; back <= 20; back++) {
            const uint8_t* c = text_p + i - back;
            if (c[0] == 0x48 && c[1] == 0x8B && (c[2] == 0x8F || c[2] == 0x8E)) {
                uint32_t off = 0;
                memcpy(&off, c + 3, 4);
                if (off >= 0x100 && off < 0x2000) {
                    state_off = off;
                    break;
                }
            }
        }
        if (state_off) break;
    }

    if (state_off) {
        g_house_state_off = state_off;
        g_house_food_off = food_off;
        g_house_gold_off = gold_off;
    }
}

static int resolve_engine_symbols(void) {
    HMODULE mod = GetModuleHandleW(NULL);
    if (!mod) return 0;
    const uint8_t* base = (const uint8_t*)mod;
    const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const IMAGE_NT_HEADERS64* nt = (const IMAGE_NT_HEADERS64*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    const uint8_t *text_p = NULL, *rdata_p = NULL;
    size_t text_sz = 0, rdata_sz = 0;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (memcmp(sec[i].Name, ".text", 5) == 0) {
            text_p = base + sec[i].VirtualAddress;
            text_sz = sec[i].Misc.VirtualSize;
        } else if (memcmp(sec[i].Name, ".rdata", 6) == 0) {
            rdata_p = base + sec[i].VirtualAddress;
            rdata_sz = sec[i].Misc.VirtualSize;
        }
    }
    if (!text_p || !rdata_p) return 0;

    /* 1. Locate DebugConsole::ExecuteCommand via "Executed: " string */
    static const char kExecStr[] = "Executed: ";
    const uint8_t* s_exec = find_mem_bytes(rdata_p, rdata_sz, (const uint8_t*)kExecStr, sizeof(kExecStr));
    if (!s_exec) return 0;
    uintptr_t xref_exec = find_lea_xref(text_p, text_sz, (uintptr_t)s_exec);
    if (!xref_exec) return 0;
    uintptr_t fn_exec = func_start_from_va(xref_exec);
    if (!fn_exec) return 0;

    /* 2. Locate g_MewDirector, GetDebugConsole, and native std::string ctor via "ObtainRandomItems" */
    static const char kObtStr[] = "ObtainRandomItems";
    const uint8_t* s_obt = find_mem_bytes(rdata_p, rdata_sz, (const uint8_t*)kObtStr, sizeof(kObtStr));
    if (!s_obt) return 0;
    uintptr_t xref_obt = find_lea_xref(text_p, text_sz, (uintptr_t)s_obt);
    if (!xref_obt) return 0;
    uintptr_t fn_obt = func_start_from_va(xref_obt);
    if (!fn_obt) return 0;

    /* First `0xE8` CALL right after LEA rdx, "ObtainRandomItems" is MsvcString* ctor(out, cstr) */
    uintptr_t fn_str_ctor = 0;
    const uint8_t* obt_code = (const uint8_t*)xref_obt;
    for (size_t k = 7; k < 24; k++) {
        if (obt_code[k] == 0xE8) {
            int32_t disp = 0;
            memcpy(&disp, obt_code + k + 1, 4);
            fn_str_ctor = (uintptr_t)(obt_code + k + 5) + (intptr_t)disp;
            break;
        }
    }

    /* First `48 8B 0D disp32` (mov rcx, [rip+disp32]) in fn_obt loads g_MewDirector */
    uintptr_t dir_slot = 0;
    const uint8_t* p = (const uint8_t*)fn_obt;
    for (size_t k = 0; k < 120; k++) {
        if (p[k] == 0x48 && p[k + 1] == 0x8B && p[k + 2] == 0x0D) {
            int32_t disp = 0;
            memcpy(&disp, p + k + 3, 4);
            dir_slot = (uintptr_t)(p + k + 7) + (intptr_t)disp;
            break;
        }
    }

    /* Nearest `49 8B CC E8 disp32` (mov rcx, r12; call GetDebugConsole) before xref_obt */
    uintptr_t fn_get_dc = 0;
    if (xref_obt > fn_obt + 16) {
        const uint8_t* q = (const uint8_t*)xref_obt;
        size_t max_back = (size_t)(xref_obt - fn_obt);
        if (max_back > 512) max_back = 512;
        for (size_t back = 8; back < max_back; back++) {
            const uint8_t* c = q - back;
            if (c[0] == 0x49 && c[1] == 0x8B && c[2] == 0xCC && c[3] == 0xE8) {
                int32_t disp = 0;
                memcpy(&disp, c + 4, 4);
                fn_get_dc = (uintptr_t)(c + 8) + (intptr_t)disp;
                break;
            }
        }
    }

    if (!dir_slot || !fn_get_dc || !fn_str_ctor) return 0;
    g_fn_exec_cmd = (FnExecuteCmd)fn_exec;
    g_fn_str_ctor = (FnStrCtor)fn_str_ctor;
    g_director_slot = (void**)dir_slot;
    g_fn_get_console = (FnGetConsole)fn_get_dc;

    resolve_house_resource_offsets(text_p, text_sz, rdata_p, rdata_sz);
    return 1;
}

static void capture_console_log(void* dc) {
    if (!dc) return;
    const MsvcString* beg = *(const MsvcString* const*)((const uint8_t*)dc + 0xC8);
    const MsvcString* end = *(const MsvcString* const*)((const uint8_t*)dc + 0xD0);
    if (!beg || !end || end <= beg || (size_t)(end - beg) > 8192) return;
    const MsvcString* last = end - 1;
    const char* txt = (last->cap > 15) ? last->u.ptr : last->u.buf;
    if (!txt || last->size == 0 || last->size > 2048) return;
    size_t n = (last->size < sizeof(g_last_log) - 1) ? (size_t)last->size : (sizeof(g_last_log) - 1);
    EnterCriticalSection(&g_cs);
    memcpy(g_last_log, txt, n);
    g_last_log[n] = 0;
    for (size_t i = 0; i < n; i++) {
        if (g_last_log[i] == '\r' || g_last_log[i] == '\n') g_last_log[i] = ' ';
    }
    LeaveCriticalSection(&g_cs);
}

static int is_readable_ptr(const void* ptr, size_t len) {
    if (!ptr || (uintptr_t)ptr < 0x10000ULL) return 0;
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    DWORD p = mbi.Protect & 0xFF;
    if (p == PAGE_NOACCESS || p == PAGE_EXECUTE || (mbi.Protect & PAGE_GUARD)) return 0;
    uintptr_t end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    return ((uintptr_t)ptr + len <= end) ? 1 : 0;
}

static int is_writable_ptr(const void* ptr, size_t len) {
    if (!ptr || (uintptr_t)ptr < 0x10000ULL) return 0;
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    DWORD p = mbi.Protect & 0xFF;
    if (p != PAGE_READWRITE && p != PAGE_EXECUTE_READWRITE && p != PAGE_WRITECOPY && p != PAGE_EXECUTE_WRITECOPY) return 0;
    if (mbi.Protect & PAGE_GUARD) return 0;
    uintptr_t end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    return ((uintptr_t)ptr + len <= end) ? 1 : 0;
}

static void sync_house_resources_main_thread(void* dir) {
    if (!dir || !g_house_state_off || !g_house_gold_off || !g_house_food_off) return;
    const uint8_t* hs_slot = (const uint8_t*)dir + g_house_state_off;
    if (!is_readable_ptr(hs_slot, sizeof(uint8_t*))) return;
    uint8_t* hs = NULL;
    memcpy(&hs, hs_slot, sizeof(hs));
    if (!hs) return;
    int32_t* p_food = (int32_t*)(hs + g_house_food_off);
    int32_t* p_gold = (int32_t*)(hs + g_house_gold_off);
    if (!is_writable_ptr(p_food, sizeof(int32_t)) || !is_writable_ptr(p_gold, sizeof(int32_t))) return;

    LONG dg = InterlockedExchange(&g_pending_gold, 0);
    if (dg != 0) {
        int32_t nv = *p_gold + (int32_t)dg;
        *p_gold = (nv < 0) ? 0 : nv;
    }
    LONG df = InterlockedExchange(&g_pending_food, 0);
    if (df != 0) {
        int32_t nv = *p_food + (int32_t)df;
        *p_food = (nv < 0) ? 0 : nv;
    }
    InterlockedExchange(&g_live_gold, *p_gold);
    InterlockedExchange(&g_live_food, *p_food);
}

static BOOL WINAPI hooked_swap_buffers(HDC hdc) {
    if (g_director_slot && g_fn_get_console && g_fn_exec_cmd && g_fn_str_ctor) {
        void* dir = *g_director_slot;
        if (dir) {
            sync_house_resources_main_thread(dir);
            if (g_q_count > 0) {
                char cmd[CMD_MAX_LEN];
                int has_cmd = 0;
                EnterCriticalSection(&g_cs);
                if (g_q_count > 0) {
                    strncpy(cmd, g_q[g_q_head], CMD_MAX_LEN - 1);
                    cmd[CMD_MAX_LEN - 1] = 0;
                    g_q_head = (g_q_head + 1) % CMD_Q_CAP;
                    g_q_count--;
                    has_cmd = 1;
                }
                LeaveCriticalSection(&g_cs);
                if (has_cmd) {
                    void* dc = g_fn_get_console(dir);
                    if (dc) {
                        InterlockedExchange(&g_console_seen, 1);
                        MsvcString ms;
                        g_fn_str_ctor(&ms, cmd);
                        g_fn_exec_cmd(dc, &ms);
                        capture_console_log(dc);
                        InterlockedIncrement(&g_exec_count);
                    }
                }
            } else if (!g_console_seen) {
                if (g_fn_get_console(dir)) {
                    InterlockedExchange(&g_console_seen, 1);
                }
            }
        }
    }
    return g_orig_swap ? g_orig_swap(hdc) : TRUE;
}

static int install_iat_swap_hook(void) {
    HMODULE mod = GetModuleHandleW(NULL);
    if (!mod) return 0;
    uint8_t* base = (uint8_t*)mod;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(base + dos->e_lfanew);
    DWORD imp_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!imp_rva) return 0;

    IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + imp_rva);
    for (; imp->Name; imp++) {
        const char* dll = (const char*)(base + imp->Name);
        if (_stricmp(dll, "GDI32.dll") != 0) continue;

        IMAGE_THUNK_DATA64* orig = (IMAGE_THUNK_DATA64*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        IMAGE_THUNK_DATA64* iat  = (IMAGE_THUNK_DATA64*)(base + imp->FirstThunk);
        for (; orig->u1.AddressOfData; orig++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL64(orig->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + orig->u1.AddressOfData);
            if (strcmp((const char*)ibn->Name, "SwapBuffers") != 0) continue;

            DWORD old_prot = 0;
            if (!VirtualProtect(&iat->u1.Function, sizeof(ULONGLONG), PAGE_READWRITE, &old_prot)) return 0;
            g_orig_swap = (FnSwapBuffers)(uintptr_t)iat->u1.Function;
            iat->u1.Function = (ULONGLONG)(uintptr_t)hooked_swap_buffers;
            VirtualProtect(&iat->u1.Function, sizeof(ULONGLONG), old_prot, &old_prot);
            return 1;
        }
    }
    return 0;
}

void mew_live_init(void) {
    if (!g_cs_init) {
        InitializeCriticalSection(&g_cs);
        g_cs_init = 1;
    }
    if (!resolve_engine_symbols()) {
        snprintf(g_diag, sizeof(g_diag), "sym_not_found");
        return;
    }
    if (!install_iat_swap_hook()) {
        snprintf(g_diag, sizeof(g_diag), "iat_failed");
        return;
    }
    InterlockedExchange(&g_hooked, 1);
    snprintf(g_diag, sizeof(g_diag), "ok_hs=%X_f=%X_g=%X",
             g_house_state_off, g_house_food_off, g_house_gold_off);
}

void mew_live_exec(const char* cmd) {
    if (!cmd || !cmd[0] || !g_hooked || !g_cs_init) return;
    EnterCriticalSection(&g_cs);
    if (g_q_count < CMD_Q_CAP) {
        strncpy(g_q[g_q_tail], cmd, CMD_MAX_LEN - 1);
        g_q[g_q_tail][CMD_MAX_LEN - 1] = 0;
        g_q_tail = (g_q_tail + 1) % CMD_Q_CAP;
        g_q_count++;
    }
    LeaveCriticalSection(&g_cs);
}

void mew_live_add_house_gold(int delta) {
    if (!g_hooked) return;
    InterlockedExchangeAdd(&g_pending_gold, (LONG)delta);
    char buf[48];
    snprintf(buf, sizeof(buf), "ObtainCoins %d", delta);
    mew_live_exec(buf);
}

void mew_live_add_house_food(int delta) {
    if (!g_hooked) return;
    InterlockedExchangeAdd(&g_pending_food, (LONG)delta);
    char buf[48];
    snprintf(buf, sizeof(buf), "ObtainFood %d", delta);
    mew_live_exec(buf);
}

int mew_live_get_house_resources(int* gold_out, int* food_out) {
    LONG g = g_live_gold;
    LONG f = g_live_food;
    if (g < 0 || f < 0) return 0;
    if (gold_out) *gold_out = (int)g;
    if (food_out) *food_out = (int)f;
    return 1;
}

int mew_live_is_ready(void) {
    return (g_hooked && g_console_seen) ? 1 : 0;
}

int mew_live_exec_count(void) {
    return (int)g_exec_count;
}

const char* mew_live_diag(void) {
    return g_diag;
}

const char* mew_live_last_log(void) {
    return g_last_log;
}
