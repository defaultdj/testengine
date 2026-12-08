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

// Крест травы: сколько плоскостей и под каким углом. Должно быть 2 и 90°.
// Три плоскости через 60° читались как «звёздочка» — с этого и началось
// «трава стоит коряво».
int   therb_planes(void);
float therb_plane_angle(void);
float therb_plane_yaw(void);

// Матрица размещения куста (низ — в base, верх — над ним).
Matrix therb_matrix(Vector3 base, float w, float h, float sway_rad);

// Спрайты предметов для полёта: атлас, тайл травы, тайл монеты (-1 — нет).
void therb_set_item_sprites(Texture2D atlas, int herb_segment, int coin_segment);
Texture2D therb_item_texture(void);
int therb_item_segment(const char *item);

// Отдельный проход отрисовки травы: внутри BeginMode3D, после мешей мира.
// time — секунды с начала игры (для покачивания на ветру).
void therb_draw(const TInteract *in, float time);

#endif // T_HERB_H
