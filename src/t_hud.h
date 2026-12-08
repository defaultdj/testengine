// =============================================================================
//  t_hud.h — экранный интерфейс: отладка, подсказки, консоль
// =============================================================================
#ifndef T_HUD_H
#define T_HUD_H

#include "t_common.h"
#include "t_textures.h"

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

// ---- Экран загрузки ---------------------------------------------------------
//  Зачем: на старом винчестере между нажатием и первым кадром проходят
//  секунды, и всё это время на экране — чёрное окно. Пользователь не знает,
//  работает игра или повисла. Полоска с подписью шага отвечает на этот
//  вопрос, а заодно даёт нам числа: сколько занял каждый шаг (см. t_log).
//
//  Важно: экран НЕ ускоряет загрузку. Он только делает ожидание понятным.
//
//  Рисуется минимальными средствами: пока TTF не загружен (а он грузится
//  в конце, в thud_init), пишем встроенным шрифтом raylib. Он мелкий и без
//  кириллицы, поэтому до загрузки шрифта подписи — латиницей; как только
//  шрифт есть, идут русские.
void thud_loading_begin(const char *title);
void thud_loading_step(const char *what, float progress01);
void thud_loading_end(void);
void thud_shutdown(THud *hud);

void thud_message(THud *hud, const char *fmt, ...) T_PRINTF(2, 3);
void thud_log(THud *hud, const char *fmt, ...) T_PRINTF(2, 3);


void thud_update(THud *hud, float dt);

// Подсказка действия. Раньше висела по центру экрана — теперь это строка
// ПОД 2D-рамкой объекта (см. t_interact.c), как в Deus Ex.
void thud_draw_action_prompt(const char *text);

// Рамка-уголки вокруг объекта на экране: четыре уголка, без сплошной линии.
// Так выглядела подсветка в играх 2000-х, и она не мешает смотреть на мир.
void thud_draw_corner_frame(Rectangle r, Color color, float thick, float arm);

// Прямоугольник тайла в атласе спрайтов (общий для полёта предмета, сумки).
Rectangle thud_atlas_tile(Texture2D atlas, int segment);

// Спрайты предметов для сумки.
//
// У КАЖДОГО предмета своя иконка: main.c при загрузке читает таблицу
// предметов, грузит assets/textures/item_<латиницей>.png и говорит HUD,
// какой тайл атласа соответствует какому названию.
void      thud_reset_item_sprites(void);
void      thud_set_item_atlas(Texture2D atlas);
void      thud_set_item_fallback(int herb_segment, int coin_segment);
void      thud_set_item_sprite(const char *item_name, int segment);
Texture2D thud_item_atlas(void);
int       thud_item_segment(const char *item_name);

// Подпись у рамки: название вещи и, ниже, что с ней можно сделать.
// Возвращает высоту, которую заняла.
//
//   title_alpha / action_alpha — каскад: сначала название, через 0.12 с
//   действия. Передаются отдельно, потому что появляться они должны НЕ
//   одновременно, а по очереди (см. tinter_draw_focus_frame).
//
//   ДВА НАБОРА ФУНКЦИЙ, и это не дублирование:
//
//     thud_object_caption_rect()  — ГДЕ будет подпись. Ничего не рисует.
//     thud_draw_object_caption_at() — рисовать ровно там.
//     thud_draw_object_caption()  — «посчитай и нарисуй», для тех, кому
//                                   всё равно, где окажется текст.
//
//   Рамке нужно знать прямоугольник ЗАРАНЕЕ: каскад «контур → 120 мс →
//   название» требует, чтобы контур уже знал, сколько места займёт подпись.
//   Иначе на первом кадре рамка «дёргается» под появившийся текст.
void  thud_object_caption_rect(Rectangle frame, const char *title,
                               const char *action, const char *message,
                               float title_alpha, float action_alpha,
                               float msg_alpha, Rectangle *out);

float thud_draw_object_caption_at(Rectangle box, const char *title,
                                  const char *action, const char *message,
                                  float msg_alpha, float title_alpha,
                                  float action_alpha);

float thud_draw_object_caption(Rectangle frame, const char *title,
                               const char *action, const char *message,
                               float msg_alpha, float title_alpha, float action_alpha);

// Сообщение, привязанное к месту на экране (под рамкой), а не по центру.
void thud_draw_anchored_message(const char *text, Vector2 anchor, float alpha);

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
