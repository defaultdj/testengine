// =============================================================================
//  t_frame.c — отрисовка 2D-рамки вокруг объекта в прицеле
// =============================================================================
//  Здесь только рисование: уголки, панель, подпись, сообщение. Вся логика
//  («что показать», «доступно ли», «что писать в строке действия») живёт
//  в t_interact.c — её и проверяют тесты без GL.
//
//  Вынесено из t_interact.c шагом 1 рефакторинга: файл стал меньше на ~320
//  строк, поведение не менялось ни на пиксель.
// =============================================================================
#include "t_frame.h"

#include "t_npc.h"
#include "t_hud.h"

// Пересчёт «сырого» каскада в альфу с задержкой: пока v не дошло до lo,
// строка не видна вовсе, дальше проявляется плавно (smoothstep).
//
//  Функция живёт здесь, а не в t_interact.c: раньше она была static рядом
//  с tinter_draw_focus_frame и использовалась только ею. Вынесли вместе
//  с вызывающей — иначе пришлось бы её экспортировать из t_interact.h
//  без нужды.
static float frame_remap01(float v, float lo, float len)
{
    float t = (v - lo)/len;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t*t*(3.0f - 2.0f*t);
}

// ---- Захват цели ------------------------------------------------------------
//
//  Задержка старта уголка — доля всего захвата. 0.15 даёт 0 / 15 / 30 / 45 %
//  от TINTER_LOCK_SECONDS: на 0.24 с это 0 / 36 / 72 / 108 мс. Разница
//  заметна глазом, но не превращается в «очередь» — рамка собирается
//  одним движением, просто не разом.
#define TFRAME_LOCK_STAGGER 0.15f

//  Засечка пробегает контур за первые 72 % захвата: к моменту, когда
//  последний уголок защёлкнулся, сканер уже погас. Иначе два движения
//  спорят за внимание.
#define TFRAME_LOCK_SWEEP 0.72f

float tframe_lock_arm(int corner, float lock)
{
    if (lock <= 0.0f) return 0.0f;
    if (lock >= 1.0f) return 1.0f;

    if (corner < 0) corner = 0;
    corner &= 3;

    float delay = TFRAME_LOCK_STAGGER*(float)corner;
    float t = (lock - delay)/(1.0f - delay);

    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    //  smoothstep: уголок трогается мягко и так же мягко останавливается.
    //  Линейный рост читался как «ползёт», а не «защёлкнулся».
    return t*t*(3.0f - 2.0f*t);
}

float tframe_lock_sweep(float lock)
{
    if (lock <= 0.0f || lock >= 1.0f) return -1.0f;

    float s = lock/TFRAME_LOCK_SWEEP;
    if (s >= 1.0f) return -1.0f;

    return s;
}

//  Засечка-сканер: короткий яркий штрих с тусклым хвостом, бегущий по
//  периметру рамки. Края не закругляются — прибор не рисовал бы «каплю».
static void draw_lock_sweep(Rectangle r, float s, float ui, Color color)
{
    if (s < 0.0f) return;

    float w = r.width, h = r.height;
    if (w < 4.0f || h < 4.0f) return;

    float per = 2.0f*(w + h);
    float p   = s*per;

    int   edge;
    float along;

    if      (p < w)          { edge = 0; along = p; }
    else if (p < w + h)      { edge = 1; along = p - w; }
    else if (p < w*2.0f + h) { edge = 2; along = p - w - h; }
    else                     { edge = 3; along = p - w*2.0f - h; }

    float len = (edge == 0 || edge == 2) ? w : h;
    if (along > len) along = len;

    float seg = fmaxf(12.0f, 20.0f*ui);
    float t0  = along - seg;
    if (t0 < 0.0f) t0 = 0.0f;

    float thick = fmaxf(1.0f, roundf(2.0f*ui));
    float head  = seg*0.4f;

    // Два прохода: тусклый хвост и яркая голова. Голова — та же геометрия,
    // только короче и светлее: отдельная форма не нужна.
    for (int pass = 0; pass < 2; pass++)
    {
        float a = (pass == 0) ? t0 : fmaxf(t0, along - head);
        float b = along;
        if (b - a < 0.5f) continue;

        //  Голова светлее хвоста, но выводится ИЗ цвета рамки: у
        //  недоступной цели контур приглушён, и белая засечка на нём
        //  выглядела бы как «сюда можно», то есть врала бы.
        Color c = (pass == 0)
                ? (Color){ color.r, color.g, color.b,
                           (unsigned char)(color.a*0.35f) }
                : (Color){ (unsigned char)(color.r + (255 - color.r)*0.55f),
                           (unsigned char)(color.g + (255 - color.g)*0.55f),
                           (unsigned char)(color.b + (255 - color.b)*0.55f),
                           color.a };

        Rectangle sr;

        if      (edge == 0) sr = (Rectangle){ r.x + a, r.y, b - a, thick };
        else if (edge == 1) sr = (Rectangle){ r.x + w - thick, r.y + a, thick, b - a };
        else if (edge == 2) sr = (Rectangle){ r.x + a, r.y + h - thick, b - a, thick };
        else                sr = (Rectangle){ r.x, r.y + a, thick, b - a };

        DrawRectangle((int)roundf(sr.x), (int)roundf(sr.y),
                      (int)roundf(sr.width), (int)roundf(sr.height), c);
    }
}

void tframe_draw_focus_frame(const TInteract *in, Camera3D cam)
{
    int idx = tinter_frame_target_index(in);
    if (idx < 0) return;

    const TInterObject *o = &in->objects[idx];

    //  Видимость цели считаем ЗДЕСЬ, а не берём in->cover.
    //
    //  Причина: пока рамка гаснет (frame_index уже -1, рисуется frame_ghost),
    //  in->cover относится к НОВОЙ цели или к «ничего». А рамка гаснет на
    //  СТАРОМ объекте — и если игрок успел шагнуть за угол, эта рамка должна
    //  стать отметкой «за укрытием», а не обводить то, чего больше не видно.
    //  Один лишний расчёт луча на кадр — дешевле, чем соврать в этот момент.
    TInterCover cover = tinter_cover_at(in, idx, cam);

    //  Без карты (тесты, игра без геометрии) — доверяем тому, что посчитал
    //  tinter_update: тогда поведение остаётся прежним, и укрытия просто нет.
    if (!tinter_world_set()) cover = in->cover;

    //  Полностью скрытая цель: рамки НЕТ, вместо неё — ромб «здесь что-то
    //  есть, но не для тебя». Ниже считаем прямоугольник, чтобы отметке было
    //  куда встать: габарит на экране у перекрытого объекта всё равно есть,
    //  если он в поле зрения.
    const bool hidden = (cover == TINTER_COVER_HIDDEN);

    // Восемь углов коробки объекта: по ним получаем габарит на экране.
    float hx = o->size.x*0.5f, hz = o->size.z*0.5f;
    Vector3 base = o->base;
    base.y -= 0.02f;   // чуть ниже пола, чтобы нижний край не резался

    Vector3 corners[8] = {
        { base.x - hx, base.y,          base.z - hz },
        { base.x + hx, base.y,          base.z - hz },
        { base.x - hx, base.y,          base.z + hz },
        { base.x + hx, base.y,          base.z + hz },
        { base.x - hx, base.y + o->size.y, base.z - hz },
        { base.x + hx, base.y + o->size.y, base.z - hz },
        { base.x - hx, base.y + o->size.y, base.z + hz },
        { base.x + hx, base.y + o->size.y, base.z + hz },
    };

    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    int visible = 0;

    for (int i = 0; i < 8; i++)
    {
        Vector2 p = GetWorldToScreen(corners[i], cam);

        // Объект позади камеры — GetWorldToScreen вернёт мусорные значения.
        if (!isfinite(p.x) || !isfinite(p.y)) continue;
        if (p.x < -4000.0f || p.x > 8000.0f || p.y < -4000.0f || p.y > 8000.0f) continue;

        if (p.x < minx) minx = p.x;
        if (p.y < miny) miny = p.y;
        if (p.x > maxx) maxx = p.x;
        if (p.y > maxy) maxy = p.y;
        visible++;
    }

    if (visible < 2) return;

    float cx0 = (minx + maxx)*0.5f;
    float cy0 = (miny + maxy)*0.5f;

    // Воздух по краям растёт с расстоянием: вблизи 14 px, вдали до 26 —
    // рамка «парит» вокруг предмета, а не обнимает его вплотную.
    float dist = Vector3Distance(cam.position, o->base);
    float pad = 14.0f + dist*4.0f;
    if (pad > 26.0f) pad = 26.0f;

    // ЧЕЛОВЕК: рамка по ГОЛОВЕ И ПЛЕЧАМ, а не по всему габариту.
    //
    //  Габарит человека — 1.75 м цилиндра: рамка выше роста, подпись над ней
    //  висит над шляпой и перекрывает её, а при разговоре вплотную — половину
    //  экрана. Голова и плечи — это то, на что мы смотрим, и рамка там
    //  читается как «вот собеседник».
    float top_limit = 1e9f;

    if (o->kind == THING_NPC)
    {
        const TNpcModel *role = tnpc_role_model(tinter_npc_set(), o->npc_role);

        if (role && role->loaded && role->head_center.y > 0.1f)
        {
            Matrix mat = tnpc_model_matrix(role, o->position, o->yaw);

            // Низ рамки — на уровне плеч: от головы вниз на полторы её
            // высоты. Верх — макушка (голова по костям, без кончика шляпы).
            float head = role->head_height > 0.05f ? role->head_height : 0.24f;

            Vector3 shoulder = { role->head_center.x, role->head_center.y - head*1.5f,
                                 role->head_center.z };
            Vector3 crown    = { role->head_center.x, role->head_center.y + head*0.5f,
                                 role->head_center.z };

            Vector2 sh = GetWorldToScreen(Vector3Transform(shoulder, mat), cam);
            Vector2 cr = GetWorldToScreen(Vector3Transform(crown, mat), cam);

            if (isfinite(sh.y) && isfinite(cr.y) && cr.y < sh.y)
            {
                miny = cr.y - 8.0f;
                maxy = sh.y + 8.0f;

                top_limit = miny;
            }
        }
    }

    Rectangle probe = { minx - pad, miny - pad, maxx - minx + pad*2, maxy - miny + pad*2 };

    T_UNUSED(top_limit);

    if (probe.width < 6.0f || probe.height < 6.0f) return;
    if (probe.width > GetScreenWidth()*1.5f) return;   // стоим вплотную — не рисуем

    Rectangle r = probe;

    // Минимальный размер: на мелкой траве вдали рамка схлопывалась в точку.
    const float min_side = 30.0f;
    if (r.width < min_side)  { r.x -= (min_side - r.width)*0.5f;  r.width = min_side; }
    if (r.height < min_side) { r.y -= (min_side - r.height)*0.5f; r.height = min_side; }

    // ---- Переезд с прошлой цели --------------------------------------------
    //  Интерполируем ИЗ старого места, пока morph не дошёл до 1. Это и есть
    //  «фокус переехал», вместо «мигнуло».
    Rectangle target_rect = r;

    if (in->frame_from_valid && in->frame_morph < 1.0f)
    {
        float m = in->frame_morph;
        float e = m*m*(3.0f - 2.0f*m);          // плавно, без рывка в конце

        r.x      = in->frame_from.x      + (target_rect.x      - in->frame_from.x)*e;
        r.y      = in->frame_from.y      + (target_rect.y      - in->frame_from.y)*e;
        r.width  = in->frame_from.width  + (target_rect.width  - in->frame_from.width)*e;
        r.height = in->frame_from.height + (target_rect.height - in->frame_from.height)*e;
    }

    // Запоминаем место этого кадра: из него будет переезд при смене цели.
    {
        TInteract *mutable_in = (TInteract *)in;
        mutable_in->frame_prev = r;
    }

    float ap = in->frame_spring;

    float H  = (float)GetScreenHeight();
    float ui = H/720.0f;                       // масштаб UI от высоты, а не «пикселей»
    if (ui < 1.0f) ui = 1.0f;
    if (ui > 2.5f) ui = 2.5f;

    // Общая прозрачность: на выходе рамка ГАСНЕТ, а не просто сжимается.
    float fade = ap*2.0f;
    if (fade > 1.0f) fade = 1.0f;

    // Рождение: уголки расходятся из центра. ap > 1 — перелёт.
    {
        float k = 0.2f + 0.8f*ap;
        r.x = cx0 + (r.x - cx0)*k;
        r.y = cy0 + (r.y - cy0)*k;
        r.width  *= k;
        r.height *= k;
    }

    // Дыхание только в hover. «calm» плавно уводит амплитуду к нулю, когда
    // цель выбрана (идёт frame_timer): рамка замирает без щелчка.
    //
    //  Раньше frame_clock и calm были static внутри функции — то есть общими
    //  на процесс. Тесты гоняют два мира в одном процессе, и такое состояние
    //  уже подводило. Теперь оба живут в структуре (clock/calm) и сбрасываются
    //  в tinter_init.
    {
        TInteract *mi = (TInteract *)in;

        float dt_f = GetFrameTime();
        mi->clock += dt_f;

        float calm_t = (in->frame_timer > 0.0f) ? 1.0f : 0.0f;
        float a = dt_f*14.0f; if (a > 1.0f) a = 1.0f;
        mi->calm += (calm_t - mi->calm)*a;

        if (!in->frame_from_valid || in->frame_morph >= 1.0f)
        {
            float breath = sinf(mi->clock*(6.28318531f/2.5f))*1.5f*(1.0f - mi->calm);
            r.x -= breath; r.y -= breath;
            r.width += breath*2.0f; r.height += breath*2.0f;
        }
    }

    bool held = (in->frame_timer > 0.0f);

    // Контур нейтральный. Акцент (янтарь) — только на кнопке действия.
    Color frame_col = held ? (Color){ 206, 206, 198, 215 }
                           : (Color){ 236, 234, 226, 235 };

    // ---- Отклик: пружина, а не линейное сжатие -----------------------------
    //
    //  1) Нажатие — тычок ВНУТРЬ (2.8 %), возврат с перелётом: рамка
    //     сжимается и чуть выходит за норму. Линейное сжатие читалось как
    //     «дёрнулось», пружина — как «нажалось».
    //  2) Успех — толчок НАРУЖУ (1.5 %): «отпустило».
    //  3) Провал — вжатие 3 % и тряска 0.05 с. Знак тряски от ФАЗЫ, а не от
    //     static: кадр повторяем, и два мира не мешают друг другу.
    //
    //  Сама форма отклика считается в tinter_response — её проверяют тесты.
    {
        float rscale = 1.0f, rshift = 0.0f;
        tinter_response(in, &rscale, &rshift);

        if (rscale != 1.0f)
        {
            r.x = cx0 + (r.x - cx0)*rscale;
            r.y = cy0 + (r.y - cy0)*rscale;
            r.width  *= rscale;
            r.height *= rscale;
        }

        if (rshift != 0.0f) r.x += rshift;
    }

    if (in->frame_flash > 0.0f)
    {
        float f = in->frame_flash;

        if (in->frame_flash_deny)
        {
            frame_col = (Color){ (unsigned char)(232 + 20*f), (unsigned char)(110*f + 60*(1.0f - f)),
                                 (unsigned char)(80*(1.0f - f) + 40*f), frame_col.a };
        }
        else
        {
            frame_col = (Color){ 255, (unsigned char)(224 + 30*f),
                                 (unsigned char)(160 + 60*f), frame_col.a };
        }

        // Успех «расходится»: контур на эти 180 мс чуть больше.
        float g = 1.0f + 0.035f*f;
        r.x = r.x - r.width *(g - 1.0f)*0.5f;
        r.y = r.y - r.height*(g - 1.0f)*0.5f;
        r.width  *= g;
        r.height *= g;
    }

    // ---- У краёв экрана рамка ПРИЖИМАЕТСЯ, а не обрезается -------------------
    {
        const float safe = 6.0f*ui;
        float sw = (float)GetScreenWidth();

        if (r.x < safe)                 { r.width  -= safe - r.x; r.x = safe; }
        if (r.y < safe)                 { r.height -= safe - r.y; r.y = safe; }
        if (r.x + r.width  > sw - safe) r.width  = sw - safe - r.x;
        if (r.y + r.height > H  - safe) r.height = H  - safe - r.y;

        if (r.width  < 14.0f) r.width  = 14.0f;
        if (r.height < 14.0f) r.height = 14.0f;
    }

    // ---- Что писать: панель прибора -----------------------------------------
    //
    //  Раньше здесь собиралась подпись из трёх строк (название, действие,
    //  сообщение) и клалась плашкой рядом с рамкой. Deus Ex так не делал: он
    //  показывал ПОКАЗАНИЕ прибора — несколько коротких строк с состоянием
    //  цели, выноской и дистанцией. Отсюда панель:
    //
    //    строка 1  название цели
    //    строка 2  вид · дистанция до неё
    //    строка 3  СОСТОЯНИЕ (закрыто / пусто / растёт 60% / перекрыто)
    //    строка 4  у человека — отношение («насторожен»)
    //    строка 5  у человека — что он говорит прямо сейчас
    //
    //  Содержимое строк считается в tinter_panel_lines: там его проверяют
    //  тесты. Здесь — только место и кисть.
    char  rows[TINTER_PANEL_MAX][TINTER_PANEL_TEXT];
    Color row_cols[TINTER_PANEL_MAX];
    int   row_n = tinter_panel_lines(in, o, cover, rows, row_cols, TINTER_PANEL_MAX);

    //  Строка действия («[E] сорвать» / причина отказа) идёт ОТДЕЛЬНО, ниже:
    //  это не данные о цели, а то, что игроку предлагают сделать. Смешивать
    //  их в одном списке — та же ошибка, что «[E] торговать (Q — поговорить)»:
    //  прибор начинал обещать не то, что произойдёт.
    char action[96];
    tinter_frame_action_text_pick(o, &in->pick, action, sizeof(action));

    bool unavailable = tinter_unavailable_reason(o, NULL, 0);

    // Печатаем текст по букве (сообщение после действия) — приём из
    // двухтысячных: глаз ловит движение текста раньше, чем прочитает его.
    char typed[128];
    const char *msg = tinter_frame_message(in);
    snprintf(typed, sizeof(typed), "%s", msg);

    if (msg[0] && in->frame_msg_chars < (int)strlen(msg))
    {
        int n = in->frame_msg_chars;
        if (n < 0) n = 0;
        if (n > (int)sizeof(typed) - 1) n = (int)sizeof(typed) - 1;

        while (n > 0 && ((unsigned char)msg[n] & 0xC0) == 0x80) n--;   // не режем букву
        typed[n] = '\0';
    }

    //  Каскад: контур → панель → строка действия. Раньше название и действия
    //  шли двумя отдельными альфами (frame_info / frame_actions). Теперь
    //  каскадом управляет сама панель (in->panel, свой вход/выход 0.18/0.22 с),
    //  а frame_info/frame_actions остались для отладочной панели F10 и тестов.
    float ta = frame_remap01(in->frame_info,    0.43f, 0.57f)*fade;
    float aa = frame_remap01(in->frame_actions, 0.50f, 0.50f)*fade;
    T_UNUSED(ta);
    T_UNUSED(aa);

    //  Крышка панели (panel) идёт поверх каскада: она медленнее и это видно.
    float pa = in->panel*fade;
    if (pa > 1.0f) pa = 1.0f;

    // ---- Место панели -------------------------------------------------------
    //  Строк в панели столько, сколько их реально есть, плюс строка действия.
    //  Считаем ДО рисования: подпись о результате тоже надо куда-то поставить,
    //  и она должна знать, где панель (иначе ляжет на неё).
    float ui_h = (float)GetScreenHeight()/720.0f;
    if (ui_h < 1.0f) ui_h = 1.0f;

    float row_h = 16.0f*ui_h;
    int   panel_rows = row_n + 1;              // + строка действия

    TTargetPanel panel;
    thud_panel_rect(r, panel_rows, row_h, 132.0f*ui_h, &panel);

    //  Сообщение после действия («взял: полынь») — отдельная строка ПОД
    //  панелью. Так она не сдвигает показания и не перерисовывает панель
    //  в момент, когда игрок уже начал её читать.
    float msg_alpha = in->frame_msg_alpha;
    Rectangle msg_box = { panel.box.x, panel.box.y + panel.box.height + 6.0f,
                          panel.box.width, 18.0f*ui_h };

    if (msg_box.y + msg_box.height > H - 6.0f)
        msg_box.y = panel.box.y - msg_box.height - 6.0f;

    // ---- Геометрия контура --------------------------------------------------
    float hold = (in->hold_index >= 0) ? in->hold : 0.0f;
    if (hold > 1.0f) hold = 1.0f;

    float arm   = (8.0f + 8.0f*(ap > 1.0f ? 1.0f : ap))*ui*(1.0f + 0.30f*hold);
    // Толщина от высоты экрана: 720p → 1, 1080p → 2, 1440p → 3.
    float thick = fmaxf(1.0f, roundf(ui));

    // Альфа контура: при переезде рамка чуть прозрачнее — так переход
    // читается мягче.
    if (in->frame_from_valid && in->frame_morph < 1.0f)
    {
        float a = 0.55f + 0.45f*in->frame_morph;
        frame_col.a = (unsigned char)(frame_col.a*a);
    }

    frame_col.a = (unsigned char)(frame_col.a*fade);

    // Недоступное — приглушённый контур: не «светится», но и не исчезает.
    // Без этого игрок не понимал, что рамка вообще что-то нашла.
    if (unavailable)
    {
        frame_col = (Color){ (unsigned char)(frame_col.r*0.62f),
                             (unsigned char)(frame_col.g*0.62f),
                             (unsigned char)(frame_col.b*0.66f),
                             (unsigned char)(frame_col.a*0.72f) };
    }

    // ---- ПЕРЕКРЫТО: контур пунктиром ---------------------------------------
    //
    //  Здесь нельзя оставлять сплошной контур. Сплошной читается как «цель
    //  в руках», а она за стеной: игрок начинает жать E сквозь камень.
    //  Пунктир — тот же уголок, но пунктирный, и это видно боковым зрением,
    //  ещё до чтения строки «ПЕРЕКРЫТО».
    const bool partial = (cover == TINTER_COVER_PARTIAL);

    if (hidden)
    {
        //  Только отметка. Ни уголков, ни полоски заряда: жать E некуда,
        //  и прибор об этом говорит формой, а не цветом.
        thud_draw_hidden_marker(r, fade, in->flow);

        TInteract *mi = (TInteract *)in;
        mi->frame_rect = r;
        mi->panel_rect = (Rectangle){ 0 };

        return;
    }

    if (partial)
    {
        //  Рисуем шесть коротких штрихов на каждой стороне вместо сплошных
        //  «уголков»: форма та же, характер другой.
        const float dash = fmaxf(3.0f, 4.0f*ui);
        const float gap  = fmaxf(3.0f, 4.0f*ui);
        const float arm_limit = fminf(r.width, r.height)*0.5f;

        float arm_p = fminf(arm, arm_limit);
        if (arm_p < dash*2.0f) arm_p = dash*2.0f;

        float step = dash + gap;
        int   cnt  = (int)(arm_p/step);
        if (cnt < 1) cnt = 1;

        for (int i = 0; i < cnt; i++)
        {
            float off = (float)i*step;

            // верх-лево (горизонталь и вертикаль), и так по кругу
            DrawRectangle((int)(r.x + off), (int)r.y, (int)dash, (int)thick, frame_col);
            DrawRectangle((int)r.x, (int)(r.y + off), (int)thick, (int)dash, frame_col);

            DrawRectangle((int)(r.x + r.width - off - dash), (int)r.y,
                          (int)dash, (int)thick, frame_col);
            DrawRectangle((int)(r.x + r.width - thick), (int)(r.y + off),
                          (int)thick, (int)dash, frame_col);

            DrawRectangle((int)(r.x + off), (int)(r.y + r.height - thick),
                          (int)dash, (int)thick, frame_col);
            DrawRectangle((int)r.x, (int)(r.y + r.height - off - dash),
                          (int)thick, (int)dash, frame_col);

            DrawRectangle((int)(r.x + r.width - off - dash), (int)(r.y + r.height - thick),
                          (int)dash, (int)thick, frame_col);
            DrawRectangle((int)(r.x + r.width - thick), (int)(r.y + r.height - off - dash),
                          (int)thick, (int)dash, frame_col);
        }
    }
    else
    {
        //  Захват: каждое плечо растёт своей долей, поэтому рамка
        //  «собирается» по уголкам. При lock = 1 это обычные четыре L.
        float arms[4];

        for (int i = 0; i < 4; i++)
            arms[i] = arm*tframe_lock_arm(i, in->frame_lock);

        thud_draw_corner_frame_arms(r, frame_col, thick, arms);
    }

    //  Засечка-сканер бежит поверх контура: она часть захвата, а не
    //  отдельное окно. На пунктирном контуре (перекрытая цель) она читалась
    //  бы как ещё один штрих, поэтому там её нет.
    if (!partial)
    {
        float sweep = tframe_lock_sweep(in->frame_lock);
        if (sweep >= 0.0f) draw_lock_sweep(r, sweep, ui, frame_col);
    }

    // Полоска заряда — ПОСЛЕ рамки, но ДО панели: она часть рамки, а не
    // отдельное окно.
    thud_draw_hold_progress(r, hold, frame_col, ui);

    // ---- Панель и выноска ---------------------------------------------------
    {
        //  Строки уходят в HUD как есть; последняя — строка действия, с
        //  янтарной клавишей внутри. Цвет клавиши задаёт HUD, а не данные.
        TPanelLine lines[TINTER_PANEL_MAX + 1];
        int n = 0;

        for (int i = 0; i < row_n && n < TINTER_PANEL_MAX; i++, n++)
        {
            //  «%.63s»: панель отдаёт строки фиксированной длины, и обрезка
            //  здесь нужна явная — иначе компилятор справедливо ругается,
            //  что буфер строки меньше источника, а игрок увидит мусор на
            //  конце строки при смене шрифта с узкого на широкий.
            snprintf(lines[n].text, sizeof(lines[n].text), "%.63s", rows[i]);
            lines[n].color = row_cols[i];
        }

        if (action[0])
        {
            snprintf(lines[n].text, sizeof(lines[n].text), "%.63s", action);
            lines[n].color = unavailable ? (Color){ 176, 96, 76, 255 }
                                         : (Color){ 235, 214, 168, 255 };
            n++;
        }

        //  Альфа строк: панель появляется своим ходом (pa), но ПЕРВАЯ строка
        //  не должна ждать каскада — она часть показания.
        float glitch = in->glitch;

        if (pa > 0.02f)
        {
            thud_draw_target_panel(&panel, lines, pa, in->flow, glitch);

            //  Запоминаем место панели: подпись о результате прижимается к
            //  ней, а не к центру экрана.
            {
                TInteract *mi = (TInteract *)in;
                mi->panel_rect = panel.box;
                mi->frame_rect = r;
            }
        }
    }

    // ---- Сообщение о результате ---------------------------------------------
    //  Отдельно от панели и с печатью по буквам: это не показание прибора,
    //  а «что произошло». Держим под панелью, в той же колонке.
    if (msg_alpha > 0.01f && typed[0])
    {
        Font font = thud_font();
        float size = 14.0f*ui_h;

        Vector2 m = MeasureTextEx(font, msg, size, 1.0f);
        float tw = m.x;

        //  Жёсткая ширина — ширина панели: сообщение не должно растягивать
        //  колонку. Длинное сообщение режем по словам, а не по буквам.
        float max_w = panel.box.width - 14.0f*ui_h;

        if (tw <= max_w)
        {
            const char *cut = typed;
            Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);
            draw_text_shadow(font, cut,
                             (Vector2){ roundf(msg_box.x + 7.0f*ui_h),
                                        roundf(msg_box.y) }, size, mc);
        }
        else
        {
            //  Перенос по словам выполняет t_ui (там уже есть готовый
            //  измеритель), но тянуть UI в t_frame ради двух строк — нет.
            //  Поэтому здесь один честный приём: режем по последнему пробелу
            //  и печатаем две строки.
            char first[128];
            snprintf(first, sizeof(first), "%s", typed);

            int cut_at = -1;
            for (int i = 0; first[i]; i++)
            {
                if (first[i] != ' ') continue;

                first[i] = '\0';
                Vector2 w = MeasureTextEx(font, first, size, 1.0f);
                first[i] = ' ';

                if (w.x > max_w) break;
                cut_at = i;
            }

            if (cut_at > 0)
            {
                first[cut_at] = '\0';
                const char *rest = typed + cut_at + 1;

                Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);

                draw_text_shadow(font, first,
                                 (Vector2){ roundf(msg_box.x + 7.0f*ui_h), roundf(msg_box.y) },
                                 size, mc);
                draw_text_shadow(font, rest,
                                 (Vector2){ roundf(msg_box.x + 7.0f*ui_h), roundf(msg_box.y + size + 2.0f) },
                                 size, mc);
            }
            else
            {
                Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);
                draw_text_shadow(font, typed,
                                 (Vector2){ roundf(msg_box.x + 7.0f*ui_h), roundf(msg_box.y) },
                                 size, mc);
            }
        }
    }
}
