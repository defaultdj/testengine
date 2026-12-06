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
