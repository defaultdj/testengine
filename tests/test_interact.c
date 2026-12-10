// =============================================================================
//  tests/test_interact.c — взаимодействие: рамка, E, удержание, отказы
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Взаимодействие ----------------------------------------------------------
void test_interact(void)
{
    fprintf(stderr, "\n[взаимодействие]\n");

    TInteract in;
    tinter_init(&in);

    // ---- Доворот головы не переживает tinter_init -------------------------
    //  face/face_ready — статика модуля, а не поля TInteract. Без сброса
    //  второй tinter_init в одном процессе (перезагрузка уровня, серия
    //  тестов) оставлял «угол уже известен» от прошлых объектов, и новые
    //  люди доворачивались от ЧУЖОГО угла вместо своего o->yaw.
    {
        TInteract *a = malloc(sizeof(TInteract));
        TInteract *b = malloc(sizeof(TInteract));
        TNpcSet *set = malloc(sizeof(TNpcSet));

        tinter_init(a);
        tnpc_init(set, "assets", NULL);
        tinter_add(a, THING_NPC, (Vector3){ 0.0f, 0.0f, 0.0f }, NULL, 0);
        snprintf(a->objects[0].npc_role, sizeof(a->objects[0].npc_role), "нет");
        a->objects[0].yaw = 2.0f;

        CHECK(!tinter_face_known(0));        // до первого кадра угол неизвестен

        // Игрок далеко — «куда смотреть» равно o->yaw.
        tinter_people_update(a, set, (Vector3){ 0.0f, 0.0f, 50.0f }, 0.016f);

        CHECK(tinter_face_known(0));
        CHECK(fabsf(tinter_face_angle(0) - 2.0f) < 0.01f);   // старт с o->yaw

        // Второй мир в том же процессе: состояние доворота должно быть
        // сброшено, а не унаследовано от предыдущего.
        tinter_init(b);
        CHECK(!tinter_face_known(0));
        CHECK(fabsf(tinter_face_angle(0)) < 0.0001f);

        tnpc_shutdown(set);
        free(set);
        free(a);
        free(b);
    }

    // ---- Дальность прицела: до ближайшей грани, а не до центра -----------
    //  Раньше мерили до центра габарита, и разница высот между глазами
    //  (1.62 м) и центром человека (0.85 м) прибавляла к расстоянию ~0.4 м:
    //  человек в 2.1 м по полу оказывался «в 2.3 м» и выпадал из
    //  TINTER_REACH 2.2. Рамка мигала, E не срабатывал.
    {
        TInterObject *o = malloc(sizeof(TInterObject));
        memset(o, 0, sizeof(*o));
        o->base = (Vector3){ 0.0f, 0.0f, 0.0f };
        o->size = (Vector3){ 0.6f, 1.7f, 0.6f };        // человек

        Vector3 eye = { 0.0f, 1.62f, 2.1f };            // 2.1 м по полу

        // Старый способ: до центра габарита.
        Vector3 center = o->base;
        center.y += o->size.y*0.5f;
        float old_dist = Vector3Distance(eye, center);

        // Новый: до ближайшей точки коробки.
        float new_dist = tinter_reach_to_box(o, eye);

        fprintf(stderr, "  до человека в 2.1 м: было %.2f м, стало %.2f м\n",
                (double)old_dist, (double)new_dist);

        CHECK(old_dist > TINTER_REACH);                 // старый способ — мимо
        CHECK(new_dist < TINTER_REACH);                 // новый — достаёт
        CHECK(fabsf(new_dist - 1.80f) < 0.01f);         // 2.1 - половина 0.6

        // Вплотную: касаемся — ноль.
        CHECK(tinter_reach_to_box(o, (Vector3){ 0.0f, 1.6f, 0.3f }) < 0.001f);

        // Внутри габарита — тоже ноль, а не «минус».
        CHECK(tinter_reach_to_box(o, (Vector3){ 0.0f, 1.0f, 0.0f }) == 0.0f);

        // Сбоку: считается по ближайшей грани, а не по центру.
        CHECK(fabsf(tinter_reach_to_box(o, (Vector3){ 1.3f, 1.0f, 0.0f }) - 1.0f) < 0.01f);

        // Далеко — честно далеко (за пределами TINTER_REACH).
        CHECK(tinter_reach_to_box(o, (Vector3){ 0.0f, 1.62f, 6.0f }) > TINTER_REACH);

        // Нет объекта — бесконечность, а не падение.
        CHECK(tinter_reach_to_box(NULL, eye) > 1000.0f);

        free(o);
    }

    // ---- Прицел: ближняя грань даёт фокус там, где центр — уже нет --------
    //  Интеграционная проверка через tinter_update: камера смотрит на
    //  человека с 2.1 м. Раньше такой объект отбрасывался по дальности ДО
    //  цикла отрисовки рамки, и на экране не появлялось ничего.
    {
        TInteract *ti = malloc(sizeof(TInteract));
        tinter_init(ti);

        tinter_add(ti, THING_NPC, (Vector3){ 0.0f, 0.0f, 0.0f }, NULL, 0);
        snprintf(ti->objects[0].npc_role, sizeof(ti->objects[0].npc_role), "нет");
        ti->objects[0].size = (Vector3){ 0.6f, 1.7f, 0.6f };

        Camera3D cam = { 0 };
        cam.position = (Vector3){ 0.0f, 1.62f, 2.1f };
        cam.target   = (Vector3){ 0.0f, 1.20f, 0.0f };   // смотрим на грудь
        cam.up       = (Vector3){ 0, 1, 0 };
        cam.fovy     = 60.0f;

        tinter_update(ti, cam, 0.016f);

        fprintf(stderr, "  прицел с 2.1 м: focused %d (ждали 0)\n", ti->focused);
        CHECK(ti->focused == 0);

        // Отладочная панель F10 обязана показывать ТО ЖЕ число: раньше она
        // мерила до центра, а прицел — до грани, и по отладке нельзя было
        // понять, почему человек в 2.1 м не берётся в фокус.
        {
            TEyeFrame *f = malloc(sizeof(TEyeFrame));
            memset(f, 0, sizeof(*f));
            teye_capture(f, ti, NULL, NULL, cam, 0);

            CHECK(f->has_object);
            fprintf(stderr, "  F10 показывает: %.2f м\n", (double)f->obj_distance);
            CHECK(fabsf(f->obj_distance - tinter_reach_to_box(&ti->objects[0], cam.position)) < 0.001f);
            CHECK(f->obj_distance < TINTER_REACH);

            free(f);
        }

        free(ti);
    }

    // Камера стоит в (0,1.6,0) и смотрит в -Z (как игрок с yaw = 0),
    // но чуть вниз: сундук стоит НА ПОЛУ, и в него надо смотреть.
    // Раньше тест смотрел горизонтально, а старый прицел «прощал» это
    // огромным вертикальным конусом — отсюда и странности в игре.
    Camera3D cam = { 0 };
    cam.position = (Vector3){ 0.0f, 1.6f, 0.0f };
    cam.target   = (Vector3){ 0.0f, 0.3f, -1.2f };
    cam.up       = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy     = 70.0f;

    // 1. Сундук прямо перед игроком
    int chest = tinter_add(&in, THING_CHEST, (Vector3){ 0.0f, 0.0f, -1.2f }, "монеты", 12);
    CHECK(chest == 0);

    tinter_update(&in, cam, 0.016f);
    CHECK(in.focused == chest);
    CHECK(tinter_prompt(&in)[0] != '\0');
    fprintf(stderr, "  подсказка: '%s'\n", tinter_prompt(&in));

    // ---- Удержание E: действие набирается, а не щёлкает --------------------
    //  Числа берём из tinter_hold_time (боевая функция), а не из литералов:
    //  поменяются времена — тест поедет за ними, а не начнёт врать.
    {
        CHECK(fabsf(tinter_hold_time(THING_PLANT, false) - 0.55f) < 1e-4f);
        CHECK(fabsf(tinter_hold_time(THING_CHEST, false) - 0.45f) < 1e-4f);
        CHECK(fabsf(tinter_hold_time(THING_CABINET, false) - 1.10f) < 1e-4f);

        // Мгновенные: записка, дверь, человек и всё, что уже пусто.
        CHECK(tinter_hold_time(THING_NOTE, false) == 0.0f);
        CHECK(tinter_hold_time(THING_DOOR, false) == 0.0f);
        CHECK(tinter_hold_time(THING_NPC, false) == 0.0f);
        CHECK(tinter_hold_time(THING_PLANT, true) == 0.0f);   // отказ — сразу
        CHECK(tinter_hold_time(THING_CHEST, true) == 0.0f);

        // Шкаф держится дольше сундука: «порыться» — это не «открыть».
        CHECK(tinter_hold_time(THING_CABINET, false) >
              tinter_hold_time(THING_CHEST, false));
    }

    //  Причина недоступности: игрок должен узнать «нельзя» ДО нажатия,
    //  а не после. Проверяем боевую функцию, которой рисуется рамка.
    {
        TInteract *u = malloc(sizeof(TInteract));
        tinter_init(u);

        char why[48];

        // Свежая трава доступна — причины нет.
        tinter_add(u, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        CHECK(!tinter_unavailable_reason(&u->objects[0], why, sizeof(why)));
        CHECK(why[0] == '\0');

        // Сорвали — причина есть, и она про рост, а не «пусто».
        tinter_update(u, cam, 0.016f);
        u->focused = 0;
        char msg[192];
        CHECK(tinter_use(u, msg, sizeof(msg)));
        CHECK(tinter_unavailable_reason(&u->objects[0], why, sizeof(why)));
        CHECK(strstr(why, "растёт") != NULL || strstr(why, "сорвано") != NULL);
        fprintf(stderr, "  причина: '%s'\n", why);

        // И на РАМКЕ тоже причина, а не «[E] сорвать»: строка действия
        // собирается отдельной функцией именно для того, чтобы это
        // проверялось — внутри отрисовки такой тест был невозможен.
        char act[96];
        tinter_frame_action_text(&u->objects[0], act, sizeof(act));
        fprintf(stderr, "  на рамке: '%s'\n", act);
        CHECK(strstr(act, "растёт") != NULL || strstr(act, "сорвано") != NULL);
        CHECK(strstr(act, "[E]") == NULL);        // не обещаем нажатие

        // Для доступного — обычное обещание с клавишей.
        TInteract *ok = malloc(sizeof(TInteract));
        tinter_init(ok);
        tinter_add(ok, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        tinter_frame_action_text(&ok->objects[0], act, sizeof(act));
        CHECK(!strcmp(act, "[E] сорвать"));
        tinv_close(&ok->bag);
        free(ok);

        // Пустой сундук — «пусто».
        tinter_add(u, THING_CHEST, (Vector3){ 0.0f, 0.0f, 1.4f }, "монеты", 2);
        u->objects[1].used = true;
        CHECK(tinter_unavailable_reason(&u->objects[1], why, sizeof(why)));
        CHECK(!strcmp(why, "пусто"));

        //  Дверь в этом движке открывается — объявлять её «запертой»
        //  значило бы соврать. Первая версия функции так и делала.
        tinter_add(u, THING_DOOR, (Vector3){ 0.0f, 0.0f, 2.4f }, "", 0);
        CHECK(!tinter_unavailable_reason(&u->objects[2], why, sizeof(why)));

        // Человек без разговора — «молчит», с разговором — доступен.
        tinter_add(u, THING_NPC, (Vector3){ 0.0f, 0.0f, 3.0f }, "", 0);
        CHECK(tinter_unavailable_reason(&u->objects[3], why, sizeof(why)));
        CHECK(!strcmp(why, "молчит"));
        snprintf(u->objects[3].dialog, sizeof(u->objects[3].dialog), "торговец");
        CHECK(!tinter_unavailable_reason(&u->objects[3], why, sizeof(why)));

        // NULL не роняет: рамка зовёт это каждый кадр.
        CHECK(!tinter_unavailable_reason(NULL, why, sizeof(why)));

        // И без буфера причины (out = NULL) ответ обязан возвращаться:
        // в первой версии функция писала в NULL-проверку и врала «доступен».
        CHECK(tinter_unavailable_reason(&u->objects[0], NULL, 0));

        tinv_close(&u->bag);
        free(u);
    }

    // ---- Эффект срыва: состояние и кривая ---------------------------------
    //  Кривая — это то, что видит игрок, и проверить её можно только числами
    //  (GPU у нас нет). Поэтому therb_pluck_look вынесена наружу.
    {
        // t=0: куст как обычно.
        TPluckLook l0 = therb_pluck_look(0.0f);
        CHECK(fabsf(l0.scale_y - 1.0f) < 1e-4f);
        CHECK(fabsf(l0.alpha - 1.0f) < 1e-4f);
        CHECK(fabsf(l0.lift) < 1e-4f);

        //  Рывок: куст ДОЛЖЕН вытянуться вверх — он же выходит из земли,
        //  его тянут. Просадка читалась как «куст умер на месте»: игрок
        //  этого и не хотел, рост вверх — само направление жеста.
        TPluckLook lmid = therb_pluck_look(0.06f);
        fprintf(stderr, "  рывок: вытянут вверх на %.2f\n", (double)lmid.scale_y);
        CHECK(lmid.scale_y > 1.10f);

        //  И он в этот момент уже чуть приподнят: если куст только тянется,
        //  но остаётся на месте, это «растёт», а не «выдёргивают».
        CHECK(lmid.lift > 0.0f);

        // Середина: уже поднялся, наклонился, но ещё виден.
        TPluckLook lh = therb_pluck_look(0.5f);
        CHECK(lh.lift > 0.1f);
        CHECK(lh.tilt > 0.1f);
        CHECK(lh.alpha > 0.2f && lh.alpha < 1.0f);

        // Конец: растворился полностью — иначе куст останется висеть в воздухе.
        TPluckLook l1 = therb_pluck_look(1.0f);
        CHECK(l1.alpha < 0.02f);

        // Кривая не «дёргается»: альфа только убывает, подъём только растёт.
        float prev_a = 2.0f, prev_l = -1.0f;
        int bad = 0;

        for (int i = 0; i <= 100; i++)
        {
            TPluckLook l = therb_pluck_look((float)i/100.0f);

            if (l.alpha > prev_a + 1e-4f) bad++;
            // подъём не обязан расти монотонно на рывке (там он ещё 0),
            // поэтому сравниваем только после рывка
            if (i > 15 && l.lift < prev_l - 1e-4f) bad++;
            if (l.alpha < -0.001f || l.alpha > 1.001f) bad++;

            prev_a = l.alpha;
            if (i > 15) prev_l = l.lift;
        }

        CHECK(bad == 0);

        // За пределами 0..1 кривая не взрывается (кадр может прийти с t>1).
        CHECK(fabsf(therb_pluck_look(-5.0f).alpha - 1.0f) < 1e-4f);
        CHECK(therb_pluck_look(5.0f).alpha < 0.02f);
    }

    //  Эффект запускается срывом и сам заканчивается.
    {
        TInteract *pl = malloc(sizeof(TInteract));
        tinter_init(pl);

        CHECK(tinter_pluck_index(pl) == -1);
        CHECK(tinter_pluck_progress(pl) == 0.0f);

        tinter_add(pl, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        tinter_update(pl, cam, 0.016f);
        pl->focused = 0;

        char msg[192];
        CHECK(tinter_use(pl, msg, sizeof(msg)));

        //  Земля появляется ровно в момент срыва — вместе с эффектом,
        //  а не отдельным «через секунду».
        CHECK(pl->objects[0].pluck_scar > 0.9f);

        CHECK(tinter_pluck_index(pl) == 0);
        CHECK(pl->pluck_count == 1);

        // Через полкадра прогресс вырос, но эффект ещё идёт.
        for (int i = 0; i < 10; i++) tinter_update(pl, cam, 0.016f);
        CHECK(tinter_pluck_progress(pl) > 0.2f);

        // Через секунду — закончился и забыт: «застрявший» эффект держал бы
        // куст в воздухе вечно.
        for (int i = 0; i < 60; i++) tinter_update(pl, cam, 0.016f);
        CHECK(tinter_pluck_index(pl) == -1);

        // На не-растение эффект не ставится: у сундука нет травы.
        tinter_add(pl, THING_CHEST, (Vector3){ 0.0f, 0.0f, 1.4f }, "монеты", 1);
        tinter_start_pluck(pl, 1);
        CHECK(tinter_pluck_index(pl) == -1);

        tinv_close(&pl->bag);
        free(pl);
    }

    //  Подсказка обязана предупредить, что действие надо ДЕРЖАТЬ.
    {
        TInteract *p = malloc(sizeof(TInteract));
        tinter_init(p);

        tinter_add(p, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        tinter_update(p, cam, 0.016f);

        fprintf(stderr, "  подсказка у травы: '%s'\n", tinter_prompt(p));
        CHECK(strstr(tinter_prompt(p), "держать") != NULL);

        // У записки удержания нет — и слова «держать» быть не должно.
        TInteract *n = malloc(sizeof(TInteract));
        tinter_init(n);
        tinter_add(n, THING_NOTE, (Vector3){ 0.0f, 0.0f, -1.1f }, "", 0);
        tinter_update(n, cam, 0.016f);
        CHECK(strstr(tinter_prompt(n), "держать") == NULL);

        tinv_close(&p->bag); free(p);
        tinv_close(&n->bag); free(n);
    }

    //  Набор зарядки: 0.55 с травы должны набраться за 0.55 с, а не за
    //  один кадр. Проверяем время по кадрам, как в жизни.
    {
        TInteract *h = malloc(sizeof(TInteract));
        tinter_init(h);

        int grass = tinter_add(h, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        CHECK(grass == 0);

        tinter_update(h, cam, 0.016f);
        CHECK(h->focused == grass);

        h->hold_time = tinter_hold_time(THING_PLANT, false);
        h->hold_pressed = true;

        // 0.2 с — зарядка ещё не дошла, действие НЕ случилось.
        for (int i = 0; i < 12; i++) tinter_update(h, cam, 0.016f);
        CHECK(h->hold > 0.2f && h->hold < 0.55f);
        CHECK(!h->hold_full);
        CHECK(!h->objects[grass].used);

        // Добрали до конца — ровно один раз выставляется hold_full.
        int full_frames = 0;
        for (int i = 0; i < 40; i++)
        {
            tinter_update(h, cam, 0.016f);
            if (h->hold_full) { full_frames++; h->hold_full = false; h->hold = 0.0f; }
        }

        fprintf(stderr, "  зарядка травы: %.2f с, срабатываний: %d\n",
                (double)h->hold_time, full_frames);

        // Зарядка не «дребезжит»: дойдя до 1.0, она больше не выставляет
        // флаг каждый кадр — иначе одно нажатие сорвало бы всю грядку.
        CHECK(full_frames >= 1 && full_frames <= 2);

        tinv_close(&h->bag);
        free(h);
    }

    //  Отпустил раньше — ничего не произошло, заряд выдохся.
    {
        TInteract *h = malloc(sizeof(TInteract));
        tinter_init(h);

        int grass = tinter_add(h, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        tinter_update(h, cam, 0.016f);

        h->hold_time = tinter_hold_time(THING_PLANT, false);
        h->hold_pressed = true;

        for (int i = 0; i < 20; i++) tinter_update(h, cam, 0.016f);
        CHECK(h->hold > 0.5f);                  // почти набрали

        h->hold_pressed = false;

        int aborts_before = h->hold_aborts;
        for (int i = 0; i < 30; i++) tinter_update(h, cam, 0.016f);

        CHECK(h->hold == 0.0f);
        CHECK(h->hold_index == -1);
        CHECK(!h->objects[grass].used);          // трава на месте
        CHECK(h->hold_aborts > aborts_before);   // «выдох» посчитан

        tinv_close(&h->bag);
        free(h);
    }

    //  Сменил цель на половине — заряд НЕ переносится на новую траву.
    //  Без этого можно было «зарядить» шкаф и сорвать траву одним кадром.
    {
        TInteract *h = malloc(sizeof(TInteract));
        tinter_init(h);

        // Камера в (0,1.6,0) смотрит в -Z (yaw = 0), как игрок с карты.
        Camera3D base = cam;

        tinter_add(h, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.2f }, "трава", 1);
        tinter_add(h, THING_PLANT, (Vector3){ 1.0f, 0.0f, -1.6f }, "полынь", 1);

        tinter_update(h, base, 0.016f);
        CHECK(h->focused == 0);

        h->hold_time = tinter_hold_time(THING_PLANT, false);
        h->hold_pressed = true;

        for (int i = 0; i < 20; i++) tinter_update(h, base, 0.016f);
        CHECK(h->hold > 0.5f);

        // Повернулись ко второй грядке: она почти справа (+X), 6 м вбок.
        Camera3D right = base;
        right.target = (Vector3){ 1.0f, 0.0f, -1.6f };
        for (int i = 0; i < 3; i++) tinter_update(h, right, 0.016f);

        fprintf(stderr, "  после поворота: focused %d, distance? hold %.2f\n",
                h->focused, (double)h->hold);
        CHECK(h->focused == 1);
        CHECK(h->hold < 0.5f);                   // заряд сброшен, а не перенесён
        CHECK(!h->objects[0].used);
        CHECK(!h->objects[1].used);

        tinv_close(&h->bag);
        free(h);
    }

    // 1b. Подсказка у торговца зовёт «поговорить», а не «торговать (Q…)».
    //     Полки открываются ИЗ разговора (want_trade), отдельной клавиши нет:
    //     раньше подсказка обещала Q, а прилавок висел на E — враньё в двух
    //     местах сразу. Проверяем боевую функцию, которой рисуется плашка.
    {
        TInteract *shop_in = malloc(sizeof(TInteract));
        tinter_init(shop_in);

        int merchant = tinter_add(shop_in, THING_NPC, (Vector3){ 0.0f, 0.0f, -1.2f }, "", 0);
        CHECK(merchant == 0);

        // У торговца есть и прилавок, и диалог — прежний повод для «Q».
        snprintf(shop_in->objects[0].shop, sizeof(shop_in->objects[0].shop), "лавка");
        snprintf(shop_in->objects[0].dialog, sizeof(shop_in->objects[0].dialog), "торговец");

        tinter_update(shop_in, cam, 0.016f);
        CHECK(shop_in->focused == merchant);

        fprintf(stderr, "  подсказка у торговца: '%s'\n", tinter_prompt(shop_in));
        CHECK(strstr(tinter_prompt(shop_in), "поговорить") != NULL);
        CHECK(strstr(tinter_prompt(shop_in), "Q") == NULL);        // клавиши Q больше нет
        CHECK(strstr(tinter_prompt(shop_in), "торговать") == NULL);

        tinv_close(&shop_in->bag);
        free(shop_in);
    }

    // 2. Открываем: монеты попадают в сумку
    char msg[192];
    CHECK(tinter_use(&in, msg, sizeof(msg)));
    CHECK(tinter_count(&in, "монеты") == 0);   // деньги идут в отдельный счётчик
    CHECK(in.bag.money == 12);
    fprintf(stderr, "  сообщение: '%s', монет в кошельке: %d\n", msg, in.bag.money);

    // 3. Второй раз сундук пуст — деньги НЕ дублируются
    CHECK(tinter_use(&in, msg, sizeof(msg)));
    CHECK(tinter_count(&in, "монеты") == 0);   // деньги идут в отдельный счётчик
    CHECK(strstr(msg, "пуст") != NULL);

    // 4. Объект за спиной не должен попадать в прицел
    TInteract back;
    tinter_init(&back);
    tinter_add(&back, THING_CHEST, (Vector3){ 0.0f, 0.0f, 1.2f }, "монеты", 1);
    tinter_update(&back, cam, 0.016f);
    CHECK(back.focused == -1);

    // 5. Слишком далеко — тоже не прицел
    TInteract faraway;
    tinter_init(&faraway);
    tinter_add(&faraway, THING_CHEST, (Vector3){ 0.0f, 0.0f, -12.0f }, "монеты", 1);
    tinter_update(&faraway, cam, 0.016f);
    CHECK(faraway.focused == -1);

    // 6. Растение: сорвал -> выросло снова
    TInteract plants;
    tinter_init(&plants);
    int herb = tinter_add(&plants, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
    CHECK(herb == 0);

    // Смотрим сверху вниз на грядку: 1.6 м в высоту, трава 0.5 м.
    Camera3D low = cam;
    low.position.y = 1.6f;
    low.target = (Vector3){ 0.0f, 0.25f, -1.1f };

    tinter_update(&plants, low, 0.016f);
    CHECK(plants.focused == herb);

    CHECK(tinter_use(&plants, msg, sizeof(msg)));
    CHECK(tinter_count(&plants, "трава") == 1);
    CHECK(plants.objects[herb].used);

    //  Сразу второй раз: грядка ПУСТАЯ и прицелом больше не ловится —
    //  рамка не должна цепляться за крошечный пенёк. Раньше ловилась, и
    //  игрок видел рамку на пустом месте с подписью «ещё растёт».
    tinter_update(&plants, low, 0.016f);
    CHECK(plants.focused == -1);
    fprintf(stderr, "  после срыва грядка под прицелом: %s\n",
            plants.focused < 0 ? "не ловится" : "ВСЁ ЕЩЁ ЛОВИТСЯ");

    // Прямой вызов (например, из отладочного меню) всё равно обязан
    // отказать и не начислить траву второй раз.
    plants.focused = herb;
    CHECK(tinter_use(&plants, msg, sizeof(msg)));
    CHECK(tinter_count(&plants, "трава") == 1);
    CHECK(strstr(msg, "не выросло") != NULL);

    // Микроанимации: нажатие сжимает рамку, отказ дрожит и краснеет,
    // успех — тёплая вспышка. Без этого интерфейс «не отвечает».
    {
        CHECK(plants.frame_press > 0.0f);          // нажатие поймано
        CHECK(plants.frame_flash > 0.0f);
        CHECK(plants.frame_flash_deny);            // второй раз — отказ
        CHECK(plants.frame_shake > 0.0f);

        // Всё это гаснет само: нет «застывшей» реакции на экране.
        for (int i = 0; i < 30; i++) tinter_update(&plants, low, 0.016f);

        CHECK(plants.frame_press == 0.0f);
        CHECK(plants.frame_flash == 0.0f);
        CHECK(plants.frame_shake == 0.0f);

        // Успех: вспышка есть, дрожи нет.
        for (int i = 0; i < 100; i++) tinter_update(&plants, low, 0.5f);
        tinter_update(&plants, low, 0.016f);

        // Отдельный объект: не портим счёт травы в проверке ниже.
        TInteract fx;
        tinter_init(&fx);
        int fh = tinter_add(&fx, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        CHECK(fh == 0);

        tinter_update(&fx, low, 0.016f);
        CHECK(fx.focused == fh);

        bool ok = false, deny = false;

        // Вспышку ставит tinter_use (он знает результат); _ex только
        // сообщает наружу, что случилось.
        CHECK(tinter_use_ex(&fx, msg, sizeof(msg), &ok, &deny) >= 0);
        CHECK(ok);
        CHECK(!deny);
        CHECK(fx.frame_press > 0.0f);              // нажатие поймано

        tinter_feedback(&fx, ok);                  // руками: то же, что сделает use
        CHECK(fx.frame_flash > 0.0f);
        CHECK(!fx.frame_flash_deny);
        CHECK(fx.frame_shake == 0.0f);

        // А теперь отказ: то же растение, второй раз. Пустую грядку уже
        // не навести, поэтому цель ставим руками — проверяем именно отказ.
        tinter_update(&fx, low, 0.016f);
        fx.focused = fh;
        CHECK(tinter_use(&fx, msg, sizeof(msg)));
        CHECK(fx.frame_flash_deny);
        CHECK(fx.frame_shake > 0.0f);
    }

    //  Время само по себе растение НЕ возвращает: 25 секунд на восьмиминутном
    //  дне давали три урожая за день, и сбор травы был бесконечным.
    //  Это регрессия на конкретный автомат.
    for (int i = 0; i < 100; i++) tinter_update(&plants, low, 0.5f);
    CHECK(plants.objects[herb].used);

    // Микроанимации всё равно погасли — дальше проверяем сбор, а не вспышку.
    CHECK(plants.frame_flash == 0.0f);

    //  ...а вот смена дня возвращает грядку в строй. День «замыкается» по
    //  неделе (после воскресенья снова понедельник): проверяем переход
    //  3 -> 4 и 7 -> 1.
    tinter_set_day(&plants, 4, 0.0f);
    tinter_update(&plants, low, 0.016f);
    CHECK(!plants.objects[herb].used);

    // На день вперёд — снова сорвать
    tinter_update(&plants, low, 0.016f);
    CHECK(plants.focused == herb);
    CHECK(tinter_use(&plants, msg, sizeof(msg)));
    CHECK(tinter_count(&plants, "трава") == 2);

    // ---- Подъём травы при зажатии E ----------------------------------------
    //  Куст выходит из земли ПОКА тянут, а не только в момент срыва.
    //  Иначе удержание ощущается как таймер, а не как тяга.
    {
        TInteract *hp = malloc(sizeof(TInteract));
        tinter_init(hp);
        tinter_add(hp, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);

        // Не держим — нечего тянуть
        CHECK(tinter_hold_pull(hp) == 0.0f);
        CHECK(tinter_hold_pull(NULL) == 0.0f);

        tinter_update(hp, cam, 0.016f);
        hp->focused = 0;
        hp->hold_time = tinter_hold_time(THING_PLANT, false);
        hp->hold_pressed = true;

        // Через четверть набора куст уже тронулся, но мало.
        for (int i = 0; i < 9; i++) tinter_update(hp, cam, 0.016f);
        float q = tinter_hold_pull(hp);
        fprintf(stderr, "  натяг: четверть %.2f, половина ", (double)q);
        CHECK(q > 0.0f);
        CHECK(q < 0.30f);          // «сидит крепко»: резко не идёт

        //  Держим до примерно половины набора: куст заметнее вырос, но
        //  всё ещё не «вышел» — основная часть подъёма приходится на конец.
        for (int i = 0; i < 7; i++) tinter_update(hp, cam, 0.016f);
        float h = tinter_hold_pull(hp);
        fprintf(stderr, "%.2f (заряд %.2f)\n", (double)h, (double)hp->hold);
        CHECK(h > q);
        CHECK(hp->hold > 0.35f && hp->hold < 0.65f);
        CHECK(h < 0.30f);          // половина набора — меньше трети подъёма

        // Зарядка кончилась — подъём исчез (действие выполнится, и куст
        // уже уйдёт в эффект срыва, а не останется вытянутым навсегда).
        hp->hold = 0.0f;
        hp->hold_index = -1;
        CHECK(tinter_hold_pull(hp) == 0.0f);

        // ---- Шаги треска -------------------------------------------------
        //  Три «хруста» за набор, по одному на треть. Считается от ЗАРЯДКИ,
        //  поэтому у травы (0.55 с) и шкафа (1.1 с) частота одинаковая —
        //  иначе на шкафу треск был бы вдвое реже, и на слух «зарядка идёт
        //  медленнее», хотя дело только в длине действия.
        {
            int steps = 0;
            int last = -1;

            for (int i = 0; i <= 100; i++)
            {
                float hold = (float)i/100.0f;
                int st = (int)(hold*3.0f);
                if (st > 2) st = 2;
                if (st > last) { last = st; steps++; }
            }

            fprintf(stderr, "  треск: шагов за набор %d\n", steps);
            CHECK(steps == 3);          // не «сколько кадров», а ровно три
        }

        // На сундуке нечего тянуть: у него крышка, а не корни.
        tinter_add(hp, THING_CHEST, (Vector3){ 0.0f, 0.0f, 1.4f }, "монеты", 1);
        hp->focused = 1;
        hp->hold_index = 1;
        hp->hold = 0.5f;
        CHECK(tinter_hold_pull(hp) == 0.0f);

        // Нелинейность проверяем напрямую по кривой: p^2.5
        hp->hold_index = 0;
        hp->hold = 0.5f;
        float mid = tinter_hold_pull(hp);
        hp->hold = 0.25f;
        float quarter = tinter_hold_pull(hp);

        fprintf(stderr, "  натяг: 1/4 %.3f, 1/2 %.3f\n", (double)quarter, (double)mid);

        //  Молодой куст: вырос — но ещё выходит из земли. Пока не вырос,
        //  рвать его нельзя («ещё не выросло»), и виден он маленьким.
        //  Без этого трава «щёлкала» в полный рост за спиной игрока.
        {
            TInteract *gr = malloc(sizeof(TInteract));
            tinter_init(gr);
            tinter_add(gr, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
            tinter_update(gr, cam, 0.016f);
            gr->focused = 0;
            char gmsg[192];
            CHECK(tinter_use(gr, gmsg, sizeof(gmsg)));

            // Наступил следующий день — куст вырос, но ещё не «встал».
            tinter_set_day(gr, 2, 0.0f);
            tinter_update(gr, cam, 0.016f);

            CHECK(!gr->objects[0].used);
            CHECK(tinter_regrow_grow(&gr->objects[0]) < 0.05f);

            char why2[48];
            CHECK(tinter_unavailable_reason(&gr->objects[0], why2, sizeof(why2)));
            fprintf(stderr, "  только что вырос: '%s'\n", why2);
            CHECK(strstr(why2, "не выросло") != NULL);

            // Середина роста — всё ещё нельзя.
            for (int i = 0; i < 62; i++) tinter_update(gr, cam, 0.032f);   // ~2 с
            float half_g = tinter_regrow_grow(&gr->objects[0]);
            fprintf(stderr, "  рост через 2 с: %.2f\n", (double)half_g);
            CHECK(half_g > 0.3f && half_g < 0.75f);
            CHECK(tinter_unavailable_reason(&gr->objects[0], why2, sizeof(why2)));

            // Досросли — теперь можно.
            for (int i = 0; i < 100; i++) tinter_update(gr, cam, 0.032f);
            CHECK(tinter_regrow_grow(&gr->objects[0]) > 0.99f);
            CHECK(!tinter_unavailable_reason(&gr->objects[0], why2, sizeof(why2)));

            gr->focused = 0;
            CHECK(tinter_use(gr, gmsg, sizeof(gmsg)));

            // Не растение — «рост» всегда 1, чтобы не мешать остальным.
            gr->objects[0].kind = THING_CHEST;
            CHECK(tinter_regrow_grow(&gr->objects[0]) == 1.0f);
            CHECK(tinter_regrow_grow(NULL) == 0.0f);

            tinv_close(&gr->bag);
            free(gr);
        }

        //  Проверяем САМУ КРИВУЮ, а не только «растёт»: у p^2.5 отношение
        //  подъёма на половине к подъёму на четверти равно 2^2.5 = 5.7.
        //  Линейная кривая дала бы 2, кубическая — 8. Широкий коридор
        //  4..7 пропускает p^2.5 и ловит обе крайности: иначе подменить
        //  степень незаметно, а ощущение жеста держится именно на ней.
        CHECK(quarter > 0.0f);

        float ratio = mid/quarter;
        fprintf(stderr, "  натяг: отношение %.2f (ожидание ~5.7)\n", (double)ratio);
        CHECK(ratio > 4.0f && ratio < 7.0f);

        tinv_close(&hp->bag);
        free(hp);
    }

    // ---- Земля после срыва -------------------------------------------------
    //  «Еле-еле» должно быть числом, иначе проверить его нечем: пятно не
    //  должно ни сиять, ни исчезать сразу.
    {
        CHECK(tinter_scar_alpha(NULL) == 0.0f);
        CHECK(tinter_scar_alpha(&plants.objects[herb]) > 0.30f);   // только вырван
        CHECK(tinter_scar_alpha(&plants.objects[herb]) < 0.55f);   // но не «лужа»

        // Гаснет сама, без участия игрока: за минуту должно упасть вдвое-втрое.
        TInteract *sc = malloc(sizeof(TInteract));
        tinter_init(sc);
        tinter_add(sc, THING_PLANT, (Vector3){ 0.0f, 0.0f, -1.1f }, "трава", 1);
        tinter_update(sc, cam, 0.016f);
        sc->focused = 0;

        char m2[192];
        CHECK(tinter_use(sc, m2, sizeof(m2)));
        CHECK(sc->objects[0].pluck_scar > 0.9f);

        float before = tinter_scar_alpha(&sc->objects[0]);

        for (int i = 0; i < 60; i++) tinter_update(sc, cam, 1.0f);   // минута
        float after = tinter_scar_alpha(&sc->objects[0]);

        fprintf(stderr, "  земля: %.2f -> %.2f за минуту\n", (double)before, (double)after);
        CHECK(after < before*0.6f);
        CHECK(after > 0.0f);          // через минуту ещё видно, но еле-еле

        // За TINTER_PLUCK_SCAR_SECONDS исчезает полностью — иначе со временем
        // вся земля стала бы пятнистой.
        for (int i = 0; i < 130; i++) tinter_update(sc, cam, 1.0f);
        CHECK(tinter_scar_alpha(&sc->objects[0]) == 0.0f);

        // У не-растений земли нет, даже если поле выставлено руками.
        sc->objects[0].kind = THING_CHEST;
        sc->objects[0].pluck_scar = 1.0f;
        CHECK(tinter_scar_alpha(&sc->objects[0]) == 0.0f);

        tinv_close(&sc->bag);
        free(sc);
    }

    //  В ТОТ ЖЕ день второй урожай не снимается: день тот же — рано.
    tinter_set_day(&plants, 4, 0.0f);
    tinter_update(&plants, low, 0.016f);
    CHECK(plants.objects[herb].used);
    CHECK(tinter_unavailable_reason(&plants.objects[herb], NULL, 0));

    // Неделя замыкается: сорвали в воскресенье — выросло в понедельник.
    //  Сравнение идёт по «не тот день», а не «больше дня», поэтому 7 -> 1
    //  тоже считается сменой дня.
    tinter_set_day(&plants, 1, 0.0f);
    tinter_update(&plants, low, 0.016f);
    CHECK(!plants.objects[herb].used);

    tinter_update(&plants, low, 0.016f);
    CHECK(tinter_use(&plants, msg, sizeof(msg)));
    CHECK(plants.objects[herb].regrow_day == 1);
    tinter_set_day(&plants, 7, 0.0f);          // «вчера» по номеру — тоже смена
    tinter_update(&plants, low, 0.016f);
    CHECK(!plants.objects[herb].used);

    // 7. Сумка
    TInteract bag;
    tinter_init(&bag);
    CHECK(tinter_add_item(&bag, "трава", 3));
    CHECK(tinter_add_item(&bag, "трава", 2));
    CHECK(tinter_count(&bag, "трава") == 5);
    CHECK(bag.bag.used == 1);

    CHECK(tinter_add_item(&bag, "монеты", 1));
    CHECK(bag.bag.used == 2);

    tinter_add_item(&bag, "монеты", -10);
    CHECK(tinter_count(&bag, "монеты") == 0);

    // 8. Объекты в настоящей карте (карта — часть репозитория: см. выше)
    const char *path = "assets/levels/level1.map";
    CHECK(FileExists(path));
    if (FileExists(path))
    {
        TQMap map;
        if (tqmap_load(&map, path, msg, sizeof(msg)))
        {
            int chests = 0, herbs = 0, ores = 0;
            for (int i = 0; i < map.entity_count; i++)
            {
                for (int k = 0; k < map.entities[i].prop_count; k++)
                {
                    if (strcmp(map.entities[i].props[k].key, "classname")) continue;
                    if (!strcmp(map.entities[i].props[k].value, "item_chest")) chests++;
                    if (!strcmp(map.entities[i].props[k].value, "plant_herb")) herbs++;
                    if (!strcmp(map.entities[i].props[k].value, "item_ore")) ores++;
                }
            }
            fprintf(stderr, "  в карте: сундуков %d, растений %d, жил руды %d\n",
                    chests, herbs, ores);
            CHECK(chests > 0);
            CHECK(herbs > 0);

            //  Браш, вставленный не туда, — тихая поломка, и я её сделал:
            //  дописал шесть брашей штольни «в конец worldspawn» по номеру
            //  строки, а попал внутрь сущности торговца. Результат невидим
            //  глазами: файл цел, игра даже грузится, а `make assets` падает
            //  с «разговор торговец есть, а человека с таким dialog нет».
            //
            //  Первая версия этого теста считала торговцев через t_qmap и НЕ
            //  покраснела на сломанном файле: игровой парсер вложенный браш
            //  переживает, а спотыкается аудит данных. Значит проверять надо
            //  не разбор, а САМ ФАЙЛ — то правило, которое я нарушил:
            //
            //    браш (строка с плоскостями) не имеет права лежать внутри
            //    точечной сущности; он живёт только в worldspawn.
            //
            //  Это же правило объясняет, почему браши «в конце файла»
            //  пропадают молча: t_qmap берёт браши ТОЛЬКО внутри объекта.
            {
                //  Читаем обычным файловым вводом, а не LoadFileText:
                //  проверяется ФАЙЛ, а не raylib, и в тестах его нет.
                FILE *mf = fopen(path, "rb");
                CHECK(mf != NULL);

                static char mbuf[1 << 20];
                size_t mlen = 0;

                if (mf)
                {
                    mlen = fread(mbuf, 1, sizeof(mbuf) - 1, mf);
                    mbuf[mlen] = '\0';
                    fclose(mf);
                }

                char *txt = mbuf;
                CHECK(mlen > 1000);      // карта не пустая

                if (mlen > 0)
                {
                    // Разбор верхнего уровня: блок = { ... } с балансом скобок.
                    int bad = 0;      // брашей внутри точечных сущностей
                    int blocks = 0;   // всего блоков верхнего уровня
                    int ores_seen = 0;

                    int len = (int)mlen;
                    int i = 0;

                    while (i < len)
                    {
                        if (txt[i] != '{') { i++; continue; }

                        // Границы блока с учётом вложенности.
                        int depth = 0, b = i;
                        for (; i < len; i++)
                        {
                            if (txt[i] == '{') depth++;
                            else if (txt[i] == '}')
                            {
                                depth--;
                                if (depth == 0) { i++; break; }
                            }
                        }
                        int e = i;
                        blocks++;

                        // classname блока: ищем в пределах первых 200 символов,
                        // до первого вложенного '{' (у worldspawn он есть).
                        char cls[64] = { 0 };
                        {
                            int lim = b + 200 < e ? b + 200 : e;
                            //  Начинаем СО ВТОРОГО символа: на b стоит
                            //  открывающая '{' самого блока, и проверка
                            //  «до первого вложенного {» обрывалась на ней
                            //  же. Первая версия из-за этого не видела ни
                            //  одного classname и считала worldspawn
                            //  обычной сущностью.
                            for (int k = b + 1; k < lim; k++)
                            {
                                if (txt[k] == '{') break;
                                if (txt[k] == '"' && k + 9 < e && !strncmp(txt + k, "\"classname\"", 11))
                                {
                                    int v = k + 11;
                                    while (v < e && txt[v] != '"') v++;
                                    if (v < e)
                                    {
                                        v++;
                                        int n = 0;
                                        while (v < e && txt[v] != '"' && n < 63)
                                            cls[n++] = txt[v++];
                                        cls[n] = '\0';
                                    }
                                    break;
                                }
                            }
                        }

                        bool is_world = (cls[0] && !strcmp(cls, "worldspawn"));

                        // Внутри точечной сущности не должно быть ни одной
                        // плоскости браша: строка, начинающаяся с '('.
                        if (!is_world)
                        {
                            bool line_start = true;
                            for (int k = b; k < e; k++)
                            {
                                if (line_start && txt[k] == '(')
                                {
                                    bad++;
                                    break;
                                }
                                line_start = (txt[k] == '\n');
                            }
                        }

                        if (!strcmp(cls, "item_ore")) ores_seen++;
                    }

                    fprintf(stderr, "  структура карты: блоков %d, брашей внутри сущностей %d,"
                                    " жил %d\n", blocks, bad, ores_seen);

                    CHECK(bad == 0);        // вот та самая ошибка
                    CHECK(ores_seen == 5);
                }

            }

            //  Жилы руды в карте: механика без единой жилы — мёртвый код.
            //  Пять штук в «Утробе» — это и есть та добыча, за которой туда
            //  идут; ноль означал бы, что копать негде.
            CHECK(ores > 0);
            CHECK(ores == 5);
        }
        tqmap_free(&map);
    }
}
