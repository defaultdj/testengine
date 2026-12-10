// =============================================================================
//  tests/test_common.h — общее для всех файлов автотестов
// =============================================================================
//  Раньше все 8000 строк лежали в run_tests.c, и любая правка требовала
//  прокрутки через чужие проверки. Теперь каждый блок — свой файл, а здесь
//  только макросы, счётчики и общие «заготовки» (сумка, прицел).
//
//  CHECK печатает имя проверки и файл:строка — по нему видно, какой файл
//  сломался, без чтения всего вывода.
// =============================================================================
#ifndef T_TEST_COMMON_H
#define T_TEST_COMMON_H

#include "t_common.h"
#include "t_math.h"
#include "t_config.h"
#include "t_level.h"
#include "t_player.h"
#include "t_jason.h"
#include "t_save.h"
#include "t_death.h"
#include "t_props.h"
#include "t_world.h"
#include "t_cctv.h"
#include "t_interact.h"
#include "t_frame.h"
#include "t_ui.h"
#include "t_eye.h"
#include "t_herb.h"
#include "t_quest.h"
#include "t_dialog.h"
#include "t_inventory.h"
#include "t_health.h"
#include "t_trade.h"
#include "t_audio.h"
#include "t_sndmap.h"
#include "t_mine.h"
#include "t_char.h"
#include "t_hud.h"
#include "t_uistate.h"
#include "t_ui.h"
#include "t_textures.h"
#include "t_npc.h"
#include "t_engine.h"

#include <stdio.h>
#include <string.h>

// Настоящее создание каталога: заглушка raylib (MakeDirectory) — пустышка,
// а тесту своих текстур нужны реальные файлы на диске.
#include <sys/stat.h>
#include <sys/types.h>

extern int g_pass;
extern int g_fail;

#define CHECK(cond) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "  ПРОВАЛ: %s (%s:%d)\n", #cond, __FILE__, __LINE__); } \
} while (0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (fabsf(_a - _b) <= (eps)) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "  ПРОВАЛ: %s ~ %s (%.4f vs %.4f, %s:%d)\n", #a, #b, _a, _b, __FILE__, __LINE__); } \
} while (0)

// Общие «заготовки»: часть блоков переиспользует одну сумку/рамку, чтобы
// не выделять память в каждом тесте. Определения — в test_common.c.
extern TInteract shared_inter_storage;
extern TInteract shared_inter_storage_b;
extern TInventory shared_bag_storage;
Camera3D test_aim_camera(float x, float z);

// Прототипы блоков: порядок вызова задаёт run_tests.c.
void test_math(void);
void test_level(void);
void test_config(void);
void test_json(void);
void test_player(void);
void test_save(void);
void test_props(void);
void test_world_geometry(void);
void test_shaders(void);
void test_cctv(void);
void test_qmap(void);
void test_interact(void);
void test_quests(void);
void test_dialogs(void);
void test_dialogs_file(void);
void test_inventory(void);
void test_health(void);
void test_craft(void);
void test_groups(void);
void test_trade(void);
void test_audio(void);
void test_mine(void);
void test_mine_interact(void);
void test_map_reachable(void);
void test_char_window(void);
void test_sndmap(void);
void test_textures_custom(void);
void test_audio_step_set(void);
void test_death_locks_world(void);
void test_frame_panel(void);
void test_frame_lock(void);
void test_ui_window(void);
void test_ui_button(void);
void test_ui_tooltip(void);
void test_engine_boot(void);

#endif // T_TEST_COMMON_H
