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

// Шрифт с кириллицей для других модулей (диалоги). Использовать только
// вместе с thud_font_ready(): до инициализации шрифта ещё нет.
bool  thud_font_ready(void);
Font  thud_font(void);

// Нарисовать текст с тенью любым размером — общая функция для диалогов.
void  thud_draw_text(const char *text, Vector2 pos, float size, Color color);

// Крупное число в углу, как счётчик здоровья в играх 2004 года.
// Появляется только когда меняется, потом держится пару секунд.
void  thud_draw_counter(const char *label, int value, int max_value,
                        Vector2 pos, float size, Color color, float alpha);

// Значок: простая пиктограмма из линий (без картинок в репозитории).
typedef enum {
    THUD_ICON_HEALTH = 0,
    THUD_ICON_MONEY,
    THUD_ICON_HERB,
    THUD_ICON_COUNT
} THudIcon;

void thud_draw_icon(THudIcon icon, Vector2 pos, float size, Color color);

// Небольшая панель в правом верхнем углу: что уже собрано в сумке.
// lines — готовые строки («монеты  ×12»), count — сколько их.
void thud_draw_bag_panel(const char **lines, int count);

// stats_text — многострочный текст для левого верхнего угла
void thud_draw(THud *hud, const char *stats_text, bool paused);

#endif // T_HUD_H
