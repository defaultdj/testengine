// =============================================================================
//  t_interupdate.c — кадр взаимодействия: рост, пружина рамки, удержание
// =============================================================================
//  Вынесено из t_interact.c: tinter_update — это ~580 строк на каждый кадр
//  (что выросло, как дрожит рамка, что под прицелом, сколько держат E).
//  Держать его рядом с добавлением объектов было дорого: правка суммы
//  требовала прокручивать анимации.
//
//  update_animations, tinter_open_anim и tinter_reach_to_box переехали
//  вместе с ним: это состояние того же кадра. Публичные имена остались
//  в t_interact.h — t_eye.c, t_intertext.c и тесты зовут их как раньше.
// =============================================================================
#include "t_interact.h"
#include "t_math.h"
#include "t_log.h"


static void update_animations(TInteract *in, float dt)
{
    // Крышки сундуков
    for (int i = 0; i < in->object_count; i++)
    {
        if (in->open_anim[i] <= 0.0f) continue;

        in->open_anim[i] += dt*3.0f;      // открывается за ~0.35 с
        if (in->open_anim[i] > 1.0f) in->open_anim[i] = 1.0f;
    }

    // Летящие предметы
    for (int i = 0; i < TINTER_MAX_PICKUPS; i++)
    {
        TPickup *p = &in->pickups[i];
        if (!p->active) continue;

        p->t += dt*0.85f;                  // полёт ~1.2 с
        if (p->t >= 1.0f) p->active = false;
    }

    // Слайдеры «трава +1»
    int w = 0;
    for (int i = 0; i < in->slider_count; i++)
    {
        TSlider *sl = &in->sliders[i];
        sl->t += dt;

        if (sl->t < 2.2f)              in->sliders[w++] = *sl;   // жив
    }
    in->slider_count = w;
}

float tinter_open_anim(const TInteract *in, int index)
{
    if (!in || index < 0 || index >= in->object_count) return 0.0f;
    return in->open_anim[index];
}

// -----------------------------------------------------------------------------
//  Что в прицеле
// -----------------------------------------------------------------------------
//  Правило простое и предсказуемое: объект должен быть близко (не дальше
//  вытянутой руки) и примерно по центру экрана. Из подходящих берём тот,
//  у которого угол до взгляда меньше всего.
// -----------------------------------------------------------------------------
// Насколько далеко рука от объекта: расстояние от точки до ближайшей точки
// габаритной коробки (не до центра внутри неё).
//
//  Точка внутри коробки даёт 0 — «стою в сундуке, значит дотянулся».
//  Отдельная функция, чтобы автотест проверял её, а не свою копию.
float tinter_reach_to_box(const TInterObject *o, Vector3 from)
{
    if (!o) return 1e9f;

    float hx = o->size.x*0.5f;
    float hz = o->size.z*0.5f;

    // Габарит по трём осям (по Y — от пола до верха, а не «половина вниз»:
    // предметы стоят на полу, а не подвешены).
    float minx = o->base.x - hx, maxx = o->base.x + hx;
    float miny = o->base.y,      maxy = o->base.y + o->size.y;
    float minz = o->base.z - hz, maxz = o->base.z + hz;

    // Ближайшая точка коробки к «from» — прижатие по каждой оси.
    float cx = from.x < minx ? minx : (from.x > maxx ? maxx : from.x);
    float cy = from.y < miny ? miny : (from.y > maxy ? maxy : from.y);
    float cz = from.z < minz ? minz : (from.z > maxz ? maxz : from.z);

    float dx = from.x - cx;
    float dy = from.y - cy;
    float dz = from.z - cz;

    return sqrtf(dx*dx + dy*dy + dz*dz);
}

void tinter_update(TInteract *in, Camera3D cam, float dt)
{
    if (!in) return;

    // Растения отрастают — но не «через N секунд», а на следующий день.
    //
    //  Раньше здесь тикал таймер на 25 секунд: на восьмиминутном дне трава
    //  успевала вырасти трижды за день, и «сбор трав» был бесконечным
    //  автоматом — стоило постоять на грядке. Теперь грядка помнит ДЕНЬ,
    //  в который её сорвали, и ждёт смены дня. День приходит снаружи
    //  (tinter_set_day), потому что его считает мир, а не грядка.
    for (int i = 0; i < in->object_count; i++)
    {
        TInterObject *o = &in->objects[i];
        if (o->kind != THING_PLANT) continue;

        // Земля после срыва гаснет со временем и без внимания игрока:
        // вырванное место живёт минуты, а не до перезапуска.
        if (o->pluck_scar > 0.0f)
        {
            o->pluck_scar -= dt/TINTER_PLUCK_SCAR_SECONDS;
            if (o->pluck_scar < 0.0f) o->pluck_scar = 0.0f;
        }

        //  Молодой куст набирает рост. Именно ЗДЕСЬ, до всяких continue:
        //  раньше этот блок стоял ниже, после `if (!o->used) continue`, и
        //  куст, выросший вчера, застревал молодым навсегда — рвать его
        //  было нельзя, а причина «ещё не выросло» висела вечно. Тест
        //  поймал именно это (полдня роста = 0.00).
        if (!o->used && o->regrow_grow < 1.0f)
        {
            o->regrow_grow += dt/TINTER_REGROW_GROW_SECONDS;
            if (o->regrow_grow > 1.0f) o->regrow_grow = 1.0f;
        }

        if (!o->used) continue;

        if (in->day != o->regrow_day)
        {
            // День сменился (считаем «не тот день», а не «больше дня»:
            // неделя замыкается, и «сегодня меньше, чем вчера» — норма).
            o->used = false;
            o->regrow_grow = 0.0f;     // выйдет из земли за пару секунд
            TLOG_INFO("выросло заново: %s (день %d)", o->name, in->day);
        }

    }

    update_animations(in, dt);

    // ---- Анимация рамки -----------------------------------------------------
    //
    //  Появление рамки — ПРУЖИНА, а не линейный рост. Пружина (позиция +
    //  скорость, гасимая затуханием) даёт перелёт в 5-8%, и именно он
    //  читается как «раскрылось», а не «дёрнулось».
    //
    //  Вход быстрый (~0.12 с), выход медленнее (~0.25 с): быстрый вход
    //  ощущается отзывчивым, медленный выход — аккуратным.
    {
        static float spring_vel = 0.0f;

        float target = (in->frame_index >= 0) ? 1.0f : 0.0f;

        if (in->frame_index >= 0) in->frame_ghost = in->frame_index;

        // Вход — быстрая пружина с перелётом ~6% (120-180 мс).
        // Выход — почти критическое затухание, без перелёта: ~250 мс.
        const bool  opening = (target > 0.5f);
        const float k = opening ? 260.0f : 250.0f;
        const float c = opening ?  26.0f :  32.0f;

        float acc = (target - in->frame_spring)*k - spring_vel*c;

        spring_vel += acc*dt;
        in->frame_spring += spring_vel*dt;

        if (in->frame_spring < 0.0f) { in->frame_spring = 0.0f; spring_vel = 0.0f; }
        if (in->frame_spring > 1.25f) in->frame_spring = 1.25f;

        if (!opening && in->frame_spring < 0.01f)
        {
            in->frame_spring = 0.0f;
            spring_vel = 0.0f;
        }

        in->frame_appear = in->frame_spring > 1.0f ? 1.0f : in->frame_spring;

        // Каскад. Это «сырые» 0..1; задержки накладываются при отрисовке:
        //   название: ждёт 0.12 с, потом проявляется ~0.16 с
        //   действия: ждут 0.20 с, потом проявляются ~0.20 с
        if (in->frame_index >= 0)
        {
            in->frame_info    += dt/0.28f;
            in->frame_actions += dt/0.40f;

            if (in->frame_info    > 1.0f) in->frame_info    = 1.0f;
            if (in->frame_actions > 1.0f) in->frame_actions = 1.0f;
        }
        else if (in->frame_spring <= 0.0f)
        {
            // Обнуляем только когда рамка уже ушла: на выходе текст гаснет
            // вместе с ней, а не пропадает раньше.
            in->frame_info    = 0.0f;
            in->frame_actions = 0.0f;
        }

        in->frame_morph += dt/0.16f;
        if (in->frame_morph > 1.0f) in->frame_morph = 1.0f;
    }

    // ---- Удержание ---------------------------------------------------------
    //
    //  Зарядка набирается, пока клавиша держится (in->hold_pressed выставляет
    //  main.c), и выдыхается, когда её отпустили. Всё состояние — на объекте,
    //  где зарядка началась: сменил цель — заряд обнулился.
    //
    //  Почему не таймером в main.c: тогда «отпустил», «сменил цель» и
    //  «объект изменился» пришлось бы ловить в трёх местах, и одно из них
    //  забылось бы.
    {
        const TInterObject *foc = tinter_focused(in);
        int target = foc ? in->focused : -1;

        if (in->hold_index >= 0 &&
            (target != in->hold_index || in->frame_timer > 0.0f))
        {
            // Ушли с объекта или действие уже случилось — зарядка в ноль.
            if (in->hold > 0.0f) in->hold_aborts++;
            in->hold = 0.0f;
            in->hold_index = -1;
            in->hold_creaks = 0;
        }
        else if (in->hold_index >= 0 && target < 0)
        {
            // Смотрим в пустоту — держать нечего.
            if (in->hold > 0.0f) in->hold_aborts++;
            in->hold = 0.0f;
            in->hold_index = -1;
            in->hold_creaks = 0;
        }

        if (in->hold_pressed && target >= 0 && in->hold_time > 0.0f)
        {
            if (in->hold_index != target)
            {
                in->hold_index = target;
                in->hold = 0.0f;
                in->hold_creaks = 0;
            }

            in->hold += dt/in->hold_time;

            if (in->hold >= 1.0f)
            {
                in->hold = 1.0f;
                in->hold_full = true;      // main.c выполнит действие и сбросит
            }
        }
        else if (!in->hold_pressed && in->hold_index >= 0)
        {
            in->hold -= dt*TINTER_HOLD_RELEASE;

            if (in->hold <= 0.0f)
            {
                in->hold = 0.0f;
                in->hold_index = -1;
                in->hold_aborts++;
            }
        }
    }

    // ---- Эффект срыва травы ------------------------------------------------
    //  Пока идёт, t_herb.c рисует травинку выдёргиваемой. Здесь только время
    //  и «когда закончилось»: само рисование — не дело взаимодействия.
    if (in->pluck_index >= 0)
    {
        in->pluck_t += dt/TINTER_PLUCK_SECONDS;

        if (in->pluck_t >= 1.0f)
        {
            in->pluck_t = 0.0f;
            in->pluck_index = -1;
        }
    }

    // Микроанимации затухают сами: нажатие — 120 мс, вспышка — 180 мс,
    // дрожь — 60 мс. Ни одно из этих чисел не должно остаться на экране:
    // «застывшая» реакция читается как поломка.
    //  Пружина отклика: жёсткость 900, демпфирование 34. Пара подобрана так,
    //  чтобы перелёт был заметен (пара процентов), но рамка не «звенела»:
    //  при меньшем демпфировании нажатие читается как вибрация телефона.
    {
        const float k = 900.0f;
        const float c = 34.0f;

        float acc = -in->press_scale*k - in->press_vel*c;

        in->press_vel  += acc*dt;
        in->press_scale += in->press_vel*dt;

        if (in->press_scale >  0.06f) { in->press_scale =  0.06f; in->press_vel = 0.0f; }
        if (in->press_scale < -0.06f) { in->press_scale = -0.06f; in->press_vel = 0.0f; }

        //  Отдых: без порога пружина «шепчет» бесконечно и рамка дрожит на
        //  доли пикселя всё время.
        if (fabsf(in->press_scale) < 0.0004f && fabsf(in->press_vel) < 0.004f)
        {
            in->press_scale = 0.0f;
            in->press_vel   = 0.0f;
        }
    }

    if (in->frame_press > 0.0f)
    {
        in->frame_press -= dt/0.12f;
        if (in->frame_press < 0.0f) in->frame_press = 0.0f;
    }

    if (in->frame_flash > 0.0f)
    {
        in->frame_flash -= dt/0.18f;
        if (in->frame_flash < 0.0f) in->frame_flash = 0.0f;
    }

    if (in->frame_shake > 0.0f)
    {
        in->frame_shake -= dt;
        if (in->frame_shake < 0.0f) in->frame_shake = 0.0f;

        //  Фаза тряски крутится, пока она жива. 14 Гц — три «переброса» за
        //  0.05 с: на глаз читается как короткий тычок, а не как вибрация.
        in->shake_phase += dt;
        if (in->shake_phase > 1.0f) in->shake_phase -= 1.0f;
    }
    else
    {
        in->shake_amp = 0.0f;
        in->shake_phase = 0.0f;
    }

    // «в сундуке: монеты ×5» — отдельная всплывающая строка, чтобы игрок
    // успел прочитать добычу, даже если слайдер уже уехал.
    if (in->box_toast_timer > 0.0f)
    {
        in->box_toast_timer -= dt;
        if (in->box_toast_timer <= 0.0f) in->box_toast[0] = '\0';
    }

    // Рамка живёт ещё немного после действия: игрок нажал E, объект уже
    // «сорван», но подпись «сорвал: полынь» должна быть под той же рамкой,
    // а не прыгать в центр экрана.
    if (in->frame_timer > 0.0f)
    {
        in->frame_timer -= dt;
        if (in->frame_timer <= 0.0f)
        {
            in->frame_timer = 0.0f;
            in->frame_index = -1;
            in->frame_message[0] = '\0';
        }
    }

    // Текстовая анимация: сообщение под рамкой печатается по букве,
    // а не появляется целиком. Так глаз успевает заметить, что что-то
    // произошло, — и это ровно тот приём, что в играх 2000-х.
    {
        int msg_len = (int)strlen(in->frame_message);
        if (in->frame_msg_chars < msg_len)
        {
            in->frame_msg_chars += (int)(dt*34.0f);
            if (in->frame_msg_chars > msg_len) in->frame_msg_chars = msg_len;
        }
    }

    if (in->frame_msg_alpha > 0.0f)
    {
        in->frame_msg_alpha -= dt*0.55f;      // гаснет примерно за 2 секунды
        if (in->frame_msg_alpha < 0.0f) in->frame_msg_alpha = 0.0f;
    }

    in->focused = -1;
    in->prompt[0] = '\0';

    // ------------------------------------------------------------------
    //  Как выбираем объект под прицелом
    // ------------------------------------------------------------------
    //  Раньше сравнивали угол до ЦЕНТРА объекта в мире. Это плохо работало:
    //  сундук на полу ниже уровня глаз, и чтобы «взять» его, приходилось
    //  смотреть почти в пол; а с другого ракурса тот же сундук в упор
    //  не ловился вовсе. Отсюда «то срабатывает очень близко, то не
    //  срабатывает».
    //
    //  Теперь честно: проецируем габарит объекта на ЭКРАН и смотрим, попал
    //  ли прицел (центр экрана) в его прямоугольник. Так это и выглядит для
    //  игрока — «рамка там, куда я смотрю». Плюс допуск: 26 px вокруг, чтобы
    //  мелкие предметы не приходилось ловить пикселем.
    // ------------------------------------------------------------------
    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();

    float best_score = 1e9f;
    const float snap_px = 26.0f;

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];

        //  Сорванная грядка НЕ ЛОВИТСЯ прицелом: трава сорвана, смотреть не
        //  на что. Раньше рамка цеплялась за крошечный пенёк (grow = 0.2),
        //  и на пустом месте висела подпись «растёт заново». Выросла —
        //  снова ловится. У остальных объектов (сундук, шкаф) габарит
        //  рисуется всегда, поэтому это правило только для грядки.
        if (o->kind == THING_PLANT && o->used) continue;

        // Дальность — до БЛИЖАЙШЕЙ точки габарита, а не до его центра.
        //
        //  Раньше мерили до центра: у человека центр на 0.85 м, у сундука —
        //  у пола, а глаза на 1.62 м. Разница высот прибавлялась к
        //  расстоянию по теореме Пифагора, и стоящий вплотную человек
        //  оказывался «в 2.3 м», за пределами TINTER_REACH: рамка мигала,
        //  а E не срабатывал. Игрок этого не понимает — он же стоит рядом.
        //
        //  Теперь мерим до ближней грани коробки: тянуться к ней честнее,
        //  чем «внутрь» предмета. Для широкого прилавка это ещё и значит
        //  «дотронулся до края», а не «дошёл до середины».
        Vector3 center = o->position;
        center.y += o->size.y*0.5f;

        float dist = tinter_reach_to_box(o, cam.position);
        if (dist > TINTER_REACH) continue;

        // Нулевая дистанция — это НЕ ошибка: игрок стоит вплотную (или
        // внутри габарита), значит дотянулся. Раньше здесь стоял
        // `continue` от старого кода, где dist шёл в знаменатель; он же
        // противоречил комментарию «внутри коробки — ноль, значит достал».
        // Деление на ноль ниже страхует отдельная проверка olen.

        // Взгляд и направление на объект
        Vector3 view = { cam.target.x - cam.position.x,
                         cam.target.y - cam.position.y,
                         cam.target.z - cam.position.z };
        float vlen = sqrtf(view.x*view.x + view.y*view.y + view.z*view.z);
        if (vlen < 0.0001f) continue;

        Vector3 to_obj = { center.x - cam.position.x,
                           center.y - cam.position.y,
                           center.z - cam.position.z };
        float olen = sqrtf(to_obj.x*to_obj.x + to_obj.y*to_obj.y + to_obj.z*to_obj.z);
        if (olen < 0.0001f) continue;

        float facing = (view.x*to_obj.x + view.y*to_obj.y + view.z*to_obj.z)/(vlen*olen);

        // Объект почти за спиной: краем экрана он «задевает» прицел, но это
        // не то, на что мы смотрим.
        if (facing < TINTER_FOCUS_COS) continue;

        // Восемь углов коробки на экран
        float hx = o->size.x*0.5f, hz = o->size.z*0.5f;

        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        int visible = 0;

        for (int c = 0; c < 8; c++)
        {
            Vector3 corner = {
                o->base.x + ((c & 1) ? hx : -hx),
                o->base.y + ((c & 2) ? o->size.y : 0.0f),
                o->base.z + ((c & 4) ? hz : -hz)
            };

            Vector2 sp = GetWorldToScreen(corner, cam);

            // Точка за камерой даёт мусор — отбрасываем
            if (!isfinite(sp.x) || !isfinite(sp.y)) continue;
            if (sp.x < -5000.0f || sp.x > 5000.0f) continue;
            if (sp.y < -5000.0f || sp.y > 5000.0f) continue;

            if (sp.x < minx) minx = sp.x;
            if (sp.y < miny) miny = sp.y;
            if (sp.x > maxx) maxx = sp.x;
            if (sp.y > maxy) maxy = sp.y;
            visible++;
        }

        // Хотя бы половина углов должна быть перед камерой
        if (visible < 4) continue;

        float rect_cx = (minx + maxx)*0.5f;
        float rect_cy = (miny + maxy)*0.5f;

        float half_w = (maxx - minx)*0.5f + snap_px;
        float half_h = (maxy - miny)*0.5f + snap_px;

        float dx = fabsf(sw*0.5f - rect_cx);
        float dy = fabsf(sh*0.5f - rect_cy);

        // Не попали даже с запасом — не наш объект
        if (dx > half_w || dy > half_h) continue;

        //  ---- СКВОЗЬ СТЕНУ НЕ ЦЕПЛЯЕМСЯ ------------------------------------
        //
        //  Найденная здесь дыра: прицел ловил объект ЧЕРЕЗ стену. Игрок стоял
        //  в коридоре, смотрел в стену, а рамка обводила сундук в соседней
        //  комнате и E его открывал. Это не «мелкий баг»: мир переставал
        //  быть препятствием, а Deus Ex держится именно на том, что стена —
        //  это стена.
        //
        //  Проверяем ДО выбора цели и пропускаем полностью скрытое: висящая
        //  рамка на невидимом предмете хуже, чем её отсутствие. Полностью
        //  перекрытым объект считается, когда видно меньше четверти опорных
        //  точек габарита (см. TINTER_COVER_MIN_VISIBLE).
        //
        //  Считаем только для реального кандидата: луч по карте — не
        //  бесплатный, а кандидатов на экране обычно один-два.
        float score = 0.0f;

        // Чем ближе прицел к центру объекта и чем ближе сам объект — тем лучше
        float norm = (dx/half_w)*(dx/half_w) + (dy/half_h)*(dy/half_h);
        score += norm*10.0f + dist*0.05f;

        float vis = tinter_visible_fraction_level(cam.position, o->base, o->size);

        if (vis >= 0.0f)
        {
            if (vis < TINTER_COVER_MIN_VISIBLE) continue;

            //  Чем хуже видно — тем ниже приоритет при равном прицеливании:
            //  иначе полускрытый предмет у края перебивал бы тот, на который
            //  игрок смотрит прямо.
            score += (1.0f - vis)*2.0f;
        }

        if (score < best_score)
        {
            best_score = score;
            in->focused = i;
        }
    }

    // ---- Укрытие выбранной цели -------------------------------------------
    //  Считаем ещё раз, уже для итоговой цели: при выборе мы только отсеивали
    //  полностью скрытые, а панели нужна точная доля («ПЕРЕКРЫТО» против
    //  «видно»). Повторный расчёт для одного объекта — дешевле, чем хранить
    //  видимость по всем 128 объектам каждый кадр.
    {
        in->visible = 1.0f;
        in->cover   = TINTER_COVER_NONE;
        in->frame_eye = cam.position;

        if (in->focused >= 0)
        {
            const TInterObject *fo = &in->objects[in->focused];

            float vis = tinter_visible_fraction_level(cam.position, fo->base, fo->size);
            if (vis >= 0.0f) in->visible = vis;

            in->cover = tinter_cover_of(in->visible);
        }
    }

    // ---- Каскад панели, «печать» и помеха ---------------------------------
    //
    //  Панель раскрывается СВОИМ ходом, медленнее уголков: если всё
    //  появляется одновременно, глаз не знает, куда смотреть первым.
    //  reveal — скорость печати состояния; flow — бегущая строка. Всё трое
    //  живут в структуре, а не в static: static внутри функции уже подводил
    //  тесты (два мира в одном процессе делили одно состояние).
    {
        float want = (in->focused >= 0) ? 1.0f : 0.0f;

        //  Вход ~0.18 с, выход ~0.22 с. Разница маленькая и намеренная: на
        //  выходе панель не должна «успеть исчезнуть» раньше, чем игрок
        //  дочитает последнюю строку.
        float rate = want/0.18f;
        if (want < 0.5f) rate = -1.0f/0.22f;

        in->panel += rate*dt;
        if (in->panel < 0.0f) in->panel = 0.0f;
        if (in->panel > 1.0f) in->panel = 1.0f;

        if (in->focused >= 0)
        {
            in->reveal += dt/1.4f;                 // строка дочитывается за 1.4 с
            if (in->reveal > 1.0f) in->reveal = 1.0f;
        }
        else
        {
            in->reveal = 0.0f;
        }

        in->flow += dt*0.55f;
        if (in->flow > 1.0f) in->flow -= 1.0f;

        //  Помеха: раз в 2-5 секунд, на 0.08 с. Период меняется, иначе шум
        //  становится метрономом, а метроном перестаёт читаться как сбой.
        in->glitch_next -= dt;

        if (in->glitch_next <= 0.0f)
        {
            in->glitch = 0.08f;
            in->glitch_next = 2.0f + (float)((in->object_count*37 + in->focused*11) % 30)*0.1f;
        }

        if (in->glitch > 0.0f)
        {
            in->glitch -= dt;
            if (in->glitch < 0.0f) in->glitch = 0.0f;
        }
    }

    // Рамка: пока смотрим на что-то — она на этом объекте. Если только что
    // нажали E, а объект из прицела ушёл (сорвали траву — она исчезла),
    // держим рамку на нём ещё пару секунд.
    if (in->focused >= 0)
    {
        if (in->frame_index != in->focused)
        {
            // Новая цель: НЕ гаснем, а переезжаем из старого места.
            // Позиция прошлого кадра уже посчитана и лежит в frame_prev.
            in->frame_from = in->frame_prev;
            in->frame_from_valid = (in->frame_prev.width > 1.0f);
            in->frame_morph = 0.0f;

            // Если переезжать неоткуда (первый раз) — раскрываемся пружиной
            // из точки, как и раньше.
            if (!in->frame_from_valid) in->frame_spring = 0.0f;

            in->frame_sound_lock = 0;

            //  Новый объект — прибор ещё не опознал его: засечка побежит
            //  с начала, уголки защёлкнутся по очереди. Без сброса рамка
            //  «переезжала» уже опознанной, и захват не читался вовсе.
            in->frame_lock = 0.0f;
        }

        in->frame_index = in->focused;
        in->frame_timer = 0.0f;
    }
    else if (in->frame_timer <= 0.0f)
    {
        in->frame_index = -1;
    }

    // ---- Захват цели -------------------------------------------------------
    //
    //  Пока объект в прицеле, прибор «опознаёт» его: засечка обегает контур,
    //  уголки защёлкиваются по одному. Ноль поставлен выше — в момент смены
    //  цели; здесь только время. На уходе не сбрасываем: гаснущая рамка уже
    //  не рисует захват (см. t_frame.c), а следующий объект всё равно
    //  начнёт с нуля.
    if (in->frame_index >= 0)
    {
        in->frame_lock += dt/TINTER_LOCK_SECONDS;
        if (in->frame_lock > 1.0f) in->frame_lock = 1.0f;
    }

    // Текст подсказки
    if (in->focused >= 0)
    {
        const TInterObject *o = &in->objects[in->focused];

        const char *verb = "использовать";
        switch (o->kind)
        {
            case THING_CHEST:   verb = o->used ? "открыть (пусто)" : "открыть сундук"; break;
            case THING_CABINET: verb = o->used ? "обыскать (пусто)" : "обыскать шкаф"; break;
            case THING_PLANT:   verb = o->used ? "ещё растёт" : "сорвать"; break;
            case THING_DOOR:    verb = "открыть дверь"; break;
            case THING_NOTE:    verb = "прочитать"; break;
            case THING_ORE:
                verb = o->mine.vein_spent ? "выработано" : "бить киркой";
                break;
            case THING_NPC:
                // У человека всегда одно действие — «поговорить». Даже у
                // торговца: полки открываются из разговора (шаг
                // «торговать» ставит want_trade), а не отдельной клавишей.
                //
                //  Раньше здесь обещалось «торговать (Q — поговорить)», и
                //  это было враньё в двух местах сразу: Q открывал как раз
                //  разговор, а прилавок — E. Подсказка должна называть то,
                //  что произойдёт.
                (void)o->shop;
                verb = "поговорить";
                break;
            default: break;
        }

        //  Если действие требует удержания — так и пишем. «[E] сорвать» и
        //  «[E] держать — сорвать» — разные обещания, и второе не даёт
        //  игроку щёлкнуть и удивиться, почему ничего не вышло.
        if (tinter_hold_time(o->kind, o->used) > 0.0f)
            snprintf(in->prompt, sizeof(in->prompt), "[E] держать — %s", verb);
        else
            snprintf(in->prompt, sizeof(in->prompt), "[E] %s", verb);
    }
}
