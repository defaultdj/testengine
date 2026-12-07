// =============================================================================
//  t_textures.h — процедурные текстуры и загрузка своих
// =============================================================================
//  Зачем: чтобы движок запускался и выглядел осмысленно даже без единого
//  файла ассетов. Это же удобно для тебя: правишь шейдер/свет — не отвлекаясь
//  на поиск текстур.
//
//  Приоритет загрузки (см. t_assets.c):
//    1) assets/textures/<имя>_hd.png  — если texts_hidef = true
//    2) assets/textures/<имя>.png     — обычная
//    3) процедурная генерация         — всегда есть
// =============================================================================
#ifndef T_TEXTURES_H
#define T_TEXTURES_H

#include "t_common.h"

typedef enum {
    TEX_INDEX_STONE_FLOOR = 0,
    TEX_INDEX_STONE_WALL,
    TEX_INDEX_CARPET,
    TEX_INDEX_WOOD,
    TEX_INDEX_METAL,
    TEX_INDEX_TORCH_FIRE,
    TEX_INDEX_COUNT
} TTextureIndex;

// Сколько своих текстур можно подхватить сверх встроенных.
// Нужно для карт из TrenchBroom: в .map можно написать любое имя материала
// (stone_wall, brick_red, metal_plate...), и каждое превращается в текстуру.
#define TTEX_MAX_EXTRA 32

// Спрайты: трава в мире и иконки предметов в сумке. Свои картинки —
// assets/textures/sprite_herb_*.png и item_*.png.
//
// ВСЕ спрайты живут в одном атласе 512x512. Тайл — 100 точек, сетка 5x5:
// 5*100 = 500 из 512, остаток 12 точек — запас, чтобы соседний тайл не
// «протекал» на краях при сглаживании. Тайлов 25: этого хватает и на шесть
// видов травы, и на все предметы (их девятнадцать).
// Зачем именно атлас: соседние кустики травы накладываются друг на друга,
// и в обычном альфа-смешивании точки соприкосновения становятся ВИДИМО
// темнее (альфа двух спрайтов складывается дважды — известная беда
// полупрозрачных плоскостей). Если всё в одной текстуре, рисуем её первым
// проходом без записи в буфер глубины — и наложение перестаёт темнить.
#define TSPRITE_TILE     100
#define TSPRITE_ATLAS    512
#define TSPRITE_COLS     5
#define TSPRITE_ROWS     5
#define TSPRITE_SEGMENTS (TSPRITE_COLS*TSPRITE_ROWS)
#define TSPRITE_SEGMENTS_MAX TSPRITE_SEGMENTS
#define TSPRITE_MAX      32
#define TSPRITE_NAME_MAX 40

typedef struct TSprite {
    Texture2D tex;        // у сгенерированных — общий атлас
    int       segment;    // какой тайл атласа (0..5), 0 — обычная текстура
    char      name[TSPRITE_NAME_MAX];
    bool      used;
} TSprite;

typedef struct TSpriteBank {
    TSprite   list[TSPRITE_MAX];
    int       count;

    Texture2D atlas;      // 512x512 с прозрачностью
    unsigned char *atlas_px;   // CPU-копия пикселей, пока заполняем
    bool      atlas_ready;
} TSpriteBank;

// Номер тайла атласа для этой текстуры (0 — обычная текстура, не атлас).
int tsprite_segment(const TSpriteBank *bank, Texture2D tex);

// Загрузить спрайт по имени (assets/textures/<name>.png), если ещё не загружен.
// Нет файла — нарисуем процедурную траву нужного вида.
Texture2D tsprite_get(TSpriteBank *bank, const char *name, const char *asset_dir);

// Выгрузить все спрайты (на выходе из игры).
void tsprite_shutdown(TSpriteBank *bank);

typedef struct TTextureBank {
    Texture2D tex[TEX_INDEX_COUNT];
    bool      from_file[TEX_INDEX_COUNT];   // true, если подхватили PNG
    char      name[TEX_INDEX_COUNT][48];    // "stone_wall" и т.п.

    // Дополнительные материалы из карты (см. ttex_get_by_name)
    Texture2D extra[TTEX_MAX_EXTRA];
    char      extra_name[TTEX_MAX_EXTRA][48];
    int       extra_count;
} TTextureBank;

// Инициализация: пробует файлы, недостающее генерирует.
// asset_dir — например "assets", hi_def — предпочитать *_hd.png
void ttex_init(TTextureBank *bank, const char *asset_dir, bool hi_def);
void ttex_shutdown(TTextureBank *bank);

// Найти текстуру по имени материала из .map.
//   "stone_wall" -> ищет assets/textures/stone_wall_hd.png, потом .png;
//   если файла нет — берёт ближайшую встроенную по смыслу (wall/floor/...),
//   чтобы уровень всё равно был виден, а не белый.
// Результат запоминается, повторный запрос не грузит файл заново.
Texture2D ttex_get_by_name(TTextureBank *bank, const char *material,
                           const char *asset_dir, bool hi_def);

// Константы цвета, чтобы одинаковые цвета использовались в одном месте
#define TCOL_FOG_DEFAULT  (Color){ 26, 24, 30, 255 }
#define TCOL_AMBIENT_HINT (Color){ 40, 38, 46, 255 }

#endif // T_TEXTURES_H
