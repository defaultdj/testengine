// =============================================================================
//  t_qmap.h — чтение карт TrenchBroom (формат Quake .map)
// =============================================================================
//  Зачем это нужно:
//  рисовать уровни символами в блокноте удобно только первые полчаса.
//  Дальше хочется двигать стены мышкой, тянуть углы, ставить факелы
//  и сразу видеть результат. Для этого есть TrenchBroom — бесплатный
//  редактор уровней в духе Quake/Thief/Morrowind. Он сохраняет обычный
//  текстовый файл .map, и вот его-то мы и читаем.
//
//  Формат .map в двух словах:
//
//      {
//      "classname" "worldspawn"      <- свойства (ключ-значение)
//      {                             <- браш: выпуклый кусок геометрии
//      ( x y z ) ( x y z ) ( x y z ) TEXTURE 0 0 0 1 1
//      ... ещё грани ...
//      }
//      }
//
//  Каждая грань задаётся тремя точками (плоскостью) и именем текстуры.
//  Браш — это пересечение полупространств этих плоскостей, то есть
//  выпуклый многогранник. Вершин в файле нет — их надо вычислить самому,
//  пересекая плоскости. Этим и занимается этот модуль: превращает
//  плоскости обратно в треугольники, которые движок уже умеет рисовать.
//
//  ВАЖНО про текстуры: в нашем движке текстура НЕ зашита в меш.
//  Из .map берётся только имя материала, а какой файл ему соответствует,
//  решает отдельная таблица (assets/materials.txt). Так можно перекрасить
//  уровень, не трогая геометрию.
// =============================================================================
#ifndef T_QMAP_H
#define T_QMAP_H

#include "t_common.h"

#define TQMAP_MAX_FACES    32      // граней в одном браше (у куба их 6)
#define TQMAP_MAX_POINTS   (TQMAP_MAX_FACES*8)
#define TQMAP_MAX_PROPS    16      // свойств у объекта
#define TQMAP_NAME        64      // длина имени материала/класса

// Одна грань браша: три точки плоскости + материал.
typedef struct TQFace {
    Vector3 p[3];
    char    material[TQMAP_NAME];
    float   u_offset, v_offset;
    float   rotation;
    float   u_scale, v_scale;
} TQFace;

// Браш = набор граней (выпуклый многогранник).
typedef struct TQBrush {
    TQFace faces[TQMAP_MAX_FACES];
    int    face_count;
} TQBrush;

// Свойство объекта ("classname" "light" и т.п.)
typedef struct TQProp {
    char key[32];
    char value[TQMAP_NAME];
} TQProp;

// Точечный объект: факел, старт игрока, сундук, дверь...
typedef struct TQEntity {
    TQProp props[TQMAP_MAX_PROPS];
    int    prop_count;
    Vector3 origin;          // из свойства "origin"
    bool    has_origin;
} TQEntity;

// Разобранная карта целиком.
//  Брашей и объектов может быть много (большой уровень — это тысячи брашей),
//  поэтому массивы лежат в куче и растут по мере разбора. Держать такое
//  в стеке нельзя: 17 МБ на стеке — это мгновенное падение.
typedef struct TQMap {
    TQBrush *brushes;
    int      brush_count;
    int      brush_cap;

    TQEntity *entities;
    int       entity_count;
    int       entity_cap;

    char     message[128];   // свойство "message" у worldspawn — имя уровня
} TQMap;

// Разобрать .map. Возвращает false и пишет причину в err.
// Буфер map должен быть изменяемым: парсер режет его на токены на месте.
bool tqmap_parse(TQMap *out, char *text, char *err, int err_cap);

// Удобная обёртка: сама читает файл и разбирает.
bool tqmap_load(TQMap *out, const char *path, char *err, int err_cap);

// Освободить память карты (массивы брашей и объектов).
void tqmap_free(TQMap *map);

// --- Геометрия браша ---------------------------------------------------------
// Собрать вершины браша (пересечения плоскостей) в out_points.
// Возвращает число вершин 0..TQMAP_MAX_POINTS.
int tqmap_brush_points(const TQBrush *brush, Vector3 *out_points);

// Сколько треугольников даст браш после триангуляции граней.
// Одна грань с N вершинами -> N-2 треугольника.
int tqmap_brush_triangle_count(const TQBrush *brush);

// Построить треугольники браша: пишет позиции, UV и нормали.
// positions/normals — по 3 float на вершину, uvs — 2 float на вершину,
// indices — 3 unsigned short на треугольник. Возвращает число вершин
// или -1, если не влезло в лимиты.
int tqmap_brush_build(const TQBrush *brush, float *positions, float *normals,
                      float *uvs, unsigned short *indices, int max_vertices, int max_indices,
                      float tex_tile_meters);

#endif // T_QMAP_H
