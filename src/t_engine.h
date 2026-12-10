// =============================================================================
//  t_engine.h — данные движка (TEngine) и то, что нужно не только main.c
// =============================================================================
//  TEngine раньше жил прямо в main.c. Вынесен сюда, чтобы мостик
//  автопрогона (t_demo_bridge.c) и будущие части кадра могли его видеть.
//  Сам игровой цикл по-прежнему в main.c.
//
//  Правило: сюда кладём только то, что пересекает границу файлов. Внутренние
//  помощники main.c остаются static — иначе заголовок быстро станет свалкой.
// =============================================================================
#ifndef T_ENGINE_H
#define T_ENGINE_H

#include "t_common.h"
#include "t_config.h"
#include "t_log.h"
#include "t_math.h"
#include "t_render.h"
#include "t_textures.h"
#include "t_level.h"
#include "t_world.h"
#include "t_player.h"
#include "t_asset.h"
#include "t_hud.h"
#include "t_save.h"
#include "t_death.h"
#include "t_uistate.h"
#include "t_props.h"
#include "t_qmap.h"
#include "t_interact.h"
#include "t_herb.h"
#include "t_eye.h"
#include "t_demo.h"
#include "t_cctv.h"
#include "t_npc.h"
#include "t_dialog.h"
#include "t_inventory.h"
#include "t_char.h"
#include "t_health.h"
#include "t_trade.h"
#include "t_audio.h"
#include "t_sndmap.h"
#include "t_quest.h"

// Точка входа без SDL/окна: тесты и автопрогон зовут её напрямую.
int tengine_main(void);

// Время суток. Живёт в main.c, но нужно и загрузке (t_boot.c), и тестам:
// раньше тест объявлял эти функции сам и мог разойтись с кодом.
//
// Длина игрового дня в секундах (8 минут). Одна константа на всю игру:
// раньше 480.0f было написано в двух местах, и день недели считался дважды
// разными строками. Теперь её видят и main.c, и ввод (t_input.c).
#define ENGINE_DAY_LEN 480.0f
int   engine_weekday_for(float play_time);
float engine_day_light(float frac);
float engine_day_fraction(float play_time);

typedef struct TEngine {
    TConfig     cfg;
    TRenderState render;
    TTextureBank textures;
    TLevel      level;
    TWorld      world;
    TPlayer     player;
    TAssetSet   assets;
    TSpriteBank sprites;          // спрайты травы ("кресты")
    TNpcSet     npcs;             // модели людей: травница, торговец
    TCctv       cctv;             // квадрат с пикселями поверх лица
    TInteract   interact;
    TQuests     quests;
    TDialogBank dialogs;
    TDialogState dialog;
    TTrade      trade;
    TAudio      audio;
    THud        hud;

    bool        paused;
    bool        freelook;

    // Отладка глазами (то, что нужно художнику и тестировщику):
    //   eye_open  — панель «что сейчас видно» (F9 по умолчанию был занят
    //               загрузкой сейва, поэтому она на F10);
    //   time_scale — множитель игрового времени (1, 2, 4): ждать «растение
    //               выросло за 25 секунд» руками — потерянный день;
    //   shots_dir — куда сохранять снимки экрана, если папки нет — создаём.
    bool        eye_open;
    float       time_scale;
    char        shots_dir[1024];

    //   frame_no — сквозной номер кадра. Нужен только для имени снимка:
    //   он не повторяется, поэтому F12 никогда не затирает прошлый файл.
    int         frame_no;

    // Автопрогон (make demo): камера стоит там, куда её поставили, а не
    // там, куда её сдвинула мышь. В игре всегда false.
    bool        camera_hold;

    // Здоровье, раны и гной. Боя пока нет, поэтому урон берётся только
    // из предметов (мухомор, белладонна) — механику уже можно проверить.
    THealth     health;

    // Окно персонажа: карточка в стиле сумки. Отдельная структура, потому
    // что данные для неё собираются из трёх мест (здоровье, кирка, репутация).
    TChar       charwin;
    int         ignore_mouse_frames;   // сколько кадров не читать мышь (после захвата)
    Camera3D    freecam;
    bool        dead;             // смерть окончательная: ходить и открывать
                                  // сумку нельзя, остаётся только перезапуск
    float       play_time;
    int         weekday;          // день недели в игре: 1 = Пн … 7 = Вс
    int         weekday_seen;     // какой день уже обработали (привоз)
    int         grew_quiet;       // сколько дней подряд не звучал рост травы
                                  // (чтобы шорох не повторялся каждую минуту)
    float       day_shift;        // отладка: на сколько дней уже сдвинули время
    float       day_fraction;     // 0 — утро, 1 — конец дня (для освещения)
    bool        debug_clock;      // F6: показывать время суток

    char        root_dir[1024];     // где лежат config.ini и assets/
    char        level_path[1200];
    char        save_path[1200];

    // true — уровень построен из карты TrenchBroom (.map).
    // Тогда столкновения считаются по брашам, а не по сетке клеток.
    bool        from_qmap;

    // Люди как препятствия: сквозь человека не проходят. Радиус записи и
    // радиус касания. Второй меньше — иначе к NPC нельзя подойти близко
    // настолько, чтобы прицел попал в него и загорелась подсказка.
    float       npc_block_radius;
    float       npc_touch_radius;
} TEngine;

// Загрузка/остановка движка. Не static: их зовёт мостик автопрогона.
bool engine_init(TEngine *e);
void engine_shutdown(TEngine *e);

// Один кадр: ввод, мир, интерфейс. Тоже нужен автопрогону.
void engine_frame(TEngine *e);

// Ввод и звук роли. Живут в t_input.c / main.c, но нужны обоим файлам:
// engine_frame зовёт ввод, а t_input.c — play_role().
void engine_handle_input(TEngine *e);
void engine_update_freecam(TEngine *e, float dt);
void engine_update_cursor_mode(TEngine *e);
const char *npc_first_step(const TEngine *e, const char *dialog_id);
bool play_role(TAudio *a, const char *role, float pitch, float volume);

#endif // T_ENGINE_H
