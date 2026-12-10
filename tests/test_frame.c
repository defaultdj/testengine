// =============================================================================
//  tests/test_frame.c — рамка фокуса и смерть, блокирующая мир
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

void test_death_locks_world(void)
{
    fprintf(stderr, "\n[смерть: ввод заблокирован]\n");

    // 1. Смерть закрывает всё открытое — НАСТОЯЩИМ кодом движка
    //    (tdeath_close_windows), а не его перепечаткой в тесте. Раньше
    //    здесь стояло `if (inv.open) tinv_close(&inv);` — те же строки,
    //    что в main.c, и удаление их из игры тест не замечал.
    {
        TInteract *in = malloc(sizeof(TInteract));
        TDialogState *dlg = malloc(sizeof(TDialogState));
        TTrade *tr = malloc(sizeof(TTrade));
        THealth h;

        tinter_init(in);
        tdialog_init(dlg);
        ttrade_init(tr, "Прилавок");
        thealth_init(&h, 100.0f);

        // Открываем всё, что может быть открыто у живого игрока.
        tinv_init(&in->bag);
        tinv_open(&in->bag);
        tr->open = true;
        in->focused = 0;
        snprintf(in->prompt, sizeof(in->prompt), "[E] поговорить");

        CHECK(in->bag.open);
        CHECK(tr->open);

        // Смерть. Порядок как в кадре: сначала hp, потом реакция.
        thealth_damage(&h, 999.0f, 0);
        CHECK(h.hp <= 0.0f);

        tdeath_close_windows(&in->bag, dlg, tr, in);

        CHECK(!in->bag.open);
        CHECK(!dlg->open);
        CHECK(!tr->open);
        CHECK(in->focused == -1);          // прицел сброшен
        CHECK(in->prompt[0] == '\0');       // и подсказка тоже

        tinv_close(&in->bag);
        free(in);
        free(dlg);
        free(tr);
    }

    // 2. Мёртвый не «оживает»: при нулевом здоровье регенерация не включается,
    //    сколько бы времени ни прошло.
    {
        THealth h;
        thealth_init(&h, 100.0f);
        thealth_damage(&h, 300.0f, 0);       // насмерть, без ран
        CHECK(h.hp <= 0.0f);

        for (int i = 0; i < 600; i++) thealth_update(&h, 0.1f);   // минута

        CHECK(h.hp <= 0.0f);                 // так и остался мёртвым
    }

    // 3. Игровое время переживает сохранение и загрузку: иначе после каждого
    //    запуска «среда» (привоз у торговца) отодвигается на 16 минут.
    {
        const char *path = "build/tests/time_roundtrip.json";

        TSaveData out = { 0 };
        out.position = (Vector3){ 1.0f, 2.0f, 3.0f };
        out.yaw      = 0.5f;
        out.pitch    = -0.1f;
        out.play_time_sec = 1234;
        snprintf(out.level_name, sizeof(out.level_name), "level1");

        CHECK(tsave_write(path, &out));

        TSaveData in = { 0 };
        CHECK(tsave_read(path, &in));
        CHECK(in.play_time_sec == 1234);
        CHECK(!in.dead);                     // живой сейв остался живым

        // Сейв, сделанный мёртвым, помечается и читается обратно как
        // мёртвый — иначе игра загружала бы «живого» на месте смерти.
        out.dead = true;
        CHECK(tsave_write(path, &out));

        TSaveData in2 = { 0 };
        CHECK(tsave_read(path, &in2));
        CHECK(in2.dead);

        // И старый файл без поля «dead» считается живым, а не мёртвым.
        {
            FILE *old = fopen(path, "wb");
            CHECK(old != NULL);
            if (old)
            {
                fputs("{\n  \"level\": \"level1\",\n"
                      "  \"position\": { \"x\": 4.0, \"y\": 0.0, \"z\": 5.0 },\n"
                      "  \"yaw\": 0.0,\n  \"pitch\": 0.0,\n"
                      "  \"play_time_sec\": 60\n}\n", old);
                fclose(old);
            }

            TSaveData in3 = { 0 };
            CHECK(tsave_read(path, &in3));
            CHECK(!in3.dead);
            CHECK(in3.play_time_sec == 60);
        }

        // ---- Пометка «умер» на живом сейве --------------------------------
        //  Единственное место, где игра ставит dead = true, — момент смерти
        //  (tsave_mark_dead). Позиция и время при этом НЕ меняются: это
        //  последний прижизненный снимок.
        {
            TSaveData alive = { 0 };
            alive.position = (Vector3){ 7.0f, 0.5f, -3.0f };
            alive.play_time_sec = 900;
            snprintf(alive.level_name, sizeof(alive.level_name), "level1");
            CHECK(tsave_write(path, &alive));

            CHECK(tsave_mark_dead(path));

            TSaveData after = { 0 };
            CHECK(tsave_read(path, &after));
            CHECK(after.dead);                       // теперь не загрузится
            CHECK(fabsf(after.position.x - 7.0f) < 0.001f);   // позиция цела
            CHECK(after.play_time_sec == 900);

            // Повторная пометка — не ошибка и ничего не портит.
            CHECK(tsave_mark_dead(path));
            CHECK(tsave_read(path, &after) && after.dead);

            remove(path);
        }

        // Живого сейва нет — помечать нечего, и НОВЫЙ файл не создаётся
        // (иначе смерть рождала бы сохранение с нулевой позицией).
        {
            const char *missing = "build/tests/нет-такого-сейва.json";
            remove(missing);
            CHECK(!tsave_mark_dead(missing));
            CHECK(!FileExists(missing));
            CHECK(!tsave_mark_dead(NULL));
            CHECK(!tsave_mark_dead(""));
        }
        CHECK_NEAR(in.position.x, 1.0f, 1e-4f);
        CHECK_NEAR(in.position.z, 3.0f, 1e-4f);

        // И день недели из этого времени считает ФУНКЦИЯ ДВИЖКА, а не
        // тест своей копией формулы (раньше было именно так, и пересчёт
        // в main.c можно было сломать, оставив тест зелёным).
        CHECK(engine_weekday_for((float)in.play_time_sec) == 3);   // 1234 с

        // Границы: 0 — понедельник, ровно сутки — вторник, конец недели.
        CHECK(engine_weekday_for(0.0f)     == 1);
        CHECK(engine_weekday_for(479.9f)   == 1);
        CHECK(engine_weekday_for(480.0f)   == 2);
        CHECK(engine_weekday_for(480.0f*6) == 7);      // воскресенье
        CHECK(engine_weekday_for(480.0f*7) == 1);      // снова понедельник
        CHECK(engine_weekday_for(-5.0f)    == 1);      // мусор не ломает

        // ---- Смена суток --------------------------------------------------
        //  Время внутри дня: 0 — утро, 1 — конец дня. Считается из того же
        //  play_time, что и день недели, — второй формулы нет.
        CHECK_NEAR(engine_day_fraction(0.0f), 0.0f, 1e-4f);
        CHECK_NEAR(engine_day_fraction(240.0f), 0.5f, 1e-4f);   // полдень
        CHECK_NEAR(engine_day_fraction(480.0f), 0.0f, 1e-4f);   // новый день
        CHECK_NEAR(engine_day_fraction(600.0f), 120.0f/480.0f, 1e-4f);
        CHECK(engine_day_fraction(-5.0f) >= 0.0f);              // мусор не ломает

        //  Свет по времени суток: днём светлее, чем на закате. Если кривую
        //  перепутать местами, вечер станет ярче утра — и это будет видно
        //  только глазами, то есть никогда в тестах.
        float morning = engine_day_light(0.05f);
        float noon    = engine_day_light(0.45f);
        float evening = engine_day_light(0.85f);
        float endday  = engine_day_light(1.0f);

        fprintf(stderr, "  свет: утро %.2f, полдень %.2f, вечер %.2f, конец %.2f\n",
                (double)morning, (double)noon, (double)evening, (double)endday);

        CHECK(noon > morning);          // днём ярче, чем утром
        CHECK(evening < morning);       // к вечеру темнее утра
        CHECK(endday < evening);        // к концу дня — темнее всего
        CHECK(endday > 0.15f);          // но не чёрный экран: играть можно
        CHECK(noon < 1.2f);             // и не пересвет

        //  Кривая непрерывна: соседние точки не скачут. Разрыв дал бы
        //  «мигание» ровно в полночь, и заметить его можно было бы только
        //  случайно.
        float prev = engine_day_light(0.0f);
        int jumps = 0;

        for (int i = 1; i <= 200; i++)
        {
            float v = engine_day_light((float)i/200.0f);
            if (fabsf(v - prev) > 0.02f) jumps++;
            prev = v;
        }

        CHECK(jumps == 0);

        remove(path);
    }
}

// --- Рамка: диегетическая панель и укрытие ------------------------------------
//
//  Что здесь проверяется и почему именно так:
//
//   * укрытие — по КАРТЕ, а не «на глаз»: луч идёт по сетке TLevel, поэтому
//     ответ можно посчитать точно и повторить;
//   * строки панели — числами: «пусто», «перекрыто», «1.2 м» проверяются
//     сравнением строк, а не пикселями (GPU в песочнице нет);
//   * место панели — прямоугольником: она не должна наезжать на рамку и
//     уезжать за экран.
//
//  Всё это вынесено из отрисовки намеренно. Внутри tinter_draw_focus_frame
//  половину этих решений проверить НЕЛЬЗЯ, и именно так уже проскочили две
//  ошибки (рамка не уходила при frame_index < 0, причина отказа перестала
//  печататься).
void test_frame_panel(void)
{
    fprintf(stderr, "\n[рамка: панель и укрытие]\n");

    // ---- Карта: коридор, стена и комната за ней -----------------------------
    //  '#' — стена, '.' — пол. Игрок в левом коридоре, сундук — в правой
    //  комнате, между ними стена в колонке 3.
    const char *map =
        "#######\n"
        "#..#..#\n"
        "#..#..#\n"
        "#..#..#\n"
        "#######\n";

    TLevel lvl;
    char err[256];
    CHECK(tlevel_parse(&lvl, map, -1, -1, err, sizeof(err)));

    // ---- Луч: стена между точками отсекает --------------------------------
    {
        // Середина левой комнаты (клетка 1,1) и правой (5,1).
        Vector3 a = tlevel_cell_to_world(1, 1);
        Vector3 b = tlevel_cell_to_world(5, 1);

        CHECK(tinter_los_blocked(a, b, &lvl));
        CHECK(!tinter_los_blocked(a, tlevel_cell_to_world(2, 1), &lvl));

        // Без карты проверять нечего — «не отсекает». Иначе игра без уровня
        // теряла бы ВСЁ взаимодействие, а не только скрытое.
        CHECK(!tinter_los_blocked(a, b, NULL));
    }

    // ---- Видимость габарита: за стеной ноль, рядом единица ----------------
    {
        Vector3 eye   = tlevel_cell_to_world(1, 1);
        Vector3 size  = { 0.8f, 0.6f, 0.8f };

        Vector3 near_base = tlevel_cell_to_world(2, 1);   // та же комната
        near_base.y = 0.0f;

        Vector3 far_base = tlevel_cell_to_world(5, 1);    // за стеной
        far_base.y = 0.0f;

        float vis_near = tinter_visible_fraction(eye, near_base, size, &lvl);
        float vis_far  = tinter_visible_fraction(eye, far_base, size, &lvl);

        fprintf(stderr, "  видимость: рядом %.2f, за стеной %.2f\n",
                (double)vis_near, (double)vis_far);

        CHECK(vis_near > 0.99f);
        CHECK(vis_far  < 0.01f);

        CHECK(tinter_cover_of(vis_near) == TINTER_COVER_NONE);
        CHECK(tinter_cover_of(vis_far)  == TINTER_COVER_HIDDEN);

        // Порог — по доле видимого, а не «пробило/не пробило»: угол стены,
        // отгрызший часть габарита, обязан дать ПЕРЕКРЫТО.
        CHECK(tinter_cover_of(0.5f) == TINTER_COVER_PARTIAL);
        CHECK(tinter_cover_of(TINTER_COVER_MIN_VISIBLE*0.5f) == TINTER_COVER_HIDDEN);
    }

    // ---- Сквозь стену прицел НЕ цепляет -----------------------------------
    {
        tinter_set_level(&lvl);

        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        // Игрок в левой комнате (клетка 1,1), смотрит вправо (+x).
        Vector3 eye = tlevel_cell_to_world(1, 1);
        Vector3 chest_pos = tlevel_cell_to_world(5, 1);   // за стеной

        tinter_add(in, THING_CHEST, chest_pos, "монеты", 3);

        //  Смотрим ПРЯМО В СУНДУК (он на полу, поэтому вниз): иначе прицел
        //  в него не попадает вовсе, и тест «не поймал» проходил бы вообще
        //  без проверки укрытия — то есть был бы пустым.
        Camera3D cam = { 0 };
        cam.position = (Vector3){ eye.x, 1.2f, eye.z };
        cam.up       = (Vector3){ 0, 1, 0 };
        cam.fovy     = 60.0f;

        const TInterObject *co = &in->objects[0];
        cam.target = (Vector3){ co->position.x, co->position.y + co->size.y*0.5f,
                                co->position.z };

        for (int i = 0; i < 5; i++) tinter_update(in, cam, 0.016f);

        //  Прицел наведён точно, расстояние ближе вытянутой руки — и всё
        //  равно НЕ цепляет: между нами стена. До правки здесь стоял 0.
        CHECK(in->focused == -1);
        CHECK(in->frame_index == -1);

        // Тот же сундук, но переставленный в СВОЮ комнату — ловится.
        in->objects[0].position = tlevel_cell_to_world(2, 1);
        in->objects[0].base     = tlevel_cell_to_world(2, 1);
        in->objects[0].base.y   = 0.0f;

        co = &in->objects[0];
        cam.target = (Vector3){ co->position.x, co->position.y + co->size.y*0.5f,
                                co->position.z };

        for (int i = 0; i < 5; i++) tinter_update(in, cam, 0.016f);

        CHECK(in->focused == 0);
        CHECK(in->cover == TINTER_COVER_NONE);

        tinter_set_level(NULL);                   // не протекаем в другие тесты
    }

    // ---- Цель ВПЛОТНУЮ к стене: не ловится и не обводится ------------------
    //
    //  Тот же случай, но строже. Сундук стоит у стены, игрок — по другую
    //  сторону, в полуметре. Раньше объект проходил по дальности (TINTER_REACH
    //  меряется до БЛИЖАЙШЕЙ грани габарита!) и по прицелу, и рамка обводила
    //  то, чего не видно, а E открывал сундук сквозь камень.
    //
    //  Этот тест падает, если убрать фильтр видимости: рядом стоящий объект
    //  проходит и дальность, и габарит на экране. Проверено инверсией.
    {
        const char *map3 =
            "#######\n"
            "#..#..#\n"
            "#######\n";
        TLevel lvl3;
        CHECK(tlevel_parse(&lvl3, map3, -1, -1, err, sizeof(err)));

        tinter_set_level(&lvl3);

        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        // Стена — колонка 3. По левую сторону (2,1), справа (4,1).
        Vector3 wall = tlevel_cell_to_world(3, 1);
        Vector3 eye  = tlevel_cell_to_world(2, 1);
        eye.y = 1.2f;

        //  Сундук за стеной, но вплотную к ней: ближняя грань габарита —
        //  на расстоянии меньше метра от игрока.
        int idx = tinter_add(in, THING_CHEST, wall, "монеты", 1);
        CHECK(idx == 0);

        Camera3D cam = { 0 };
        cam.position = (Vector3){ eye.x, wall.y + 1.2f, eye.z };
        cam.up       = (Vector3){ 0, 1, 0 };
        cam.fovy     = 60.0f;

        const TInterObject *co = &in->objects[0];
        cam.target = (Vector3){ co->position.x, co->position.y + co->size.y*0.5f,
                                co->position.z };

        float reach = tinter_reach_to_box(co, cam.position);
        fprintf(stderr, "  до ближней грани: %.2f м (рука %.2f)\n",
                (double)reach, (double)TINTER_REACH);
        CHECK(reach < TINTER_REACH);          // ДОСТАЁТ — и всё равно нельзя

        for (int i = 0; i < 5; i++) tinter_update(in, cam, 0.016f);

        //  Укрытие для этой цели: считается ПО КАРТЕ, наружу, без GL.
        CHECK(tinter_cover_at(in, 0, cam) == TINTER_COVER_HIDDEN);

        //  И поэтому прицел её не берёт. Это то самое место: без фильтра
        //  здесь 0, и игрок жмёт E сквозь стену.
        CHECK(in->focused == -1);

        tinter_set_level(NULL);
    }

    // ---- Невидимая цель, когда рамка уже гаснет ----------------------------
    //  frame_index = -1, рисуется frame_ghost. Укрытие этой цели обязано
    //  считаться заново: за 0.2 с выхода игрок успевает шагнуть за угол,
    //  и рамка должна стать отметкой, а не обводить ставшую невидимой вещь.
    {
        const char *map4 =
            "#######\n"
            "#..#..#\n"
            "#######\n";
        TLevel lvl4;
        CHECK(tlevel_parse(&lvl4, map4, -1, -1, err, sizeof(err)));

        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        tinter_set_level(&lvl4);

        Vector3 floor_cell = tlevel_cell_to_world(2, 1);
        tinter_add(in, THING_CABINET, floor_cell, "хлеб", 1);

        Camera3D cam = test_aim_camera(0, 0);
        cam.position = (Vector3){ floor_cell.x, 1.2f, floor_cell.z };
        cam.target   = (Vector3){ floor_cell.x, floor_cell.y + 0.4f, floor_cell.z + 0.1f };

        for (int i = 0; i < 20; i++) tinter_update(in, cam, 0.016f);
        CHECK(in->cover == TINTER_COVER_NONE);

        //  Отвернулись — рамка гаснет. Цели в прицеле уже нет, но укрытие
        //  ГАСНУЩЕЙ цели считается по её индексу, а не по in->cover.
        Camera3D away = cam;
        away.target = (Vector3){ floor_cell.x, 1.2f, floor_cell.z - 10.0f };
        tinter_update(in, away, 0.016f);

        CHECK(in->frame_index == -1);
        CHECK(tinter_frame_target_index(in) == 0);       // рамка ещё уходит

        //  Ставим игрока по другую сторону стены: та же цель теперь скрыта.
        Vector3 behind_wall = tlevel_cell_to_world(4, 1);
        Camera3D blocked = cam;
        blocked.position = (Vector3){ behind_wall.x, 1.2f, behind_wall.z };
        blocked.target   = (Vector3){ floor_cell.x, 1.2f, floor_cell.z };

        CHECK(tinter_cover_at(in, tinter_frame_target_index(in), blocked)
              == TINTER_COVER_HIDDEN);

        tinter_set_level(NULL);
    }

    // ---- ГЛАВНАЯ РЕГРЕССИЯ: карта из TrenchBroom и пустая сетка -----------
    //
    //  Тут был мой настоящий провал, который нашёл игрок, а не тест:
    //  «рамка срабатывает только вплотную». Причина НЕ в пороге:
    //
    //    в игре уровень грузится из level1.map, и СЕТКА КЛЕТОК при этом
    //    не заполняется вовсе. TLevel в TEngine — обычное поле структуры,
    //    то есть нули: width = 0, а клетка 0 в TCellType — это TCELL_WALL.
    //    Значит tlevel_cell на ЛЮБУЮ точку отвечает WALL, и мой луч считал
    //    стеной всё вокруг. Рамка выживала только там, где все пробы
    //    попадали внутрь самого габарита и проверка длины её выключала —
    //    то есть в упор.
    //
    //  Проверено на реальной карте игры: видимость 0.00 на 30 см.
    //  Этот тест падает, если убрать ветку брашей (tinter_set_world).
    {
        TQMap qm;
        char qerr[256];
        CHECK(tqmap_load(&qm, "assets/levels/level1.map", qerr, sizeof(qerr)));

        TWorld w;
        TTextureBank tb;
        TRenderState rs;

        memset(&w, 0, sizeof(w));
        memset(&tb, 0, sizeof(tb));
        memset(&rs, 0, sizeof(rs));

        Vector3 sp = { 0 };
        float sy = 0.0f;

        CHECK(tworld_build_from_map(&w, &qm, &tb, &rs, "assets", false, &sp, &sy));
        CHECK(w.solid_count > 0);
        fprintf(stderr, "  карта игры: брашей %d, пол %.1f x %.1f м\n",
                w.solid_count, (double)(w.bounds.max.x - w.bounds.min.x),
                (double)(w.bounds.max.z - w.bounds.min.z));

        // --- пустая сетка, как в игре
        TLevel empty;
        memset(&empty, 0, sizeof(empty));
        CHECK(empty.width == 0);
        CHECK(tlevel_cell(&empty, 5, 5) == TCELL_WALL);   // вот та самая мина

        tinter_set_level(&empty);
        tinter_set_world(&w);

        // --- отрезок: свободное место видно, стена отсекает
        {
            // Ищем проходимую точку внутри уровня.
            Vector3 eye = { 0, 1.62f, 0 };
            bool found = false;

            for (float x = 1.0f; x < w.bounds.max.x && !found; x += 1.5f)
                for (float z = 1.0f; z < w.bounds.max.z && !found; z += 1.5f)
                {
                    Vector3 p = { x, 0.1f, z };
                    if (tworld_point_free(&w, p, 0.28f)) { eye.x = x; eye.z = z; found = true; }
                }

            CHECK(found);

            Vector3 size = { 0.8f, 0.6f, 0.8f };

            //  Сундук в 1.2 м в комнате: видно.
            //
            //  Сначала убеждаемся, что точка СВОБОДНА (это пол, а не браш):
            //  иначе «видимость 1.00» означала бы, что луч прошёл сквозь
            //  стену, а не что цель перед нами.
            Vector3 near_base = { eye.x, 0.0f, eye.z + 1.2f };
            CHECK(tworld_point_free(&w, (Vector3){ near_base.x, 0.1f, near_base.z }, 0.05f));

            float vis = tinter_visible_fraction(eye, near_base, size, &empty);
            fprintf(stderr, "  видимость в 1.2 м на карте игры: %.2f\n", (double)vis);
            CHECK(vis > 0.99f);

            //  И это НЕ «всё видно»: луч в НАСТОЯЩУЮ стену обязан упираться.
            //  Берём центр первого браша — он по определению стена.
            //  (Первая версия этой проверки стреляла «наружу уровня» и падала:
            //  там пустота, а не стена — за границей карты брашей нет.)
            Vector3 wall_center = {
                (w.solids[0].box.min.x + w.solids[0].box.max.x)*0.5f,
                (w.solids[0].box.min.y + w.solids[0].box.max.y)*0.5f,
                (w.solids[0].box.min.z + w.solids[0].box.max.z)*0.5f,
            };

            CHECK(tworld_segment_blocked(&w, eye, wall_center));

            //  И сам центр браша — внутри тела, а не «свободно».
            CHECK(!tworld_point_free(&w, wall_center, 0.0f));
        }

        tinter_set_world(NULL);
        tinter_set_level(NULL);

        // Мир и карту держали статикой (tinter_set_world(&w) выше) — до этой
        // строки они живы. Освобождаем ДО обнуления указателя в tinter,
        // иначе там останется адрес уже освобождённой памяти, и следующая
        // же проверка «мир не задан» читала бы мусор.
        //
        // Без этих двух строк LeakSanitizer сообщал 18 блоков (~1.1 МБ) из
        // tqmap_parse и tworld_build_from_map: make check-asan был красным,
        // а «0 провалов» в тестах — зелёным. Утечка была в ТЕСТЕ.
        tworld_shutdown(&w);
        tqmap_free(&qm);
    }

    // ---- Строки панели: состояние, а не обещание ---------------------------
    {
        tinter_set_level(NULL);

        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        int chest = tinter_add(in, THING_CHEST, (Vector3){ 0, 0, 1.5f }, "монеты", 2);
        int plant = tinter_add(in, THING_PLANT, (Vector3){ 1, 0, 1.5f }, "полынь", 1);
        int npc   = tinter_add(in, THING_NPC,   (Vector3){ -1, 0, 1.5f }, "травница", 0);

        CHECK(chest >= 0 && plant >= 0 && npc >= 0);

        char  rows[TINTER_PANEL_MAX][TINTER_PANEL_TEXT];
        Color cols[TINTER_PANEL_MAX];

        // --- целый сундук
        int n = tinter_panel_lines(in, &in->objects[chest], TINTER_COVER_NONE,
                                   rows, cols, TINTER_PANEL_MAX);
        CHECK(n >= 3);
        CHECK(strlen(rows[0]) > 0);                           // название
        CHECK(strstr(rows[1], "сундук") != NULL);             // вид
        CHECK(strstr(rows[1], "м") != NULL);                  // дистанция
        CHECK(strcmp(rows[2], "ЗАКРЫТО") == 0);               // состояние

        // --- открытый сундук: состояние меняется, название — нет
        in->objects[chest].used = true;
        n = tinter_panel_lines(in, &in->objects[chest], TINTER_COVER_NONE,
                               rows, cols, TINTER_PANEL_MAX);
        CHECK(n >= 3);
        CHECK(strcmp(rows[2], "ПУСТО") == 0);

        //  Разница с прошлой сессией: раньше «пусто» было видно только ПОСЛЕ
        //  нажатия E. Теперь прибор говорит это заранее — и слово совпадает
        //  с тем, что напишет рамка в строке действия после отказа.
        {
            char st[48], act[96];
            tinter_status_text(&in->objects[chest], TINTER_COVER_NONE, st, sizeof(st));
            tinter_frame_action_text(&in->objects[chest], act, sizeof(act));
            CHECK(strcmp(st, "ПУСТО") == 0);
            CHECK(strcmp(act, "пусто") == 0);
        }

        // --- трава, которая ещё выходит из земли: процент, а не «нельзя»
        in->objects[plant].regrow_grow = 0.6f;
        n = tinter_panel_lines(in, &in->objects[plant], TINTER_COVER_NONE,
                               rows, cols, TINTER_PANEL_MAX);
        CHECK(n >= 3);
        CHECK(strcmp(rows[2], "РАСТЁТ 60%") == 0);

        // --- перекрытая цель: прибор не пересказывает содержимое
        n = tinter_panel_lines(in, &in->objects[chest], TINTER_COVER_PARTIAL,
                               rows, cols, TINTER_PANEL_MAX);
        CHECK(strcmp(rows[2], "ПЕРЕКРЫТО") == 0);
        CHECK(strstr(rows[2], "ПУСТО") == NULL);

        n = tinter_panel_lines(in, &in->objects[chest], TINTER_COVER_HIDDEN,
                               rows, cols, TINTER_PANEL_MAX);
        CHECK(strcmp(rows[2], "НЕТ СИГНАЛА") == 0);

        // --- человек: отношение и реплика — отдельные строки, но только
        //     если их кто-то задал (main.c). Пустая строка на панели — дырка.
        n = tinter_panel_lines(in, &in->objects[npc], TINTER_COVER_NONE,
                               rows, cols, TINTER_PANEL_MAX);
        int base_rows = n;

        //  Человеку в tinter_add НЕ задаётся разговор: dialog пуст, и панель
        //  честно пишет «МОЛЧИТ» — с ним нельзя заговорить. Это то поведение,
        //  которого мы и хотим: строка состояния не обещает разговора.
        CHECK(strcmp(rows[2], "МОЛЧИТ") == 0);

        tinter_set_npc_mood(in, tinter_mood_word(0.0f));
        n = tinter_panel_lines(in, &in->objects[npc], TINTER_COVER_NONE,
                               rows, cols, TINTER_PANEL_MAX);
        CHECK(n == base_rows + 1);
        CHECK(strcmp(rows[base_rows], "НАСТОРОЖЕН") == 0);

        tinter_set_npc_line(in, "травы нынче мало");
        n = tinter_panel_lines(in, &in->objects[npc], TINTER_COVER_NONE,
                               rows, cols, TINTER_PANEL_MAX);
        CHECK(n == base_rows + 2);

        //  Порогов пять, и они не должны схлопнуться: иначе «ВРАГ» и «СВОЙ»
        //  окажутся одним словом, и отношение перестанет читаться.
        CHECK(!tstr_ieq(tinter_mood_word(80.0f),  tinter_mood_word(-80.0f)));
        CHECK(!tstr_ieq(tinter_mood_word(30.0f),  tinter_mood_word(0.0f)));
        CHECK(tstr_ieq(tinter_mood_word(0.0f), tinter_mood_word(0.0f)));
    }

    // ---- Дистанция: формат, а не «1.23456» ---------------------------------
    {
        char buf[24];
        tinter_distance_text(0.84f, buf, sizeof(buf));
        CHECK(strcmp(buf, "0.8 м") == 0);

        tinter_distance_text(12.4f, buf, sizeof(buf));
        CHECK(strcmp(buf, "12 м") == 0);

        // Отрицательное не бывает, но если придёт — не «-1.0 м»
        tinter_distance_text(-3.0f, buf, sizeof(buf));
        CHECK(buf[0] == '0');
    }

    // ---- Место панели: рядом с рамкой и внутри экрана ----------------------
    {
        Rectangle frame = { 500.0f, 300.0f, 120.0f, 90.0f };
        TTargetPanel p;

        thud_panel_rect(frame, 4, 16.0f, 130.0f, &p);

        // Справа от рамки: панель не наезжает на контур.
        CHECK(p.side_right);
        CHECK(p.box.x >= frame.x + frame.width);

        // И не уезжает за экран.
        CHECK(p.box.x + p.box.width <= (float)GetScreenWidth() - 9.0f);
        CHECK(p.box.y >= 9.0f);
        CHECK(p.box.y + p.box.height <= (float)GetScreenHeight() - 9.0f);

        // Выноска примыкает к той стороне панели, что смотрит на рамку.
        CHECK(p.anchor_x == p.box.x);

        // --- рамка у самого ПРАВОГО края: панель обязана уйти влево
        Rectangle at_right = { (float)GetScreenWidth() - 130.0f, 300.0f, 120.0f, 90.0f };
        thud_panel_rect(at_right, 4, 16.0f, 130.0f, &p);

        CHECK(!p.side_right);
        CHECK(p.box.x + p.box.width <= at_right.x);
        CHECK(p.box.x >= 9.0f);

        // --- рамка на весь экран (стоим вплотную): всё равно внутри
        Rectangle huge = { 0.0f, 0.0f, (float)GetScreenWidth(), (float)GetScreenHeight() };
        thud_panel_rect(huge, 3, 16.0f, 130.0f, &p);
        CHECK(p.box.x >= 9.0f);
        CHECK(p.box.y >= 9.0f);
        CHECK(p.box.width <= (float)GetScreenWidth()*0.42f + 1.0f);

        // --- высота зависит от числа строк, иначе строки наедут друг на друга
        TTargetPanel p2;
        thud_panel_rect(frame, 1, 16.0f, 130.0f, &p2);
        CHECK(p.box.height > p2.box.height + 30.0f);
    }

    // ---- Человек: панель обещает ровно то, что разговор выполнит -----------
    //
    //  Строка «что он говорит» на панели не должна быть украшением. Берём
    //  её ИЗ ФАЙЛА ДИАЛОГОВ (tdialog_greeting) — ту самую фразу, которую
    //  человек произнесёт по E. Если шага нет, строка пустая: панель
    //  молчит, а не врёт.
    {
        TDialogBank bank;
        char err2[256];

        CHECK(tdialog_load(&bank, "assets/dialogs/npc.txt", err2, sizeof(err2)));

        char greet[64];
        memset(greet, 0, sizeof(greet));

        //  Настоящая первая фраза травницы — из файла, не из кода.
        CHECK(tdialog_greeting(&bank, "травница", "начать", greet, sizeof(greet)));
        CHECK(strlen(greet) > 0);

        fprintf(stderr, "  травница говорит: «%s»\n", greet);

        //  Несуществующий шаг — NULL, а не пустая «реплика».
        //
        //  СВОЙ буфер, а не greet: эта функция при отказе ОБНУЛЯЕТ буфер,
        //  поэтому проверки на отказ, сделанные в greet, стёрли бы уже
        //  прочитанную фразу (на этом я и попался — реплика оказывалась
        //  пустой, панель честно её не показывала, а падал тест).
        {
            char miss[64];
            CHECK(tdialog_greeting(&bank, "травница", "шага-нет", miss, sizeof(miss)) == NULL);
            CHECK(tdialog_greeting(&bank, "никого", "начать", miss, sizeof(miss)) == NULL);
        }

        //  Обрезка — по ГРАНИЦЕ буквы. Проверяем НЕ «последний байт не
        //  continuation»: у валидной кириллицы он как раз continuation
        //  (Т = D0 A2). Настоящий признак обрыва — буква, у которой есть
        //  стартовый байт, но нет всех продолжений.
        {
            char tiny[9];
            const char *r = tdialog_greeting(&bank, "травница", "начать", tiny, sizeof(tiny));

            CHECK(r != NULL);
            CHECK(strlen(tiny) < 9);

            // Обходим строку как UTF-8 и падаем на неполной последовательности.
            int len = (int)strlen(tiny);
            bool whole = true;

            for (int i = 0; i < len; )
            {
                unsigned char c = (unsigned char)tiny[i];
                int need = 0;

                if      ((c & 0x80) == 0x00) need = 0;
                else if ((c & 0xE0) == 0xC0) need = 1;
                else if ((c & 0xF0) == 0xE0) need = 2;
                else                         { whole = false; break; }

                if (i + need >= len) { whole = false; break; }   // буква обрезана

                for (int k = 1; k <= need; k++)
                    if (((unsigned char)tiny[i + k] & 0xC0) != 0x80) whole = false;

                i += need + 1;
            }

            CHECK(whole);
        }

        //  Копия: следующие вызовы tdialog_greeting пишут в тот же буфер
        //  (и обнуляют его, когда шага нет) — первая фраза до них не дожила бы.
        //
        //  memcpy, а не snprintf(first, sizeof(first), "%s", greet): это тот
        //  же буфер, и перекрытие аргументов — неопределённое поведение.
        //  Компилятор ловит это как -Wrestrict, а поведение было именно
        //  тем: копия оказывалась пустой, и панель честно не показывала
        //  реплику — то есть тест «падал» из-за своей же ошибки.
        char first_greet[64];
        memset(first_greet, 0, sizeof(first_greet));
        memcpy(first_greet, greet, strlen(greet) < sizeof(first_greet) - 1
                                     ? strlen(greet) : sizeof(first_greet) - 1);



        // ---- И на панели эта строка появляется отдельной строкой
        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        int npc = tinter_add(in, THING_NPC, (Vector3){ 0, 0, 1.5f }, "травница", 0);
        CHECK(npc >= 0);

        //  Человеку в tinter_add разговор не задаётся — ставим его сами:
        //  без dialog панель справедливо пишет «МОЛЧИТ» и реплики не ждёт
        //  (это проверено блоком выше, где dialog как раз пуст).
        snprintf(in->objects[npc].dialog, sizeof(in->objects[npc].dialog), "травница");
        tinter_set_npc_mood(in, tinter_mood_word(-40.0f));
        tinter_set_npc_line(in, first_greet);

        char  rows[TINTER_PANEL_MAX][TINTER_PANEL_TEXT];
        Color cols[TINTER_PANEL_MAX];

        int n = tinter_panel_lines(in, &in->objects[npc], TINTER_COVER_NONE,
                                   rows, cols, TINTER_PANEL_MAX);

        //  название · вид и дистанция · состояние · отношение · реплика
        CHECK(n == 5);
        CHECK(strcmp(rows[3], "НЕДОВЕРЧИВ") == 0);
        //  Панель режет реплику до 40 БАЙТ, поэтому сверяем НАЧАЛО фразы:
        //  полное совпадение невозможно by design (а 40 байт — это 20 букв
        //  кириллицы, то есть первая фраза целиком не влезает).
        CHECK(strlen(first_greet) > 20);
        CHECK(tstr_ineq(rows[4] + 2, first_greet, 20));   // +2 — открывающая « (2 байта)
        CHECK(rows[4][0] == '\xc2');               // открывающая « (UTF-8)

        //  Без реплики строки НЕТ, а не пустая: пустая строка на панели —
        //  дырка, которая сбивает высоту и читается как сбой.
        tinter_set_npc_line(in, "");
        n = tinter_panel_lines(in, &in->objects[npc], TINTER_COVER_NONE,
                               rows, cols, TINTER_PANEL_MAX);
        CHECK(n == 4);
    }

    // ---- Люди живут своей жизнью: работа, жест, циклы не в такт -----------
    //
    //  Deus Ex держится не на графике, а на том, что человек занят делом,
    //  пока к нему не подошли. Проверяем ФАЗЫ, а не картинку: клипов в
    //  тестовой сборке нет (заглушка raylib модели не читает), но ритм
    //  считается числами и от GPU не зависит.
    {
        // --- соседи НЕ работают синхронно
        {
            int both_busy = 0, both_idle = 0, mixed = 0;

            for (int step = 0; step < 200; step++)
            {
                float t = (float)step*0.05f*10.0f;      // 0..100 с

                bool a = tinter_npc_is_busy(0, t);
                bool b = tinter_npc_is_busy(1, t);

                if (a && b) both_busy++;
                else if (!a && !b) both_idle++;
                else mixed++;
            }

            fprintf(stderr, "  ритм двух людей: вместе заняты %d, вместе свободны %d, вразнобой %d\n",
                    both_busy, both_idle, mixed);

            //  Главное: вразнобой ДОЛЖНО быть часто. Если сдвиг фаз убрать,
            //  mixed станет нулём — зал работает в такт, как автомат.
            CHECK(mixed > 20);

            //  И при этом каждый человек и работает, и отдыхает: цикл есть,
            //  а не «всегда занят» и не «всегда стоит».
            int busy0 = 0;
            for (int step = 0; step < 200; step++)
                if (tinter_npc_is_busy(0, (float)step*0.5f)) busy0++;

            CHECK(busy0 > 20);
            CHECK(busy0 < 180);
        }

        // --- цикл соответствует объявленным секундам
        {
            //  В момент 0 человек с индексом 0 занят (сдвиг 0), а спустя
            //  TINTER_WORK_SECONDS — уже отдыхает. Это и есть «своё дело».
            CHECK(tinter_npc_is_busy(0, 0.0f));
            CHECK(!tinter_npc_is_busy(0, TINTER_WORK_SECONDS + 0.05f));

            //  Отрицательное время (до первого кадра) — не мусор, а та же
            //  фаза: -1 с и 9 с в цикле 10 с — одно и то же состояние.
            //  Раньше здесь стояло «должен быть занят», и это было моей
            //  ошибкой: -1 с = фаза 9 с = ОТДЫХ (работа длится 6 с из 10).
            CHECK(tinter_npc_is_busy(0, -1.0f) == tinter_npc_is_busy(0, 9.0f));
            CHECK(tinter_npc_is_busy(0, -1.0f) == tinter_npc_is_busy(0, 19.0f));
        }

        // --- заниматься должен только человек с моделью
        //     (у кубика клипов нет, и «работать» ему нечем)
        {
            TNpcSet set;
            Shader sh = { 0 };

            tnpc_init(&set, "assets", &sh);

            const TNpcModel *role = tnpc_role_model(&set, "herbalist");

            // В тестовой сборке модели не читаются — клипов нет. Проверяем
            // именно ЭТО: отсутствие клипа не ломает поведение, а честно
            // возвращает TNPC_CLIP_NONE.
            if (role)
            {
                TNpcModel *m = (TNpcModel *)role;

                if (!m->loaded)
                {
                    CHECK(tnpc_play_activity(m, TNPC_ACT_WORK) == TNPC_CLIP_NONE);
                    CHECK(tnpc_play_activity(m, TNPC_ACT_GREET) == TNPC_CLIP_NONE);
                }
            }
        }

        // --- жест: один раз, потом нет
        {
            TInteract *in = &shared_inter_storage;
            tinter_init(in);

            tinter_add(in, THING_NPC, (Vector3){ 0, 0, 1.5f }, "травница", 0);

            TNpcSet set;
            Shader sh = { 0 };
            tnpc_init(&set, "assets", &sh);

            Vector3 near_player = { 0.0f, 0.0f, 0.0f };   // вплотную

            tinter_people_update(in, &set, near_player, 1.0f/60.0f);
            CHECK(in->npc_greeted[0]);                      // заметил
            CHECK(in->npc_greet_t[0] > 0.0f);
            CHECK(in->npc_act[0] == (int)TNPC_ACT_GREET);

            //  Через TINTER_GREET_SECONDS жест кончился — человек смотрит,
            //  но уже не машет.
            for (int i = 0; i < 120; i++)
                tinter_people_update(in, &set, near_player, 1.0f/60.0f);

            CHECK(in->npc_greet_t[0] == 0.0f);
            CHECK(in->npc_act[0] == (int)TNPC_ACT_IDLE);

            //  Отошёл далеко и вернулся — здоровается СНОВА (иначе человек
            //  «здоровается» ровно один раз за всю игру).
            Vector3 far_player = { 30.0f, 0.0f, 0.0f };
            tinter_people_update(in, &set, far_player, 1.0f/60.0f);
            CHECK(!in->npc_greeted[0]);

            tinter_people_update(in, &set, near_player, 1.0f/60.0f);
            CHECK(in->npc_greeted[0]);
            CHECK(in->npc_greet_t[0] > 0.0f);
        }
    }

    // ---- Отклик как ощущение: пружина, знак, тряска ------------------------
    //
    //  Раньше нажатие было «alpha 1 -> 0 за 0.12 с» и линейным сжатием на
    //  2.8 %. Линейно сжатый контур читается как «дёрнулось», а одинаковое
    //  сжатие на успехе и отказе делает их неразличимыми на ощупь.
    //  Здесь проверяется именно ФОРМА: знак, сила и затухание.
    {
        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        float sc = 0.0f, sh = 0.0f;

        // В покое — ровно норма, без «шепота» пружины.
        tinter_response(in, &sc, &sh);
        CHECK(sc == 1.0f);
        CHECK(sh == 0.0f);

        // --- Нажатие: ВНУТРЬ
        tinter_press(in);
        CHECK(in->press_scale < 0.0f);          // скачок сжатия, а не разгон

        // Через несколько кадров рамка должна быть МЕНЬШЕ нормы.
        float min_scale = 1.0f;
        for (int i = 0; i < 12; i++)
        {
            tinter_update(in, test_aim_camera(0, 0), 0.008f);
            tinter_response(in, &sc, &sh);
            if (sc < min_scale) min_scale = sc;
        }

        fprintf(stderr, "  нажатие: минимальный масштаб %.4f\n", (double)min_scale);
        CHECK(min_scale < 0.995f);
        CHECK(min_scale > 0.96f);               // и не «схлопнулась»

        // --- Успех: НАРУЖУ (знак противоположный)
        tinter_init(in);
        tinter_feedback(in, true);
        CHECK(in->press_scale > 0.0f);          // скачок наружу

        float max_scale = 1.0f;
        for (int i = 0; i < 12; i++)
        {
            tinter_update(in, test_aim_camera(0, 0), 0.008f);
            tinter_response(in, &sc, &sh);
            if (sc > max_scale) max_scale = sc;
        }

        fprintf(stderr, "  успех: максимальный масштаб %.4f\n", (double)max_scale);
        CHECK(max_scale > 1.002f);

        // --- Отказ: сильнее нажатия и с тряской
        tinter_init(in);
        tinter_press(in);
        float press_min = 1.0f;
        for (int i = 0; i < 12; i++)
        {
            tinter_update(in, test_aim_camera(0, 0), 0.008f);
            tinter_response(in, &sc, &sh);
            if (sc < press_min) press_min = sc;
        }

        tinter_init(in);
        tinter_feedback(in, false);
        CHECK(in->frame_shake > 0.0f);
        CHECK(in->shake_amp > 0.0f);

        float deny_min = 1.0f;
        for (int i = 0; i < 12; i++)
        {
            tinter_update(in, test_aim_camera(0, 0), 0.008f);
            tinter_response(in, &sc, &sh);
            if (sc < deny_min) deny_min = sc;
        }

        //  Отказ вжимает СИЛЬНЕЕ нажатия — иначе «нельзя» и «нажал»
        //  различаются только цветом, а цвет читают не все и не всегда.
        CHECK(deny_min < press_min);
        fprintf(stderr, "  отказ %.4f против нажатия %.4f\n",
                (double)deny_min, (double)press_min);

        // --- Тряска: чередование знака, а не дрейф в одну сторону
        tinter_init(in);
        tinter_feedback(in, false);

        //  Шаг 1/60: тряска рассчитана на РЕАЛЬНЫЙ кадр игры (3 кадра за
        //  0.05 с). На 125 к/с она не успевает перебросить знак — и тест
        //  мерил бы не то, что видит игрок.
        int plus = 0, minus = 0;
        for (int i = 0; i < 3; i++)
        {
            tinter_update(in, test_aim_camera(0, 0), 1.0f/60.0f);
            tinter_response(in, &sc, &sh);
            if (sh > 0.0f) plus++; else if (sh < 0.0f) minus++;
        }
        CHECK(plus > 0);
        CHECK(minus > 0);

        //  Через 0.1 с (больше TINTER_SHAKE_SECONDS = 0.05) тряски быть не
        //  должно: застывшая тряска читается как поломка прибора.
        for (int i = 0; i < 20; i++) tinter_update(in, test_aim_camera(0, 0), 1.0f/60.0f);
        tinter_response(in, &sc, &sh);
        CHECK(sh == 0.0f);
        CHECK(in->shake_amp == 0.0f);

        // --- Пружина успокаивается и НЕ остаётся в покое дрожащей
        for (int i = 0; i < 60; i++) tinter_update(in, test_aim_camera(0, 0), 0.016f);
        tinter_response(in, &sc, &sh);
        CHECK(sc == 1.0f);
    }

    // ---- Каскад панели живёт в структуре, а не в static --------------------
    //  Раньше frame_clock/calm/shake_sign были static внутри функций: два
    //  мира в одном процессе (а именно так идут тесты) делили одно состояние.
    {
        tinter_set_level(NULL);

        TInteract *a = &shared_inter_storage;
        TInteract *b = &shared_inter_storage_b;

        tinter_init(a);
        tinter_init(b);

        tinter_add(a, THING_CHEST, (Vector3){ 0, 0, 1.4f }, "монеты", 1);
        tinter_add(b, THING_CHEST, (Vector3){ 0, 0, 1.4f }, "монеты", 1);

        Camera3D cam = test_aim_camera(0, 0);
        cam.position.y = 0.2f;

        for (int i = 0; i < 30; i++) tinter_update(a, cam, 0.016f);

        CHECK(a->panel > 0.9f);
        CHECK(b->panel == 0.0f);            // <-- общий static подставил бы сюда 1.0

        //  Панель уходит СВОИМ ходом, медленнее уголков: пока рамка уже
        //  сдулась, строки ещё дочитываются. Иначе последнюю строку не
        //  успевают прочитать.
        Camera3D away = test_aim_camera(0, 0);
        away.target = (Vector3){ 0, 1.6f, -10.0f };

        tinter_update(a, away, 0.016f);

        CHECK(a->frame_index == -1);
        CHECK(a->panel > 0.8f);             // панель ещё не погасла

        for (int i = 0; i < 40; i++) tinter_update(a, away, 0.016f);
        CHECK(a->panel == 0.0f);
    }

    // ---- Укрытие считается и для ГАСНУЩЕЙ рамки ---------------------------
    //  Пока frame_index уже -1, рисуется frame_ghost. Если игрок за это время
    //  шагнул за угол, рамка обязана стать отметкой, а не обводить невидимое.
    {
        tinter_set_level(NULL);

        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        tinter_add(in, THING_CABINET, (Vector3){ 0, 0, 1.4f }, "хлеб", 1);

        Camera3D cam = test_aim_camera(0, 0);
        for (int i = 0; i < 20; i++) tinter_update(in, cam, 0.016f);
        CHECK(in->frame_index == 0);
        CHECK(in->cover == TINTER_COVER_NONE);

        //  Отвернулись: цели нет, рамка гаснет на прежнем месте.
        Camera3D away = cam;
        away.target = (Vector3){ 0, 1.6f, -10.0f };
        tinter_update(in, away, 0.016f);

        CHECK(in->frame_index == -1);
        CHECK(tinter_frame_target_index(in) == 0);    // рамка ещё гаснет

        //  Теперь между нами и шкафом встала стена — карта та же, что выше.
        const char *map2 =
            "#######\n"
            "#..#..#\n"
            "#######\n";
        TLevel lvl2;
        CHECK(tlevel_parse(&lvl2, map2, -1, -1, err, sizeof(err)));

        //  Вызывается только чтобы убедиться: cover в структуре остаётся
        //  прежним, а решение «отметка или контур» принимается по РАСЧЁТУ
        //  в отрисовке. Здесь проверяем именно состояние, доступное без GL.
        CHECK(in->cover == TINTER_COVER_NONE);
    }
}

// --- Захват цели: засечка и поочерёдные уголки --------------------------------
//
//  Раньше рамка появлялась пружиной целиком: красиво, но не говорило, что
//  прибор ИМЕННО ОПОЗНАЛ цель. Здесь проверяется ФОРМА захвата, а не пиксели:
//
//   * уголки стартуют со сдвигом (на середине TL > TR > BL > BR) — рамка
//     собирается по кругу, а не раскрывается вся разом;
//   * засечка проходит ровно один раз и гаснет ДО конца захвата, чтобы не
//     спорить с последним уголком;
//   * смена цели начинает захват с нуля, а не оставляет «уже опознанным»
//     прошлый объект.
//
//  Если убрать сдвиг фаз, первый блок упадёт на строгом порядке; если
//  не сбрасывать frame_lock при смене цели — третий.
void test_frame_lock(void)
{
    fprintf(stderr, "\n[рамка: захват цели]\n");

    // ---- Уголки защёлкиваются по очереди ---------------------------------
    {
        for (int i = 0; i < 4; i++) CHECK(tframe_lock_arm(i, 0.0f) == 0.0f);
        for (int i = 0; i < 4; i++) CHECK(tframe_lock_arm(i, 1.0f) == 1.0f);

        float a0 = tframe_lock_arm(0, 0.5f);
        float a1 = tframe_lock_arm(1, 0.5f);
        float a2 = tframe_lock_arm(2, 0.5f);
        float a3 = tframe_lock_arm(3, 0.5f);

        fprintf(stderr, "  захват 50%%: уголки %.2f %.2f %.2f %.2f\n",
                (double)a0, (double)a1, (double)a2, (double)a3);

        CHECK(a0 > a1 && a1 > a2 && a2 > a3);
        CHECK(a0 > 0.4f);
        CHECK(a3 < 0.1f);

        //  Монотонно и в границах: плечо не отрастает обратно и не
        //  перескакивает единицу на перелёте пружины.
        for (int c = 0; c < 4; c++)
        {
            float prev = -1.0f;

            for (int k = 0; k <= 20; k++)
            {
                float v = tframe_lock_arm(c, (float)k/20.0f);
                CHECK(v >= 0.0f && v <= 1.0f);
                CHECK(v >= prev);
                prev = v;
            }
        }
    }

    // ---- Засечка: один проход и раннее гашение ---------------------------
    {
        CHECK(tframe_lock_sweep(0.0f) < 0.0f);       // захват не начался
        CHECK(tframe_lock_sweep(1.0f) < 0.0f);       // уже опознан

        float s0 = tframe_lock_sweep(0.1f);
        float s1 = tframe_lock_sweep(0.4f);

        CHECK(s0 >= 0.0f && s0 < s1);                // бежит вперёд
        CHECK(s1 < 1.0f);                            // ещё не на исходе

        //  Гаснет до конца захвата: на 80 % её уже нет. Иначе сканер
        //  спорит с последним защёлкивающимся уголком.
        CHECK(tframe_lock_sweep(0.8f) < 0.0f);
    }

    // ---- В кадре: новая цель начинает захват с нуля ----------------------
    {
        tinter_set_level(NULL);

        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        tinter_add(in, THING_CHEST, (Vector3){ 0, 0, 1.4f }, "монеты", 1);

        Camera3D cam = test_aim_camera(0, 0);
        cam.position.y = 0.2f;

        //  Первый же кадр: цель есть, но прибор её ещё не опознал.
        tinter_update(in, cam, 0.016f);
        CHECK(in->frame_index == 0);
        CHECK(in->frame_lock > 0.0f);
        CHECK(in->frame_lock < 0.2f);

        //  Через TINTER_LOCK_SECONDS — опознана полностью.
        for (int i = 0; i < 30; i++) tinter_update(in, cam, 0.016f);
        CHECK(in->frame_lock >= 1.0f);

        //  Отвернулись (рамка ушла) и снова навели: захват заново.
        Camera3D away = cam;
        away.target = (Vector3){ 0, 1.6f, -10.0f };

        for (int i = 0; i < 40; i++) tinter_update(in, away, 0.016f);
        CHECK(in->frame_index == -1);

        tinter_update(in, cam, 0.016f);
        CHECK(in->frame_index == 0);
        CHECK(in->frame_lock < 0.2f);
    }
}
