#ifndef MEW_LIVE_H
#define MEW_LIVE_H

void mew_live_init(void);
void mew_live_exec(const char* cmd);
void mew_live_add_house_gold(int delta);
void mew_live_add_house_food(int delta);
int  mew_live_get_house_resources(int* gold_out, int* food_out);
int  mew_live_is_ready(void);
int  mew_live_exec_count(void);
const char* mew_live_diag(void);
const char* mew_live_last_log(void);

#endif
