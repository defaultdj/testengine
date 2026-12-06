// =============================================================================
//  t_level.h — карта уровня (сетка клеток)
// =============================================================================
//  Самый старый и самый надёжный способ делать 3D-уровни: поле клеток,
//  где каждая клетка — либо пол, либо стена. Так устроены Doom, Wolfenstein,
//  Thief 1-2, ранний Morrowind (внутри помещений). Одна клетка = T_TILE_SIZE м.
//
//  В файле level.txt карта задаётся символами:
//      '#' — стена
//      '.' — пол
//      ',' — пол с ковром
//      'T' — пол с факелом на стене рядом
//      'S' — старт игрока
//      'M' — место для модели-предмета (см. уровень 2)
// =============================================================================
#ifndef T_LEVEL_H
#define T_LEVEL_H

#include "t_common.h"

#define TLEVEL_MAX_W 96
#define TLEVEL_MAX_H 96

typedef enum {
    TCELL_WALL = 0,
    TCELL_FLOOR,
    TCELL_CARPET,
    TCELL_TORCH,
    TCELL_START,
    TCELL_PROP,       // здесь стоит проп (сундук, статуя, оружие на подставке)
} TCellType;

typedef struct TLevel {
    int width;
    int height;
    unsigned char cells[TLEVEL_MAX_H][TLEVEL_MAX_W];  // TCellType
    int torch_count;
    int prop_count;
    Vector3 start_position;   // в мировых координатах
    float   start_yaw;        // куда смотрит игрок на старте
    char    name[64];
} TLevel;

// Пустой уровень (все стены) — безопасное состояние по умолчанию.
void tlevel_clear(TLevel *lvl, const char *name);

// Разбор текста карты. Возвращает false и пишет причину в err, если карта битая.
//   start_x/start_y — координаты клетки старта по умолчанию, если 'S' не найдена.
bool tlevel_parse(TLevel *lvl, const char *text, int start_x, int start_y,
                  char *err, int err_cap);

// Записать карту обратно в текст (для сохранения/отладки).
// Возвращает длину или -1, если не влезло.
int  tlevel_to_text(const TLevel *lvl, char *buf, int cap);

// Центр клетки в мировых координатах. Клетка (0,0) — в начале координат,
// ось X — вправо, ось Z — "вниз по карте" (глубина).
Vector3 tlevel_cell_to_world(int cx, int cy);

// Мировые координаты -> клетка
void tlevel_world_to_cell(Vector3 pos, int *cx, int *cy);

// Тип клетки с проверкой границ (за пределами карты — стена).
TCellType tlevel_cell(const TLevel *lvl, int cx, int cy);

bool tlevel_is_walkable(const TLevel *lvl, int cx, int cy);

// Детерминированная "версия" уровня для проверки изменений (хэш).
uint32_t tlevel_hash(const TLevel *lvl);

#endif // T_LEVEL_H
