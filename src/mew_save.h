#ifndef MEW_SAVE_H
#define MEW_SAVE_H

#include <stdint.h>
#include <wchar.h>

#define MEW_MAX_CATS 512
#define MEW_MAX_PEDIGREE 1024

typedef struct {
    int cat_id;
    int parent_a;
    int parent_b;
} MewPedigreeNode;

typedef struct {
    int key_id;
    wchar_t name[64];
    char cat_class[32];
    char room[32];        /* non-empty when cat is currently alive in house_state */
    char ability1[32];
    char ability2[32];
    char disorder1[32];   /* slot 14 disorder/illness, empty if None */
    char disorder2[32];   /* slot 16 disorder/illness, empty if None */
    int in_house;         /* 1 if listed in files.house_state */
    int house_order;      /* order inside house_state */
    int is_female;        /* 1 = female, 0 = male */
    int base_stats[7];    /* STR, DEX, CON, INT, SPD, CHA, LCK */
    int mod_stats[7];
    int extra_stats[7];   /* negative = injuries/debuffs */
    int stats_offset;     /* byte offset of base_stats in decompressed blob */
    int has_injuries;     /* 1 if extra_stats < 0 */
    int has_disorders;    /* 1 if disorder1 or disorder2 non-empty */
} MewCatInfo;

typedef struct {
    wchar_t save_path[512];
    wchar_t backup_dir[512];
    wchar_t undo_path[512];
    int loaded;
    int save_slot;        /* 1..3 */
    int current_day;
    int house_gold;
    int house_food;
    int blank_collars;
    int adventure_coins;
    int adventure_food;
    int storage_upgrades;
    int unlock_basestats;
    int unlock_inbreeding;
    int savescum_flag;
    int cat_count;
    int house_cat_count;
    int sick_house_count;
    int ped_count;
    int inbred_house_pairs;
    MewCatInfo cats[MEW_MAX_CATS];
    MewPedigreeNode pedigree[MEW_MAX_PEDIGREE];
} MewSaveData;

void mew_save_init(MewSaveData* sd);
int mew_save_reload(MewSaveData* sd);
int mew_save_select_slot(MewSaveData* sd, int slot);
int mew_save_add_prop(MewSaveData* sd, const char* key, int delta, int min_val, int max_val);
int mew_save_set_prop(MewSaveData* sd, const char* key, int value);
int mew_save_edit_cat(MewSaveData* sd, int cat_index, int mode); /* 0=+1 all, 1=7-all, 2=cure injuries+disorders */
int mew_save_cure_all_house(MewSaveData* sd);
int mew_save_pair_inbreeding_x10(const MewSaveData* sd, int idx_a, int idx_b);
int mew_save_resurrect_cat(MewSaveData* sd, int cat_index);
int mew_save_pair_to_room(MewSaveData* sd, int idx_a, int idx_b, const char* room_name);
int mew_save_backup_slot(MewSaveData* sd, int slot);
int mew_save_restore_slot(MewSaveData* sd, int slot);
int mew_save_slot_exists(MewSaveData* sd, int slot);
int mew_save_undo_rollback(MewSaveData* sd);

#endif
