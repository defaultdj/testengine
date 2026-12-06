// =============================================================================
//  t_hud.h — экранный интерфейс: отладка, подсказки, консоль
// =============================================================================
#ifndef T_HUD_H
#define T_HUD_H

#include "t_common.h"

typedef struct THud {
    Font  font_small;
    Font  font_big;
    bool  ready;

    bool  show_stats;
    bool  show_help;
    char  message[256];       // всплывающее сообщение (F5 — сохранил и т.п.)
    float message_timer;

    // Консоль разработчика (пока только вывод; ввод — следующий шаг)
    bool  console_open;
    char  console_log[16][256];
    int   console_lines;
} THud;

void thud_init(THud *hud);
void thud_shutdown(THud *hud);

void thud_message(THud *hud, const char *fmt, ...) T_PRINTF(2, 3);
void thud_log(THud *hud, const char *fmt, ...) T_PRINTF(2, 3);


void thud_update(THud *hud, float dt);

// Подсказка действия внизу экрана: «[E] открыть сундук».
// Рисуется и прицелом занимается t_interact.c.
void thud_draw_action_prompt(const char *text);

// Небольшая панель в правом верхнем углу: что уже собрано в сумке.
// lines — готовые строки («монеты  ×12»), count — сколько их.
void thud_draw_bag_panel(const char **lines, int count);

// stats_text — многострочный текст для левого верхнего угла
void thud_draw(THud *hud, const char *stats_text, bool paused);

#endif // T_HUD_H
