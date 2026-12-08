// =============================================================================
//  t_herb.h — трава: крест из двух плоскостей, свой шейдер, свои тайлы
// =============================================================================
//  Трава живёт отдельно от «объектов взаимодействия», хотя объекты и создают
//  её: у неё свой шейдер (альфа вершин там значит не затенение), своя сетка
//  (крест) и свой проход отрисовки (после стен, с отключённой записью
//  прозрачных пикселей).
//
//  Все объекты THING_PLANT рисуются отсюда, по списку из TInteract. Сами
//  данные (где куст, какого он вида, сорван ли) остаются в t_interact.
// =============================================================================
#ifndef T_HERB_H
#define T_HERB_H

#include "t_common.h"
#include "t_interact.h"

// Текстура, с которой сейчас рисуется трава (для автотеста: после
// повторного therb_set_texture материал должен смотреть на новый атлас).
Texture2D therb_texture(void);

// Освободить сетку, шейдер и материал травы (вызывается при выходе).
void therb_shutdown(void);

// Текстура для травы (атлас спрайтов) и первый тайл травы в нём.
// Вызывается один раз при загрузке.
void therb_set_texture(Texture2D tex, int segment);

// Сколько разных спрайтов травы загружено (тайлы атласа 0..N-1).
void therb_set_variants(int count);

// Таблица «название травы -> её картинка»: names[i] выглядит как
// sprite_herb_(i+1). Без неё трава выбирается по хешу и виды слипаются.
void therb_set_names(const char **names, int count);

// Номер картинки травы по названию (для автотеста и для отладки).
int therb_variant_of_name(const char *name);

// Яркость травы (обычно то же значение, что render.ambient из конфига).
void therb_set_lighting(float ambient);

// Состояние сетки травы — нужно автотесту: если сетка не создалась,
// трава нарисуется мусором.
bool therb_mesh_ready(void);
int  therb_mesh_triangles(void);

// Матрица размещения куста (низ — в base, верх — над ним).
Matrix therb_matrix(Vector3 base, float w, float h, float sway_rad);

// Форма эффекта срыва в момент t (0..1): сжатие, подъём, наклон, растворение.
// Наружу ради теста: кривая — это то, что видит игрок, и она должна быть
// проверяема числами, а не «на глаз» по скриншоту (у нас нет GPU).
typedef struct TPluckLook {
    float scale_y;     // сжатие по высоте: сначала куст упирается в землю
    float lift;        // на сколько куст поднят над землёй (в долях высоты)
    float tilt;        // наклон вбок, радианы
    float sway;        // добавочное раскачивание, радианы
    float alpha;       // 1 — видно целиком, 0 — растворился
} TPluckLook;

TPluckLook therb_pluck_look(float t);

// Комья земли из-под сорванной травы. Звать ПОСЛЕ EndMode3D: ком земли —
// это 2-3 пикселя, и 3D-меш на таком размере стоил бы дороже, чем даёт.
void therb_draw_pluck_dust(const TInteract *in, Camera3D cam);

// Еле заметная земля на месте сорванного куста. Звать ПОСЛЕ EndMode3D,
// вместе с therb_draw_pluck_dust.
void therb_draw_pluck_scars(const TInteract *in, Camera3D cam);

// Спрайты предметов для полёта: атлас, тайл травы, тайл монеты (-1 — нет).
void therb_set_item_sprites(Texture2D atlas, int herb_segment, int coin_segment);
Texture2D therb_item_texture(void);
int therb_item_segment(const char *item);

// Отдельный проход отрисовки травы: внутри BeginMode3D, после мешей мира.
// time — секунды с начала игры (для покачивания на ветру).
void therb_draw(const TInteract *in, float time);

#endif // T_HERB_H
