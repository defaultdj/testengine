// =============================================================================
//  t_eye.h — что видит игрок ПРЯМО СЕЙЧАС (отладка глазами, F10)
// =============================================================================
//  Зачем: часть ошибок видно только глазами, и чтобы понять «почему оно
//  выглядит так», приходится лазить по коду. Этот модуль отвечает одной
//  панелью на вопрос «что сейчас на экране»:
//
//    * в прицеле — кто это на самом деле (индекс объекта, вид, роль модели,
//      заголовок, состояние);
//    * пятно на лице — его прямоугольник, из какой области снимается кадр,
//      сколько там крупных клеток, какая альфа;
//    * рамка — пружина (с перелётом ли), каскад текста, где плашка;
//    * человек — есть ли модель, где голова, какая кость крутится;
//    * производительность — FPS, кадр в мс, сколько людей/объектов/света.
//
//  Цифры берутся из тех же полей, что и отрисовка, поэтому панель не может
//  «врать»: если она говорит «пятно 84x84», значит пятно нарисовано 84x84.
//
//  Панель НИЧЕГО не меняет в игре: только читает. Включается F10.
//
//  Отдельный модуль, а не строки в main.c, по одной причине: сюда
//  добавляются поля, и main.c от этого не пухнет.
// =============================================================================
#ifndef T_EYE_H
#define T_EYE_H

#include "t_common.h"
#include "t_cctv.h"
#include "t_interact.h"
#include "t_npc.h"

// Снимок «что было в этом кадре». Заполняется ДО отрисовки панели, потому
// что к моменту отрисовки часть данных уже не пересчитать.
typedef struct TEyeFrame {
    // Где и с каким FOV смотрели
    Vector3 cam_pos;
    Vector3 cam_target;
    float   fov;

    // Прицел
    int     focused;            // индекс объекта в TInteract, -1 — ничего
    int     object_count;
    int     npc_count;
    int     light_count;
    float   frame_time_ms;
    int     fps;

    // Прицел подробно (копия, чтобы не держать указатель на чужой массив)
    bool    has_object;
    int     obj_kind;           // TThingKind
    char    obj_name[64];       // внутреннее имя
    char    obj_title[64];      // что пишем на плашке
    char    obj_action[64];     // что можно сделать
    bool    obj_used;
    char    obj_role[24];       // роль модели для человека
    char    obj_shop[48];       // прилавок, если это торговец
    float   obj_distance;       // метров до габарита (как считает прицел)

    // Пятно на лице
    bool      cctv_visible;
    Rectangle cctv_box;         // куда рисуется пятно (экранные px)
    Rectangle cctv_region;      // что снимается в 32x32
    float     cctv_appear;      // 0..1
    int       cctv_blocks;      // сколько крупных клеток по стороне
    char      cctv_name[48];

    // Рамка
    bool  frame_visible;
    float frame_spring;         // 0..1.25 (перелёт видно по >1)
    float frame_info;           // 0..1 каскад названия
    float frame_actions;        // 0..1 каскад действий
    float frame_press;
    float frame_flash;
    bool  frame_deny;
    float frame_shake;

    // Человек в прицеле: модель и голова
    bool      npc_has_model;
    char      npc_role[24];
    int       npc_meshes;
    int       npc_bones;
    int       npc_head_bone;
    int       npc_head_parent;
    float     npc_height;        // рост модели, м
    float     npc_head_height;   // голова по костям, м
    float     npc_head_y;        // центр головы в системе модели
    bool      npc_pose_own;      // своя поза (голова повёрнута)
    float     npc_head_yaw;      // на сколько повёрнута голова, град
} TEyeFrame;

void teye_init(void);

// Заполнить снимок. Звать раз в кадр, ПОСЛЕ того как посчитаны прицел,
// пятно и рамка, и ДО отрисовки (то есть рядом с tinter_draw_focus_frame).
void teye_capture(TEyeFrame *f,
                  const TInteract *inter,
                  const TCctv *cctv,
                  const TNpcSet *npcs,
                  Camera3D cam,
                  int light_count);

// Панель на экране. Звать ПОСЛЕ EndDrawing-начала интерфейса, то есть с
// остальным HUD (внутри BeginDrawing).
void teye_draw(const TEyeFrame *f);

// Сколько строк заняла последняя панель (для автотеста).
int teye_last_line_count(void);

#endif // T_EYE_H
