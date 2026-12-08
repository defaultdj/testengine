// =============================================================================
//  t_asset.h — пайплайн ассетов: меш отдельно, текстура отдельно
// =============================================================================
//  Как это работает (важно для тебя как художника):
//
//    assets/models/sword.glb          <- меш из Blender (геометрия)
//    assets/textures/sword_blade.png  <- текстура (можно менять отдельно)
//
//    assets/models/sword.asset        <- необязательный текстовый файл
//                                        рядом с моделью, который говорит
//                                        движку, какую текстуру натянуть:
//
//        mesh = sword.glb
//        texture = textures/sword_blade.png
//        scale = 1.0
//        yaw = 90
//        pivot = center        ; center | bottom
//
//  Если .asset нет — движок возьмёт текстуру, вшитую в модель (если она там
//  есть), иначе поставит металл/дерево по имени файла (эвристика).
// =============================================================================
#ifndef T_ASSET_H
#define T_ASSET_H

#include "t_common.h"

#define TASSET_MAX_PROPS 64

typedef struct TProp {
    char      name[64];
    Model     model;
    Texture2D texture;        // отдельная текстура (если задана)
    bool      loaded;
    bool      has_texture;

    // Трансформация
    Vector3   position;
    float     yaw;            // градусы
    float     scale;
    float     spin_speed;     // градусы/с, для "витрины"
    bool      spin;

    // Для расчёта габаритов/подставки
    BoundingBox bounds;
    float     height;
    char      source_file[256];
    char      model_path[256];      // откуда загружена (для сообщений)
} TProp;

typedef struct TAssetSet {
    TProp   props[TASSET_MAX_PROPS];
    int     prop_count;
    char    asset_dir[256];
} TAssetSet;

// Инициализация: сканирует asset_dir/models/*.asset и *.glb
void tasset_init(TAssetSet *set, const char *asset_dir);

// Добавить один проп программно (например, оружие на пьедестале).
// texture_name — имя в TTextureBank или NULL. Если файла модели нет —
// создаётся запасная процедурная модель, чтобы сцена не была пустой.
bool tasset_add_prop(TAssetSet *set, const char *mesh_file, const char *texture_file,
                     Vector3 position, float scale, float yaw);

// Обновление анимаций (вращение витрины)
void tasset_update(TAssetSet *set, float dt);

// Отрисовка всех пропов
// Матрица размещения пропа (масштаб -> поворот -> перенос, низ на полу).
// Отдельно от отрисовки — чтобы автотест проверял её, а не свою копию.
Matrix tasset_prop_matrix(const TProp *p);

void tasset_draw(const TAssetSet *set);

// Нейтральная текстура для моделей без своей: чтобы они не были белыми
// прямоугольниками. Генерируется один раз.
Texture2D tasset_placeholder_texture(void);

void tasset_shutdown(TAssetSet *set);

#endif // T_ASSET_H
