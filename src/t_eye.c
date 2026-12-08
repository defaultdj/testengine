// =============================================================================
//  t_eye.c — панель «что видно» (см. t_eye.h)
// =============================================================================
//  Рисуется поверх всего, справа. Ничего не меняет: только читает поля
//  движка. Поэтому её можно включать в любой момент и не бояться, что она
//  повлияет на то, что мы тестируем.
//
//  Значения печатаются "как есть" (метры, пиксели, секунды), без округления
//  до красивых чисел: их сверяют с тем, что видно, а не читают как отчёт.
// =============================================================================
#include "t_eye.h"
#include "t_hud.h"

#include <stdio.h>
#include <string.h>

// Ширина панели. 320 — хватает самой длинной строке (роль + кость + углы)
// и при этом не закрывает центр экрана даже на 1280.
#define TEYE_WIDTH 320.0f

static int g_eye_lines = 0;

void teye_init(void)
{
    g_eye_lines = 0;
}

// -----------------------------------------------------------------------------
//  Названия для человека
// -----------------------------------------------------------------------------
static const char *kind_name(int kind)
{
    switch (kind)
    {
        case THING_CHEST:   return "сундук";
        case THING_CABINET: return "шкаф";
        case THING_PLANT:   return "растение";
        case THING_DOOR:    return "дверь";
        case THING_NOTE:    return "записка";
        case THING_NPC:     return "человек";
        default:            return "?";
    }
}

// Таблица «тайл -> сколько крупных клеток». Раньше было константой 10,
// и пятно выглядело кашей: 10 клеток на лицо — это четыре пятна.
static int blocks_across(void)
{
    float inset = 0.5f*(1.0f - 1.0f/(1.0f + TCCTV_REGION_MARGIN));
    float used  = (float)TCCTV_SOURCE_PX*(1.0f - 2.0f*inset);
    int   n     = (int)(used + 0.5f);
    return n > 0 ? n : 0;
}

void teye_capture(TEyeFrame *f,
                  const TInteract *inter,
                  const TCctv *cctv,
                  const TNpcSet *npcs,
                  Camera3D cam,
                  int light_count)
{
    if (!f) return;

    memset(f, 0, sizeof(*f));

    f->cam_pos     = cam.position;
    f->cam_target  = cam.target;
    f->fov         = cam.fovy;
    f->fps         = GetFPS();
    f->frame_time_ms = GetFrameTime()*1000.0f;
    f->focused     = inter ? inter->focused : -1;
    f->object_count = inter ? inter->object_count : 0;

    if (npcs) f->npc_count = tnpc_loaded_count(npcs);

    f->light_count = light_count;

    // ---- Прицел -------------------------------------------------------------
    if (inter && inter->focused >= 0 && inter->focused < inter->object_count)
    {
        const TInterObject *o = &inter->objects[inter->focused];

        f->has_object = true;
        f->obj_kind   = (int)o->kind;
        f->obj_used   = o->used;

        snprintf(f->obj_name,  sizeof(f->obj_name),  "%s", o->name);
        snprintf(f->obj_title, sizeof(f->obj_title), "%s", o->title[0] ? o->title : o->name);
        snprintf(f->obj_role,  sizeof(f->obj_role),  "%s", o->npc_role);
        snprintf(f->obj_shop,  sizeof(f->obj_shop),  "%s", o->shop);

        // То же число, по которому игра решает «дотянулся ли»: до ближайшей
        // точки габарита, а не до центра внутри предмета. Раньше F10
        // показывал одно, а прицел считал другое — и по отладке нельзя было
        // понять, почему человек в 2.1 м не берётся в фокус.
        f->obj_distance = tinter_reach_to_box(o, cam.position);

        // ---- Человек: модель и голова --------------------------------------
        if (o->kind == THING_NPC && npcs)
        {
            const TNpcModel *role = tnpc_role_model(npcs, o->npc_role);

            if (role && role->loaded)
            {
                f->npc_has_model  = true;
                //  Ограничиваем длину явно: role_name — 40 байт, npc_role —
                //  24, и gcc честно ругался на возможное обрезание.
                snprintf(f->npc_role, sizeof(f->npc_role), "%.*s",
                         (int)sizeof(f->npc_role) - 1, role->role_name);

                f->npc_meshes     = role->model.meshCount;
                f->npc_bones      = (int)role->model.skeleton.boneCount;
                f->npc_head_bone  = role->head_bone;
                f->npc_head_parent = role->head_bone_parent;
                f->npc_height     = role->body_height;
                f->npc_head_height = role->head_height;
                f->npc_head_y     = role->head_center.y;
                f->npc_pose_own   = role->head_locked;
                f->npc_head_yaw   = role->head_lock_yaw*RAD2DEG;
            }
        }
    }

    // ---- Пятно на лице ------------------------------------------------------
    if (cctv)
    {
        f->cctv_appear  = cctv->appear;
        f->cctv_visible = (cctv->ready && cctv->appear >= 0.01f && cctv->box.width >= 1.0f);

        if (f->cctv_visible)
        {
            f->cctv_box    = cctv->box;
            f->cctv_region = tcctv_region_for(cctv, cctv->box);
            f->cctv_blocks = blocks_across();

            snprintf(f->cctv_name, sizeof(f->cctv_name), "%s", cctv->name);
        }
    }

    // ---- Рамка --------------------------------------------------------------
    if (inter)
    {
        f->frame_visible = (inter->frame_index >= 0);
        f->frame_spring  = inter->frame_spring;
        f->frame_info    = inter->frame_info;
        f->frame_actions = inter->frame_actions;
        f->frame_press   = inter->frame_press;
        f->frame_flash   = inter->frame_flash;
        f->frame_deny    = inter->frame_flash_deny;
        f->frame_shake   = inter->frame_shake;

        f->panel_open    = inter->panel;
        f->panel_reveal  = inter->reveal;
        f->obj_visible   = inter->visible;
        f->obj_cover     = (int)inter->cover;
    }
}

// -----------------------------------------------------------------------------
//  Отрисовка
// -----------------------------------------------------------------------------
//  Плотно, мелко, без рамок и украшений: это инструмент, а не интерфейс.
//  Строки собираются в буфер и печатаются одним вызовом — так дешевле и
//  видно ровно одно место, где меняется формат.
void teye_draw(const TEyeFrame *f)
{
    if (!f) return;

    char text[2048];
    int  n = 0;

    #define EYE(...) do { \
        int w = snprintf(text + n, sizeof(text) - (size_t)n, __VA_ARGS__); \
        if (w > 0) n += (w < (int)sizeof(text) - n) ? w : (int)sizeof(text) - n - 1; \
    } while (0)

    EYE("КАДР  %d FPS  %.1f мс\n", f->fps, (double)f->frame_time_ms);
    EYE("камера %.2f %.2f %.2f\n", (double)f->cam_pos.x, (double)f->cam_pos.y, (double)f->cam_pos.z);
    EYE("fov %.0f  объектов %d  людей %d  света %d\n",
        (double)f->fov, f->object_count, f->npc_count, f->light_count);
    EYE("\n");

    EYE("ПРИЦЕЛ  #%d\n", f->focused);

    if (f->has_object)
    {
        EYE("%s  (%s)\n", f->obj_title, kind_name(f->obj_kind));
        EYE("name \"%s\"%s\n", f->obj_name, f->obj_used ? "  СНЯТ/ПУСТ" : "");
        EYE("дистанция %.2f м\n", (double)f->obj_distance);

        if (f->obj_shop[0]) EYE("прилавок \"%s\"\n", f->obj_shop);

        //  Укрытие — прямо в панели, а не в голове: «почему E не сработал»
        //  и «почему рамки нет» отвечаются этими тремя числами.
        {
            const char *cv = (f->obj_cover == (int)TINTER_COVER_HIDDEN) ? "скрыто"
                           : (f->obj_cover == (int)TINTER_COVER_PARTIAL) ? "перекрыто"
                           : "видно";
            EYE("видно %.2f  укрытие %s\n", (double)f->obj_visible, cv);
        }
    }
    else
    {
        EYE("ничего\n");
    }
    EYE("\n");

    EYE("ЛИЦО  %s\n", f->cctv_visible ? "видно" : "нет");
    if (f->cctv_visible)
    {
        EYE("пятно  x%.0f y%.0f  %.0fx%.0f px\n",
            (double)f->cctv_box.x, (double)f->cctv_box.y,
            (double)f->cctv_box.width, (double)f->cctv_box.height);
        EYE("снимок x%.0f y%.0f  %.0fx%.0f px\n",
            (double)f->cctv_region.x, (double)f->cctv_region.y,
            (double)f->cctv_region.width, (double)f->cctv_region.height);
        EYE("клеток по стороне %d  альфа %.2f\n", f->cctv_blocks, (double)f->cctv_appear);
        EYE("кто \"%s\"\n", f->cctv_name);
    }
    EYE("\n");

    EYE("РАМКА  %s\n", f->frame_visible ? "видно" : "нет");
    EYE("панель %.2f  печать %.2f\n",
        (double)f->panel_open, (double)f->panel_reveal);
    EYE("пружина %.2f%s  инфо %.2f  действия %.2f\n",
        (double)f->frame_spring,
        f->frame_spring > 1.001f ? " (перелёт)" : "",
        (double)f->frame_info, (double)f->frame_actions);

    if (f->frame_press > 0.0f || f->frame_flash > 0.0f || f->frame_shake > 0.0f)
    {
        EYE("нажатие %.2f  вспышка %.2f %s  дрожь %.2f\n",
            (double)f->frame_press, (double)f->frame_flash,
            f->frame_flash > 0.0f ? (f->frame_deny ? "ОТКАЗ" : "успех") : "",
            (double)f->frame_shake);
    }
    EYE("\n");

    EYE("ЧЕЛОВЕК  %s\n", f->npc_has_model ? "модель" : (f->has_object ? "заглушка-кубик" : "—"));

    if (f->npc_has_model)
    {
        EYE("роль \"%s\"  мешей %d  костей %d\n", f->npc_role, f->npc_meshes, f->npc_bones);
        EYE("рост %.2f м  голова %.2f м на y %.2f\n",
            (double)f->npc_height, (double)f->npc_head_height, (double)f->npc_head_y);

        if (f->npc_head_bone >= 0)
            EYE("кость головы [%d] родитель [%d]\n", f->npc_head_bone, f->npc_head_parent);
        else
            EYE("кости головы НЕТ: доворота не будет\n");

        EYE("поза своя: %s  доворот %.0f°\n",
            f->npc_pose_own ? "да" : "нет", (double)f->npc_head_yaw);
    }

    #undef EYE

    // ---- Подложка -----------------------------------------------------------
    // Шрифт выбирает thud_draw_text сам (кириллица после thud_init).
    const float size = 15.0f;
    const float line_h = 18.0f;
    const float pad = 10.0f;

    int lines = 1;
    for (const char *p = text; *p; p++) if (*p == '\n') lines++;

    float w = TEYE_WIDTH;
    float h = (float)lines*line_h + pad*2.0f;
    float x = (float)GetScreenWidth() - w;
    float y = 0.0f;

    DrawRectangle((int)x, (int)y, (int)w, (int)h, (Color){ 10, 10, 12, 190 });
    DrawRectangle((int)x, (int)y, 2, (int)h, (Color){ 190, 150, 80, 220 });

    float ty = y + pad;

    for (const char *p = text; *p; )
    {
        const char *nl = strchr(p, '\n');
        int len = nl ? (int)(nl - p) : (int)strlen(p);

        char line[256];
        if (len > (int)sizeof(line) - 1) len = (int)sizeof(line) - 1;
        memcpy(line, p, (size_t)len);
        line[len] = '\0';

        if (len > 0)
        {
            // Первые символы строки — заголовок раздела: печатаем ярче.
            bool heading = (line[0] != ' ' && line[0] >= 'A' && line[0] <= 'Z') ||
                           (unsigned char)line[0] >= 0x80;

            Color c = heading ? (Color){ 226, 200, 140, 255 }
                              : (Color){ 196, 190, 176, 255 };

            thud_draw_text(line, (Vector2){ x + pad, ty }, size, c);
        }

        ty += line_h;
        if (!nl) break;
        p = nl + 1;
    }

    g_eye_lines = lines;
}

// Для теста: панель вообще собирается и не падает на пустых данных.
int teye_last_line_count(void)
{
    return g_eye_lines;
}
