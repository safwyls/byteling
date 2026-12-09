// Runs script.txt against the C API natively, printing the pet after each step. The JS build
// (core_test.mjs) prints the same lines; run_zepp_core_test.sh diffs the two.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern "C" {
uint8_t* bl_pet_ptr(); int bl_pet_size(); uint8_t* bl_history_ptr(); int bl_history_size();
void bl_settings_defaults(); int bl_start(uint32_t, uint32_t, int); void bl_new_egg(uint32_t, uint32_t);
uint32_t bl_tick(uint32_t, int32_t); int bl_take_evolved(); int bl_take_died();
int bl_feed_meat(); int bl_feed_protein(); int bl_use_item(int); int bl_clean(); int bl_medic();
void bl_lights(int); void bl_trained(int); int bl_add_steps(uint32_t);
int bl_cpu_battle(uint32_t, int); int bl_battle_opp(); int bl_battle_won(); int bl_battle_apply(uint32_t);
const char* bl_species_name(int); int bl_species(); int bl_alive(); int bl_hunger(); int bl_strength();
int bl_energy(); int bl_weight(); int bl_mistakes(); int bl_poop(); int bl_sick(); int bl_injured();
int bl_asleep(); int bl_age_days(); int bl_generation(); int bl_trainings(); int bl_wins(); int bl_battles();
}

static uint32_t sum(const uint8_t* p, int n) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
  return h;
}

int main(int argc, char** argv) {
  FILE* f = fopen(argc > 1 ? argv[1] : "script.txt", "r");
  if (!f) return 1;
  char line[128], cmd[32];
  uint32_t now = 0;
  const int32_t tz = -8 * 3600;
  bl_settings_defaults();
  while (fgets(line, sizeof line, f)) {
    if (line[0] == '#' || line[0] == '\n') continue;
    long a = 0, b = 0;
    int n = sscanf(line, "%31s %ld %ld", cmd, &a, &b);
    if (n < 1) continue;
    int r = 0;
    if (!strcmp(cmd, "start")) { now = (uint32_t)a; r = bl_start(now, (uint32_t)b, 1); }
    else if (!strcmp(cmd, "tick")) { now += (uint32_t)a; r = (int)bl_tick(now, tz); r = r * 1000 + (bl_take_evolved() + 1) * 10 + bl_take_died(); }
    else if (!strcmp(cmd, "meat")) r = bl_feed_meat();
    else if (!strcmp(cmd, "protein")) r = bl_feed_protein();
    else if (!strcmp(cmd, "clean")) r = bl_clean();
    else if (!strcmp(cmd, "medic")) r = bl_medic();
    else if (!strcmp(cmd, "lights")) bl_lights((int)a);
    else if (!strcmp(cmd, "train")) bl_trained((int)a);
    else if (!strcmp(cmd, "steps")) r = bl_add_steps((uint32_t)a);
    else if (!strcmp(cmd, "item")) r = bl_use_item((int)a);
    else if (!strcmp(cmd, "battle")) { r = bl_cpu_battle((uint32_t)a, (int)b); r = r * 1000 + bl_battle_opp() * 10 + bl_battle_won(); r = r * 10 + bl_battle_apply((uint32_t)a); }
    else if (!strcmp(cmd, "newegg")) bl_new_egg(now, (uint32_t)a);
    printf("%s %d | %s alive%d gen%d age%d hu%d st%d en%d w%d mis%d poop%d sick%d inj%d sleep%d tr%d %d/%d | %08x %08x\n",
           cmd, r, bl_species_name(bl_species()), bl_alive(), bl_generation(), bl_age_days(), bl_hunger(), bl_strength(),
           bl_energy(), bl_weight(), bl_mistakes(), bl_poop(), bl_sick(), bl_injured(), bl_asleep(), bl_trainings(),
           bl_wins(), bl_battles(), sum(bl_pet_ptr(), bl_pet_size()), sum(bl_history_ptr(), bl_history_size()));
  }
  return 0;
}
