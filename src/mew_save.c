#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sqlite3.h"
#include "mew_lz4.h"
#include "mew_save.h"

typedef struct {
    int cat_id;
    char room[32];
    double xyz[3];
} HouseCatRef;

static void wide_to_utf8(const wchar_t* w, char* out, int out_cap) {
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, out_cap, NULL, NULL);
}

static void ensure_dir_w(const wchar_t* dir) {
    CreateDirectoryW(dir, NULL);
}

static uint32_t read_u32_le(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_i32_le(const uint8_t* p) {
    return (int32_t)read_u32_le(p);
}

static void write_i32_le(uint8_t* p, int val) {
    uint32_t v = (uint32_t)(int32_t)val;
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static int find_bytes(const uint8_t* buf, int len, const uint8_t* pat, int plen) {
    for (int i = 0; i <= len - plen; i++) {
        if (memcmp(buf + i, pat, (size_t)plen) == 0) return i;
    }
    return -1;
}

static int find_save_file_slot(int desired_slot, wchar_t* out_path, int cap, int* out_slot) {
    wchar_t env_p[512];
    DWORD n = GetEnvironmentVariableW(L"MEW_LAB_SAVE_PATH", env_p, 512);
    if (n > 0 && n < 512 && GetFileAttributesW(env_p) != INVALID_FILE_ATTRIBUTES) {
        wcsncpy(out_path, env_p, (size_t)cap - 1);
        out_path[cap - 1] = 0;
        if (out_slot) *out_slot = desired_slot > 0 ? desired_slot : 1;
        return 1;
    }

    wchar_t appdata[512];
    if (!GetEnvironmentVariableW(L"APPDATA", appdata, 512)) return 0;
    wchar_t root[512];
    _snwprintf(root, 512, L"%ls\\Glaiel Games\\Mewgenics\\*", appdata);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(root, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;

    int found = 0;
    int slots_to_try[3] = { 1, 2, 3 };
    int try_count = 3;
    if (desired_slot >= 1 && desired_slot <= 3) {
        slots_to_try[0] = desired_slot;
        try_count = 1;
    }

    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (fd.cFileName[0] == L'.') continue;
        for (int si = 0; si < try_count; si++) {
            int s = slots_to_try[si];
            wchar_t cand[512];
            _snwprintf(cand, 512, L"%ls\\Glaiel Games\\Mewgenics\\%ls\\saves\\steamcampaign0%d.sav", appdata, fd.cFileName, s);
            if (GetFileAttributesW(cand) != INVALID_FILE_ATTRIBUTES) {
                wcsncpy(out_path, cand, (size_t)cap - 1);
                out_path[cap - 1] = 0;
                if (out_slot) *out_slot = s;
                found = 1;
                break;
            }
        }
        if (found) break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

static void setup_backup_paths(MewSaveData* sd) {
    wcsncpy(sd->backup_dir, sd->save_path, 511);
    sd->backup_dir[511] = 0;
    wchar_t* sl = wcsrchr(sd->backup_dir, L'\\');
    if (sl) wcscpy(sl + 1, L"LabBackups");
    _snwprintf(sd->undo_path, 512, L"%ls\\AutoBeforeEdit_S%d.sav", sd->backup_dir, sd->save_slot > 0 ? sd->save_slot : 1);
}

static void ensure_undo_snapshot(MewSaveData* sd) {
    if (!sd->loaded || sd->undo_path[0] == 0) return;
    if (GetFileAttributesW(sd->undo_path) == INVALID_FILE_ATTRIBUTES) {
        ensure_dir_w(sd->backup_dir);
        CopyFileW(sd->save_path, sd->undo_path, FALSE);
    }
}

static int locate_stats_offset(const uint8_t* dec, int dec_len, int dm) {
    static const int deltas[] = { -110, -109, -112, -108, -116, -104 };
    for (size_t d = 0; d < sizeof(deltas) / sizeof(deltas[0]); d++) {
        int off = dm + deltas[d];
        if (off < 0 || off + 84 > dec_len) continue;
        int ok = 1, sum = 0;
        for (int i = 0; i < 7; i++) {
            int v = read_i32_le(dec + off + i * 4);
            if (v < 1 || v > 20) { ok = 0; break; }
            sum += v;
        }
        if (ok && sum >= 14 && sum <= 140) return off;
    }
    return -1;
}

/* Walks slots from DefaultMove and extracts active abilities (2,3) and disorder offsets/strings (14,16). */
static void scan_skill_and_disorder_slots(
    const uint8_t* dec, int got, int dm,
    char* ab1, char* ab2, char* dis1, char* dis2,
    int* dis1_off, int* dis2_off
) {
    if (dis1_off) *dis1_off = -1;
    if (dis2_off) *dis2_off = -1;
    int pos = dm;
    /* Slots 0..9: 10 plain u64-prefixed ASCII strings (DefaultMove, Basic, 4 actives, 4 inherited) */
    for (int si = 0; si < 10 && pos + 8 <= got; si++) {
        uint32_t sl = read_u32_le(dec + pos);
        uint32_t sh = read_u32_le(dec + pos + 4);
        if (sh != 0 || sl > 64 || pos + 8 + (int)sl > got) return;
        if (si == 2 && ab1) {
            int cp = sl < 31 ? (int)sl : 31;
            memcpy(ab1, dec + pos + 8, (size_t)cp);
            ab1[cp] = 0;
            if (strcmp(ab1, "None") == 0) ab1[0] = 0;
        }
        if (si == 3 && ab2) {
            int cp = sl < 31 ? (int)sl : 31;
            memcpy(ab2, dec + pos + 8, (size_t)cp);
            ab2[cp] = 0;
            if (strcmp(ab2, "None") == 0) ab2[0] = 0;
        }
        pos += 8 + (int)sl;
    }
    /* Next 4 entries: Passive1+u32, Passive2+u32, Disorder1+u32, Disorder2+u32 */
    for (int pi = 0; pi < 4 && pos + 12 <= got; pi++) {
        uint32_t sl = read_u32_le(dec + pos);
        uint32_t sh = read_u32_le(dec + pos + 4);
        if (sh != 0 || sl > 64 || pos + 8 + (int)sl + 4 > got) return;
        if (pi == 2) {
            if (dis1_off) *dis1_off = pos;
            if (dis1) {
                int cp = sl < 31 ? (int)sl : 31;
                memcpy(dis1, dec + pos + 8, (size_t)cp);
                dis1[cp] = 0;
                if (strcmp(dis1, "None") == 0) dis1[0] = 0;
            }
        } else if (pi == 3) {
            if (dis2_off) *dis2_off = pos;
            if (dis2) {
                int cp = sl < 31 ? (int)sl : 31;
                memcpy(dis2, dec + pos + 8, (size_t)cp);
                dis2[cp] = 0;
                if (strcmp(dis2, "None") == 0) dis2[0] = 0;
            }
        }
        pos += 8 + (int)sl + 4;
    }
}

static void parse_cat_record(int key_id, const uint8_t* blob, int blob_len, MewCatInfo* out) {
    memset(out, 0, sizeof(*out));
    out->key_id = key_id;
    out->stats_offset = -1;
    out->house_order = 9999;
    strcpy(out->cat_class, "Colorless");
    wcscpy(out->name, L"Cat");
    if (blob_len < 12) return;

    uint32_t raw_len = read_u32_le(blob);
    if (raw_len < 64 || raw_len > 65536) return;
    uint8_t* dec = (uint8_t*)malloc(raw_len + 16);
    if (!dec) return;
    int got = mew_lz4_decompress(blob + 4, (size_t)(blob_len - 4), dec, raw_len + 16);
    if (got < 64) { free(dec); return; }

    uint32_t nlen = read_u32_le(dec + 12);
    if (nlen > 0 && nlen < 60 && (int)(20 + nlen * 2) <= got) {
        for (uint32_t i = 0; i < nlen; i++) {
            out->name[i] = (wchar_t)((uint16_t)dec[20 + i * 2] | ((uint16_t)dec[20 + i * 2 + 1] << 8));
        }
        out->name[nlen] = 0;
        int sex_off = 20 + (int)nlen * 2 + 8;
        if (sex_off + 4 <= got) {
            out->is_female = (read_u32_le(dec + sex_off) == 1) ? 1 : 0;
        }
    }

    static const uint8_t dm_pat[] = { 0x0b,0,0,0,0,0,0,0,'D','e','f','a','u','l','t','M','o','v','e' };
    int dm = find_bytes(dec, got, dm_pat, (int)sizeof(dm_pat));
    if (dm > 120) {
        int soff = locate_stats_offset(dec, got, dm);
        out->stats_offset = soff;
        if (soff >= 0) {
            for (int i = 0; i < 7; i++) {
                out->base_stats[i]  = read_i32_le(dec + soff + i * 4);
                out->mod_stats[i]   = read_i32_le(dec + soff + 28 + i * 4);
                out->extra_stats[i] = read_i32_le(dec + soff + 56 + i * 4);
                if (out->extra_stats[i] < 0) out->has_injuries = 1;
            }
        }
        scan_skill_and_disorder_slots(dec, got, dm, out->ability1, out->ability2, out->disorder1, out->disorder2, NULL, NULL);
        if (out->disorder1[0] || out->disorder2[0]) out->has_disorders = 1;

        static const char* classes[] = {
            "Necromancer", "Tinkerer", "Butcher", "Fighter", "Hunter",
            "Psychic", "Cleric", "Jester", "Medic", "Thief",
            "Druid", "Mage", "Tank", "Monk", "Colorless"
        };
        for (size_t ci = 0; ci < sizeof(classes) / sizeof(classes[0]); ci++) {
            int clen = (int)strlen(classes[ci]);
            if (find_bytes(dec + dm, got - dm, (const uint8_t*)classes[ci], clen) >= 0) {
                strncpy(out->cat_class, classes[ci], 31);
                out->cat_class[31] = 0;
                break;
            }
        }
    }
    free(dec);
}

static int parse_house_state_blob(const uint8_t* hs, int hlen, HouseCatRef* out_refs, int max_refs) {
    if (!hs || hlen < 12) return 0;
    uint32_t cnt = read_u32_le(hs + 4);
    int pos = 8;
    int out_n = 0;
    for (uint32_t i = 0; i < cnt && out_n < max_refs && pos + 16 <= hlen; i++) {
        int cid = read_i32_le(hs + pos);
        uint32_t slen = read_u32_le(hs + pos + 8);
        uint32_t sh = read_u32_le(hs + pos + 12);
        if (sh != 0 || slen > 63 || pos + 16 + (int)slen + 24 > hlen) break;
        out_refs[out_n].cat_id = cid;
        int cp = slen < 31 ? (int)slen : 31;
        memcpy(out_refs[out_n].room, hs + pos + 16, (size_t)cp);
        out_refs[out_n].room[cp] = 0;
        memcpy(out_refs[out_n].xyz, hs + pos + 16 + (int)slen, 24);
        out_n++;
        pos += 16 + (int)slen + 24;
    }
    return out_n;
}

static uint8_t* serialize_house_state_blob(uint32_t ver, const HouseCatRef* refs, int cnt, int* out_len) {
    int cap = 16 + cnt * 80;
    uint8_t* buf = (uint8_t*)malloc((size_t)cap);
    if (!buf) return NULL;
    write_i32_le(buf, (int)ver);
    write_i32_le(buf + 4, cnt);
    int pos = 8;
    for (int i = 0; i < cnt; i++) {
        uint32_t slen = (uint32_t)strlen(refs[i].room);
        write_i32_le(buf + pos, refs[i].cat_id);
        write_i32_le(buf + pos + 4, 0);
        write_i32_le(buf + pos + 8, (int)slen);
        write_i32_le(buf + pos + 12, 0);
        memcpy(buf + pos + 16, refs[i].room, slen);
        memcpy(buf + pos + 16 + slen, refs[i].xyz, 24);
        pos += 16 + (int)slen + 24;
    }
    if (out_len) *out_len = pos;
    return buf;
}

static int parse_pedigree_blob(const uint8_t* ped, int plen, MewPedigreeNode* out, int max_out) {
    if (!ped || plen < 48) return 0;
    uint64_t cap = 0;
    memcpy(&cap, ped + 16, 8);
    if (cap == 0 || cap > 4095) return 0;
    int buckets = (int)(cap + 1);
    int base = 24 + buckets + 16;
    if (base + buckets * 32 > plen) return 0;
    int n = 0;
    for (int i = 0; i < buckets && n < max_out; i++) {
        if (ped[24 + i] < 0x80) {
            int64_t cid = 0, pa = -1, pb = -1;
            memcpy(&cid, ped + base + i * 32, 8);
            memcpy(&pa,  ped + base + i * 32 + 8, 8);
            memcpy(&pb,  ped + base + i * 32 + 16, 8);
            out[n].cat_id   = (int)cid;
            out[n].parent_a = (int)pa;
            out[n].parent_b = (int)pb;
            n++;
        }
    }
    return n;
}

static const MewPedigreeNode* find_ped_node(const MewSaveData* sd, int cat_id) {
    if (cat_id <= 0) return NULL;
    for (int i = 0; i < sd->ped_count; i++) {
        if (sd->pedigree[i].cat_id == cat_id) return &sd->pedigree[i];
    }
    return NULL;
}

static double calc_kinship_rec(const MewSaveData* sd, int a, int b, int depth) {
    if (a <= 0 || b <= 0 || depth > 9) return 0.0;
    const MewPedigreeNode* na = find_ped_node(sd, a);
    const MewPedigreeNode* nb = find_ped_node(sd, b);
    if (!na || !nb) return 0.0;
    if (a == b) {
        return 0.5 * (1.0 + calc_kinship_rec(sd, na->parent_a, na->parent_b, depth + 1));
    }
    if (a > b) {
        return 0.5 * (calc_kinship_rec(sd, na->parent_a, b, depth + 1)
                    + calc_kinship_rec(sd, na->parent_b, b, depth + 1));
    }
    return 0.5 * (calc_kinship_rec(sd, a, nb->parent_a, depth + 1)
                + calc_kinship_rec(sd, a, nb->parent_b, depth + 1));
}

int mew_save_pair_inbreeding_x10(const MewSaveData* sd, int idx_a, int idx_b) {
    if (!sd || !sd->loaded) return 0;
    if (idx_a < 0 || idx_a >= sd->cat_count || idx_b < 0 || idx_b >= sd->cat_count) return 0;
    double f = calc_kinship_rec(sd, sd->cats[idx_a].key_id, sd->cats[idx_b].key_id, 0);
    int pct10 = (int)(f * 1000.0 + 0.5);
    if (pct10 < 0) pct10 = 0;
    if (pct10 > 1000) pct10 = 1000;
    return pct10;
}

static int cmp_cats_house_first(const void* a, const void* b) {
    const MewCatInfo* ca = (const MewCatInfo*)a;
    const MewCatInfo* cb = (const MewCatInfo*)b;
    if (ca->in_house != cb->in_house) return cb->in_house - ca->in_house;
    if (ca->in_house) return ca->house_order - cb->house_order;
    return cb->key_id - ca->key_id; /* newest archive cats first */
}

void mew_save_init(MewSaveData* sd) {
    memset(sd, 0, sizeof(*sd));
    if (find_save_file_slot(0, sd->save_path, 512, &sd->save_slot)) {
        setup_backup_paths(sd);
        mew_save_reload(sd);
    }
}

int mew_save_select_slot(MewSaveData* sd, int slot) {
    if (slot < 1 || slot > 3) return 0;
    wchar_t new_path[512];
    int got_slot = slot;
    if (!find_save_file_slot(slot, new_path, 512, &got_slot)) return 0;
    wcsncpy(sd->save_path, new_path, 511);
    sd->save_path[511] = 0;
    sd->save_slot = got_slot;
    setup_backup_paths(sd);
    return mew_save_reload(sd);
}

int mew_save_reload(MewSaveData* sd) {
    if (sd->save_path[0] == 0) return 0;
    char utf8_path[1024];
    wide_to_utf8(sd->save_path, utf8_path, sizeof(utf8_path));

    sqlite3* db = NULL;
    if (sqlite3_open_v2(utf8_path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 1500);

    sqlite3_stmt* st = NULL;
    if (sqlite3_prepare_v2(db, "SELECT key, data FROM properties", -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            const char* k = (const char*)sqlite3_column_text(st, 0);
            int v = sqlite3_column_int(st, 1);
            if (!k) continue;
            if (strcmp(k, "current_day") == 0) sd->current_day = v;
            else if (strcmp(k, "house_gold") == 0) sd->house_gold = v;
            else if (strcmp(k, "house_food") == 0) sd->house_food = v;
            else if (strcmp(k, "blank_collars") == 0) sd->blank_collars = v;
            else if (strcmp(k, "adventure_coins") == 0) sd->adventure_coins = v;
            else if (strcmp(k, "adventure_food") == 0) sd->adventure_food = v;
            else if (strcmp(k, "house_storage_upgrades") == 0) sd->storage_upgrades = v;
            else if (strcmp(k, "catinfo_unlock_basestats") == 0) sd->unlock_basestats = v;
            else if (strcmp(k, "catinfo_unlock_inbreeding") == 0) sd->unlock_inbreeding = v;
            else if (strcmp(k, "savescumlocation") == 0) sd->savescum_flag = v;
        }
        sqlite3_finalize(st);
    }

    HouseCatRef hrefs[128];
    int href_count = 0;
    if (sqlite3_prepare_v2(db, "SELECT data FROM files WHERE key = 'house_state'", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            const uint8_t* hs = (const uint8_t*)sqlite3_column_blob(st, 0);
            int hlen = sqlite3_column_bytes(st, 0);
            href_count = parse_house_state_blob(hs, hlen, hrefs, 128);
        }
        sqlite3_finalize(st);
    }

    sd->cat_count = 0;
    sd->house_cat_count = 0;
    sd->sick_house_count = 0;
    if (sqlite3_prepare_v2(db, "SELECT key, data FROM cats ORDER BY key ASC", -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW && sd->cat_count < MEW_MAX_CATS) {
            int key_id = sqlite3_column_int(st, 0);
            const uint8_t* blob = (const uint8_t*)sqlite3_column_blob(st, 1);
            int blen = sqlite3_column_bytes(st, 1);
            if (blob && blen > 12) {
                MewCatInfo* ci = &sd->cats[sd->cat_count];
                parse_cat_record(key_id, blob, blen, ci);
                for (int hi = 0; hi < href_count; hi++) {
                    if (hrefs[hi].cat_id == key_id) {
                        ci->in_house = 1;
                        ci->house_order = hi;
                        strncpy(ci->room, hrefs[hi].room, 31);
                        ci->room[31] = 0;
                        sd->house_cat_count++;
                        if (ci->has_injuries || ci->has_disorders) sd->sick_house_count++;
                        break;
                    }
                }
                sd->cat_count++;
            }
        }
        sqlite3_finalize(st);
    }

    sd->ped_count = 0;
    if (sqlite3_prepare_v2(db, "SELECT data FROM files WHERE key = 'pedigree'", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            const uint8_t* ped = (const uint8_t*)sqlite3_column_blob(st, 0);
            int plen = sqlite3_column_bytes(st, 0);
            sd->ped_count = parse_pedigree_blob(ped, plen, sd->pedigree, MEW_MAX_PEDIGREE);
        }
        sqlite3_finalize(st);
    }

    if (sd->cat_count > 1) {
        qsort(sd->cats, (size_t)sd->cat_count, sizeof(MewCatInfo), cmp_cats_house_first);
    }

    sqlite3_close(db);
    sd->loaded = 1;

    /* Count distinct M+F house pairs with real inbreeding risk (F > 0) */
    sd->inbred_house_pairs = 0;
    for (int i = 0; i < sd->cat_count; i++) {
        if (!sd->cats[i].in_house || !sd->cats[i].is_female) continue;
        for (int j = 0; j < sd->cat_count; j++) {
            if (!sd->cats[j].in_house || sd->cats[j].is_female) continue;
            if (mew_save_pair_inbreeding_x10(sd, i, j) > 0) sd->inbred_house_pairs++;
        }
    }
    return 1;
}

int mew_save_set_prop(MewSaveData* sd, const char* key, int value) {
    if (!sd->loaded) return 0;
    ensure_undo_snapshot(sd);
    char utf8_path[1024];
    wide_to_utf8(sd->save_path, utf8_path, sizeof(utf8_path));
    sqlite3* db = NULL;
    if (sqlite3_open_v2(utf8_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 2000);
    sqlite3_stmt* st = NULL;
    int ok = 0;
    if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO properties(key, data) VALUES(?, ?)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 2, value);
        if (sqlite3_step(st) == SQLITE_DONE) ok = 1;
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    if (ok) mew_save_reload(sd);
    return ok;
}

int mew_save_add_prop(MewSaveData* sd, const char* key, int delta, int min_val, int max_val) {
    if (!sd->loaded) return 0;
    int cur = 0;
    if (strcmp(key, "house_gold") == 0) cur = sd->house_gold;
    else if (strcmp(key, "house_food") == 0) cur = sd->house_food;
    else if (strcmp(key, "blank_collars") == 0) cur = sd->blank_collars;
    else if (strcmp(key, "adventure_coins") == 0) cur = sd->adventure_coins;
    else if (strcmp(key, "adventure_food") == 0) cur = sd->adventure_food;
    else if (strcmp(key, "house_storage_upgrades") == 0) cur = sd->storage_upgrades;
    int nv = cur + delta;
    if (nv < min_val) nv = min_val;
    if (nv > max_val) nv = max_val;
    return mew_save_set_prop(sd, key, nv);
}

/* Replaces a single u64-len-prefixed ASCII slot at `slot_off` with "None" (u64=4 + "None"), returning new length. */
static int replace_slot_with_none(uint8_t** pbuf, int cur_len, int slot_off) {
    uint8_t* buf = *pbuf;
    if (slot_off < 0 || slot_off + 8 > cur_len) return cur_len;
    uint32_t old_sl = read_u32_le(buf + slot_off);
    uint32_t sh = read_u32_le(buf + slot_off + 4);
    if (sh != 0 || old_sl > 64 || slot_off + 8 + (int)old_sl > cur_len) return cur_len;
    if (old_sl == 4 && memcmp(buf + slot_off + 8, "None", 4) == 0) return cur_len;

    int new_len = cur_len - (int)old_sl + 4;
    uint8_t* nbuf = (uint8_t*)malloc((size_t)new_len + 16);
    if (!nbuf) return cur_len;

    memcpy(nbuf, buf, (size_t)slot_off);
    write_i32_le(nbuf + slot_off, 4);
    write_i32_le(nbuf + slot_off + 4, 0);
    memcpy(nbuf + slot_off + 8, "None", 4);
    int tail_src = slot_off + 8 + (int)old_sl;
    int tail_len = cur_len - tail_src;
    if (tail_len > 0) memcpy(nbuf + slot_off + 12, buf + tail_src, (size_t)tail_len);

    free(buf);
    *pbuf = nbuf;
    return new_len;
}

static int edit_cat_in_db(sqlite3* db, const MewCatInfo* ci, int mode) {
    if (ci->stats_offset < 0) return 0;
    sqlite3_stmt* st = NULL;
    uint8_t* raw_blob = NULL;
    int raw_blen = 0;
    if (sqlite3_prepare_v2(db, "SELECT data FROM cats WHERE key = ?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, ci->key_id);
        if (sqlite3_step(st) == SQLITE_ROW) {
            raw_blen = sqlite3_column_bytes(st, 0);
            raw_blob = (uint8_t*)malloc((size_t)raw_blen);
            if (raw_blob) memcpy(raw_blob, sqlite3_column_blob(st, 0), (size_t)raw_blen);
        }
        sqlite3_finalize(st);
    }
    if (!raw_blob || raw_blen < 12) { free(raw_blob); return 0; }

    uint32_t ulen = read_u32_le(raw_blob);
    uint8_t* dec = (uint8_t*)malloc(ulen + 32);
    int got = dec ? mew_lz4_decompress(raw_blob + 4, (size_t)(raw_blen - 4), dec, ulen + 32) : -1;
    free(raw_blob);
    if (got < ci->stats_offset + 84) { free(dec); return 0; }

    for (int i = 0; i < 7; i++) {
        int b = read_i32_le(dec + ci->stats_offset + i * 4);
        int e = read_i32_le(dec + ci->stats_offset + 56 + i * 4);
        if (mode == 0) { if (b < 10) b++; write_i32_le(dec + ci->stats_offset + i * 4, b); }
        else if (mode == 1) { if (b < 7) b = 7; write_i32_le(dec + ci->stats_offset + i * 4, b); }
        else if (mode == 2) { if (e < 0) write_i32_le(dec + ci->stats_offset + 56 + i * 4, 0); }
    }

    if (mode == 2) {
        static const uint8_t dm_pat[] = { 0x0b,0,0,0,0,0,0,0,'D','e','f','a','u','l','t','M','o','v','e' };
        int dm = find_bytes(dec, got, dm_pat, (int)sizeof(dm_pat));
        if (dm > 0) {
            int d1 = -1, d2 = -1;
            scan_skill_and_disorder_slots(dec, got, dm, NULL, NULL, NULL, NULL, &d1, &d2);
            /* Replace d2 first so d1 offset stays valid! */
            if (d2 >= 0) got = replace_slot_with_none(&dec, got, d2);
            if (d1 >= 0) got = replace_slot_with_none(&dec, got, d1);
        }
    }

    size_t out_cap = (size_t)got + (size_t)got / 255 + 64;
    uint8_t* enc = (uint8_t*)malloc(out_cap);
    int enc_len = enc ? mew_lz4_compress_store(dec, (size_t)got, enc + 4, out_cap - 4) : -1;
    free(dec);
    int ok = 0;
    if (enc && enc_len > 0) {
        write_i32_le(enc, got);
        if (sqlite3_prepare_v2(db, "UPDATE cats SET data = ? WHERE key = ?", -1, &st, NULL) == SQLITE_OK) {
            sqlite3_bind_blob(st, 1, enc, enc_len + 4, SQLITE_TRANSIENT);
            sqlite3_bind_int(st, 2, ci->key_id);
            if (sqlite3_step(st) == SQLITE_DONE) ok = 1;
            sqlite3_finalize(st);
        }
    }
    free(enc);
    return ok;
}

int mew_save_edit_cat(MewSaveData* sd, int cat_index, int mode) {
    if (!sd->loaded || cat_index < 0 || cat_index >= sd->cat_count) return 0;
    ensure_undo_snapshot(sd);
    char utf8_path[1024];
    wide_to_utf8(sd->save_path, utf8_path, sizeof(utf8_path));
    sqlite3* db = NULL;
    if (sqlite3_open_v2(utf8_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 2000);
    int ok = edit_cat_in_db(db, &sd->cats[cat_index], mode);
    sqlite3_close(db);
    if (ok) mew_save_reload(sd);
    return ok;
}

int mew_save_cure_all_house(MewSaveData* sd) {
    if (!sd->loaded) return 0;
    ensure_undo_snapshot(sd);
    char utf8_path[1024];
    wide_to_utf8(sd->save_path, utf8_path, sizeof(utf8_path));
    sqlite3* db = NULL;
    if (sqlite3_open_v2(utf8_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 2000);
    sqlite3_exec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL);
    int cured = 0;
    for (int i = 0; i < sd->cat_count; i++) {
        if (sd->cats[i].in_house && (sd->cats[i].has_injuries || sd->cats[i].has_disorders)) {
            if (edit_cat_in_db(db, &sd->cats[i], 2)) cured++;
        }
    }
    sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL);
    sqlite3_close(db);
    if (cured > 0) mew_save_reload(sd);
    return cured;
}

static int update_house_state_db(sqlite3* db, const HouseCatRef* refs, int cnt, uint32_t ver) {
    int out_len = 0;
    uint8_t* blob = serialize_house_state_blob(ver, refs, cnt, &out_len);
    if (!blob) return 0;
    sqlite3_stmt* st = NULL;
    int ok = 0;
    if (sqlite3_prepare_v2(db, "UPDATE files SET data = ? WHERE key = 'house_state'", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_blob(st, 1, blob, out_len, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_DONE) ok = 1;
        sqlite3_finalize(st);
    }
    free(blob);
    return ok;
}

int mew_save_resurrect_cat(MewSaveData* sd, int cat_index) {
    if (!sd || !sd->loaded || cat_index < 0 || cat_index >= sd->cat_count) return 0;
    if (sd->cats[cat_index].in_house) return 0;
    ensure_undo_snapshot(sd);

    char utf8_path[1024];
    wide_to_utf8(sd->save_path, utf8_path, sizeof(utf8_path));
    sqlite3* db = NULL;
    if (sqlite3_open_v2(utf8_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 2000);

    HouseCatRef refs[128];
    int cnt = 0;
    uint32_t ver = 0;
    sqlite3_stmt* st = NULL;
    if (sqlite3_prepare_v2(db, "SELECT data FROM files WHERE key = 'house_state'", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            const uint8_t* hs = (const uint8_t*)sqlite3_column_blob(st, 0);
            int hlen = sqlite3_column_bytes(st, 0);
            if (hs && hlen >= 8) ver = read_u32_le(hs);
            cnt = parse_house_state_blob(hs, hlen, refs, 127);
        }
        sqlite3_finalize(st);
    }

    int ok = 0;
    if (cnt > 0 && cnt < 127) {
        int already = 0;
        for (int i = 0; i < cnt; i++) {
            if (refs[i].cat_id == sd->cats[cat_index].key_id) { already = 1; break; }
        }
        if (!already) {
            refs[cnt].cat_id = sd->cats[cat_index].key_id;
            strcpy(refs[cnt].room, "Floor1_Large");
            refs[cnt].xyz[0] = 8.5;
            refs[cnt].xyz[1] = 1.5;
            refs[cnt].xyz[2] = 8.0;
            cnt++;
            sqlite3_exec(db, "BEGIN TRANSACTION;", NULL, NULL, NULL);
            ok = update_house_state_db(db, refs, cnt, ver);
            if (ok) edit_cat_in_db(db, &sd->cats[cat_index], 2); /* cure injuries & illnesses */
            sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL);
        }
    }
    sqlite3_close(db);
    if (ok) mew_save_reload(sd);
    return ok;
}

int mew_save_pair_to_room(MewSaveData* sd, int idx_a, int idx_b, const char* room_name) {
    if (!sd || !sd->loaded || !room_name || !room_name[0]) return 0;
    if (idx_a < 0 || idx_a >= sd->cat_count || idx_b < 0 || idx_b >= sd->cat_count) return 0;
    ensure_undo_snapshot(sd);

    char utf8_path[1024];
    wide_to_utf8(sd->save_path, utf8_path, sizeof(utf8_path));
    sqlite3* db = NULL;
    if (sqlite3_open_v2(utf8_path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 2000);

    HouseCatRef refs[128];
    int cnt = 0;
    uint32_t ver = 0;
    sqlite3_stmt* st = NULL;
    if (sqlite3_prepare_v2(db, "SELECT data FROM files WHERE key = 'house_state'", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            const uint8_t* hs = (const uint8_t*)sqlite3_column_blob(st, 0);
            int hlen = sqlite3_column_bytes(st, 0);
            if (hs && hlen >= 8) ver = read_u32_le(hs);
            cnt = parse_house_state_blob(hs, hlen, refs, 127);
        }
        sqlite3_finalize(st);
    }

    int changed = 0;
    int id_a = sd->cats[idx_a].key_id;
    int id_b = sd->cats[idx_b].key_id;
    for (int i = 0; i < cnt; i++) {
        if (refs[i].cat_id == id_a || refs[i].cat_id == id_b) {
            strncpy(refs[i].room, room_name, 31);
            refs[i].room[31] = 0;
            changed++;
        }
    }
    int ok = 0;
    if (changed > 0) ok = update_house_state_db(db, refs, cnt, ver);
    sqlite3_close(db);
    if (ok) mew_save_reload(sd);
    return ok;
}

int mew_save_backup_slot(MewSaveData* sd, int slot) {
    if (!sd->loaded || slot < 1 || slot > 3) return 0;
    ensure_dir_w(sd->backup_dir);
    wchar_t dst[512];
    _snwprintf(dst, 512, L"%ls\\Slot%d.sav", sd->backup_dir, slot);
    return CopyFileW(sd->save_path, dst, FALSE) ? 1 : 0;
}

int mew_save_restore_slot(MewSaveData* sd, int slot) {
    if (!sd->loaded || slot < 1 || slot > 3) return 0;
    wchar_t src[512];
    _snwprintf(src, 512, L"%ls\\Slot%d.sav", sd->backup_dir, slot);
    if (GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) return 0;
    if (!CopyFileW(src, sd->save_path, FALSE)) return 0;
    mew_save_reload(sd);
    return 1;
}

int mew_save_slot_exists(MewSaveData* sd, int slot) {
    if (!sd->loaded || slot < 1 || slot > 3) return 0;
    wchar_t src[512];
    _snwprintf(src, 512, L"%ls\\Slot%d.sav", sd->backup_dir, slot);
    return GetFileAttributesW(src) != INVALID_FILE_ATTRIBUTES ? 1 : 0;
}

int mew_save_undo_rollback(MewSaveData* sd) {
    if (!sd->loaded || sd->undo_path[0] == 0) return 0;
    if (GetFileAttributesW(sd->undo_path) == INVALID_FILE_ATTRIBUTES) return 0;
    if (!CopyFileW(sd->undo_path, sd->save_path, FALSE)) return 0;
    mew_save_reload(sd);
    return 1;
}
