// =============================================================================
//  t_uistate.h — где на экране стоят окна (запоминается между запусками)
// =============================================================================
//  Заказчик: «нужно сохранение позиции окна после закрытия». Причём не
//  только после закрытия — после выхода из игры тоже, иначе каждое утро
//  окна начинают жизнь с центра экрана.
//
//  Это НЕ сохранение игры (там позиция игрока, квесты, вещи) и НЕ config.ini
//  (там настройки, которые правит человек руками). Это мелкая память
//  интерфейса, которую игра пишет сама: ui.json рядом с quicksave.
//
//  Формат — тот же простой JSON, что и у сохранения:
//     { "bag": { "x": 640, "y": 200 }, "trade": { "x": 100, "y": 90 } }
// =============================================================================
#ifndef T_UISTATE_H
#define T_UISTATE_H

#include "t_common.h"

// Прямоугольник окна в точках экрана. width/height не храним: размер окна
// задаётся раскладкой, а не игроком — иначе после смены разрешения окна
// разъезжались бы по размеру.
typedef struct TUiRect {
    bool  valid;      // в файле была запись; иначе окно ставим по центру
    float x, y;
} TUiRect;

#define TUI_WIN_BAG    0
#define TUI_WIN_TRADE  1
#define TUI_WIN_LOOT   2
#define TUI_WIN_COUNT  3

typedef struct TUiState {
    TUiRect win[TUI_WIN_COUNT];
} TUiState;

void tuistate_init(TUiState *st);

// Прочитать ui.json. Отсутствие файла — не ошибка: просто все окна
// окажутся «непоставленными», и они встанут по центру сами.
bool tuistate_load(TUiState *st, const char *path);
bool tuistate_save(const TUiState *st, const char *path);

// Запомнить/отдать позицию окна по его номеру (TUI_WIN_*).
void  tuistate_set(TUiState *st, int which, float x, float y);
// false — позиция не сохранена (или сохранена как мусор).
bool  tuistate_get(const TUiState *st, int which, float *x, float *y);

// Для тестов: разобрать/собрать прямо из строки, без файлов.
bool tuistate_parse(TUiState *st, const char *text);
int  tuistate_format(const TUiState *st, char *buf, int cap);

// Глобальный экземпляр: интерфейс один на игру, таскать его по параметрам
// через все окна — только шум. Заполняется при старте (main.c).
TUiState *tuistate(void);

#endif // T_UISTATE_H
