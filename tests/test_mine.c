// =============================================================================
//  tests/test_mine.c — добыча руды: кирка, жила, удар через рамку
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Добыча руды: кирка, удары, что выпадает ---------------------------------
//  Механика новая, и всё в ней — числа: сколько держит жила, сколько кирка,
//  что происходит, когда ломается инструмент. Это проверяется без GPU, и
//  именно это игрок почувствует руками: «руда не бесконечна, кирка тоже».
void test_mine(void)
{
    fprintf(stderr, "\n[добыча: кирка и жила]\n");

    // ---- 1. Полная жила и полная кирка ----------------------------------
    {
        TMine m; TPick p;
        tmine_init(&m);
        tpick_init(&p);

        CHECK(m.vein_hp == TMINE_VEIN_HP);
        CHECK(p.hp == TMINE_PICK_HP);
        CHECK(!m.vein_spent);
        CHECK(tmine_can_mine(&p));
        CHECK(tmine_vein_left(&m) == TMINE_VEIN_HP);
    }

    // ---- 2. Жила вырабатывается ровно за TMINE_VEIN_HP ударов -----------
    {
        TMine m; TPick p;
        tmine_init(&m);
        tpick_init(&p);

        int hits = 0;
        TMineResult r = TMINE_HIT_NOTHING;

        for (int i = 0; i < TMINE_VEIN_HP; i++)
        {
            r = tmine_strike(&m, &p);
            hits++;

            if (i < TMINE_VEIN_HP - 1) CHECK(r == TMINE_HIT_ORE);
        }

        fprintf(stderr, "  жила: %d ударов, последний — %s\n", hits,
                r == TMINE_HIT_VEIN_EMPTY ? "руда" : "НЕ РУДА");

        CHECK(r == TMINE_HIT_VEIN_EMPTY);
        CHECK(m.vein_spent);
        CHECK(tmine_vein_left(&m) == 0);

        // Кирка потратилась на столько же ударов.
        CHECK(p.hp == TMINE_PICK_HP - TMINE_VEIN_HP);

        // Выработанную жилу не бьют: удара нет, счётчики не меняются.
        int pick_before = p.hp;
        CHECK(tmine_strike(&m, &p) == TMINE_HIT_NOTHING);
        CHECK(p.hp == pick_before);
    }

    // ---- 3. Кирка ломается и НЕ отдаёт руду ------------------------------
    //  Это главное правило экономики: последний удар сломанной киркой не
    //  приносит добычи. Иначе «кирка сломалась» было бы безобидным.
    {
        TMine m; TPick p;
        tmine_init(&m);
        tpick_init(&p);

        // Ставим кирку на 1 удар: следующая её сломает.
        p.hp = 1;

        TMineResult r = tmine_strike(&m, &p);

        fprintf(stderr, "  кирка на 1 удар: %s\n",
                r == TMINE_HIT_PICK_BROKE ? "сломалась" : "НЕ СЛОМАЛАСЬ");

        CHECK(r == TMINE_HIT_PICK_BROKE);
        CHECK(p.hp == 0);
        CHECK(!tmine_can_mine(&p));

        // Жила при этом цела: руда не ушла, и её ещё можно добыть другой
        // киркой.
        CHECK(!m.vein_spent);
        CHECK(tmine_vein_left(&m) == TMINE_VEIN_HP - 1);

        // Сломанной киркой больше ничего не выбить, и второй раз она не
        // «ломается» — просто удара нет.
        CHECK(tmine_strike(&m, &p) == TMINE_HIT_NOTHING);
        CHECK(m.vein_hp == TMINE_VEIN_HP - 1);
    }

    // ---- 4. Порядок: кирка ломается раньше, чем отдаётся руда -----------
    //  Если жила и кирка кончаются одним ударом, игрок остаётся ни с чем.
    {
        TMine m; TPick p;
        tmine_init(&m);
        tpick_init(&p);

        m.vein_hp = 1;
        p.hp = 1;

        CHECK(tmine_strike(&m, &p) == TMINE_HIT_PICK_BROKE);
        CHECK(m.vein_hp == 0);
        CHECK(!m.vein_spent);          // руда не выдана

        // И повторный удар ничего не меняет: кирки нет.
        CHECK(tmine_strike(&m, &p) == TMINE_HIT_NOTHING);
    }

    // ---- 5. Кирка ОДНА на игрока, а не на жилу ---------------------------
    //  Ловушка, в которую я уже попал: пока износ лежал внутри жилы, каждая
    //  куча руды давала свежие 20 ударов, и «кирка ломается» было фикцией.
    //  Проверка: износ ОДНОЙ кирки переживает смену жилы.
    {
        TMine a, b; TPick p;
        tmine_init(&a);
        tmine_init(&b);
        tpick_init(&p);

        p.hp = TMINE_VEIN_HP + 1;      // ровно на первую жилу и один удар

        int struck = 0;
        for (int i = 0; i < TMINE_VEIN_HP; i++) { tmine_strike(&a, &p); struck++; }

        // Первая жила выработана, кирка почти кончилась — И ЭТО ВИДНО.
        CHECK(a.vein_spent);
        CHECK(p.hp == 1);

        // Один удар по ВТОРОЙ жиле ломает ту же самую кирку, и руда не падает.
        TMineResult r = tmine_strike(&b, &p);
        struck++;

        fprintf(stderr, "  одна кирка на две жилы: %d ударов, кирка %d/%d\n",
                struck, p.hp, TMINE_VEIN_HP + 1);

        CHECK(r == TMINE_HIT_PICK_BROKE);
        CHECK(p.hp == 0);
        CHECK(!b.vein_spent);          // вторая жила осталась стоять
    }

    // ---- 6. Подписи для рамки: «выработано», а не «пусто» ---------------
    {
        TMine m; TPick p;
        tmine_init(&m);
        tpick_init(&p);

        char buf[48];

        tmine_vein_text(&m, buf, sizeof(buf));
        CHECK(strcmp(buf, "жила 6/6") == 0);

        tmine_pick_text(&p, buf, sizeof(buf));
        CHECK(strcmp(buf, "кирка 20/20") == 0);

        for (int i = 0; i < TMINE_VEIN_HP; i++) tmine_strike(&m, &p);

        tmine_vein_text(&m, buf, sizeof(buf));
        fprintf(stderr, "  после выработки: «%s»\n", buf);
        CHECK(strcmp(buf, "выработано") == 0);
        CHECK(strstr(buf, "пусто") == NULL);    // это слово занято сундуком

        p.hp = 1;
        tmine_strike(&m, &p);           // жила уже выработана — кирка цела
        CHECK(p.hp == 1);

        TMine m2; TPick p2;
        tmine_init(&m2);
        tpick_init(&p2);
        p2.hp = 1;
        tmine_strike(&m2, &p2);

        tmine_pick_text(&p2, buf, sizeof(buf));
        CHECK(strcmp(buf, "кирка сломана") == 0);
    }

    // ---- 7. Кривые аргументы не роняют ----------------------------------
    {
        CHECK(tmine_strike(NULL, NULL) == TMINE_HIT_NOTHING);
        CHECK(!tmine_can_mine(NULL));
        CHECK(tmine_vein_left(NULL) == 0);
        CHECK(tmine_vein_text(NULL, NULL, 0) == 0);
        CHECK(tmine_pick_text(NULL, NULL, 0) == 0);

        TMine m; TPick p;
        tmine_init(&m);
        tpick_init(&p);
        tmine_init(NULL);
        tpick_init(NULL);
        CHECK(tmine_strike(&m, NULL) == TMINE_HIT_NOTHING);
    }
}

// --- Добыча через рамку: удар, сумка, отказы --------------------------------
//  t_mine.c проверяет числа. Здесь проверяется СВЯЗКА: нажал E — у жилы стало
//  меньше, из сумки ничего не убыло, руда пришла только на последнем ударе,
//  а отказ называет причину, по которой игрок пойдёт (или не пойдёт) дальше.
void test_mine_interact(void)
{
    fprintf(stderr, "\n[добыча через рамку: E по жиле]\n");

    TInteract *in = malloc(sizeof(TInteract));
    tinter_init(in);

    //  Свежий игрок приходит БЕЗ кирки: инструмент лежит в мире (сундук
    //  в штольне), а не выдаётся на старте. Раньше прочность была полной
    //  при пустой сумке, и руда билась «несуществующей» киркой.
    CHECK(in->pick.hp == 0);
    CHECK(!tmine_can_mine(&in->pick));

    //  Кирка в сумке: без неё жила не бьётся, и весь блок ниже проверял бы
    //  отказ вместо удара.
    CHECK(tinter_add_item(in, "кирка", 1));
    CHECK(tinter_count(in, "кирка") == 1);

    int idx = tinter_add(in, THING_ORE, (Vector3){ 0.0f, 0.0f, -1.4f }, "железо", 3);
    CHECK(idx == 0);

    TInterObject *o = &in->objects[idx];

    // ---- 1. Жила пришла полная, кирка у игрока целая ---------------------
    CHECK(o->mine.vein_hp == TMINE_VEIN_HP);
    CHECK(!o->mine.vein_spent);
    CHECK(in->pick.hp == TMINE_PICK_HP);

    // Держать надо дольше, чем куст: удар — работа, а не «дёрнул».
    CHECK(tinter_hold_time(THING_ORE, false) == TINTER_HOLD_ORE);
    CHECK(TINTER_HOLD_ORE > TINTER_HOLD_PLANT);

    // ---- 2. Подсказка обещает удар, панель показывает обе прочности ------
    char act[96];
    tinter_frame_action_text_pick(o, &in->pick, act, sizeof(act));
    fprintf(stderr, "  на рамке: '%s'\n", act);
    CHECK(strstr(act, "[E]") != NULL);
    CHECK(strstr(act, "кирк") != NULL);

    char st[64];
    tinter_status_text_pick(o, TINTER_COVER_NONE, &in->pick, st, sizeof(st));
    fprintf(stderr, "  на панели: '%s'\n", st);
    CHECK(strstr(st, "жила") != NULL);
    CHECK(strstr(st, "кирка") != NULL);

    // ---- 3. Пять ударов: руды в сумке НЕТ, жила тает --------------------
    for (int i = 0; i < TMINE_VEIN_HP - 1; i++)
    {
        in->focused = idx;
        char msg[192];
        bool ok = false, deny = false;
        tinter_use_ex(in, msg, sizeof(msg), &ok, &deny);
        CHECK(ok);
        CHECK(!deny);
        CHECK(in->last_mine_hit == (int)TMINE_HIT_ORE);
        CHECK(tinter_count(in, "железо") == 0);   // руда ещё не падала
    }

    CHECK(o->mine.vein_hp == 1);

    // ---- 4. Шестой удар — руда ------------------------------------------
    {
        in->focused = idx;
        char msg[192];
        bool ok = false, deny = false;
        tinter_use_ex(in, msg, sizeof(msg), &ok, &deny);

        fprintf(stderr, "  шестой удар: '%s' (взято %d, слотов %d)\n", msg,
                tinter_count(in, "железо"), in->bag.used);

        CHECK(ok);
        CHECK(in->last_mine_hit == (int)TMINE_HIT_VEIN_EMPTY);
        CHECK(tinter_count(in, "железо") == TMINE_ORE_PER_VEIN);
        CHECK(o->mine.vein_spent);
    }

    // ---- 5. По выработанной жиле — отказ «выработано» -------------------
    {
        char why[48];
        CHECK(tinter_unavailable_reason_pick(o, &in->pick, why, sizeof(why)));
        CHECK(!strcmp(why, "выработано"));

        tinter_frame_action_text_pick(o, &in->pick, act, sizeof(act));
        CHECK(strstr(act, "[E]") == NULL);       // не обещаем нажатие

        in->focused = idx;
        char msg[192];
        bool ok = true, deny = false;
        tinter_use_ex(in, msg, sizeof(msg), &ok, &deny);
        CHECK(!ok);
        CHECK(deny);
        CHECK(tinter_count(in, "железо") == TMINE_ORE_PER_VEIN);  // не накапало
    }

    // ---- 6. Сломанная кирка: причина называется, руда не падает ---------
    {
        int fresh = tinter_add(in, THING_ORE, (Vector3){ 0.0f, 0.0f, 1.4f }, "железо", 3);
        CHECK(fresh == 1);

        in->pick.hp = 0;

        char why[48];
        CHECK(tinter_unavailable_reason_pick(&in->objects[fresh], &in->pick, why, sizeof(why)));
        fprintf(stderr, "  со сломанной киркой: '%s'\n", why);
        CHECK(!strcmp(why, "кирка сломана"));

        tinter_frame_action_text_pick(&in->objects[fresh], &in->pick, act, sizeof(act));
        CHECK(strstr(act, "[E]") == NULL);

        in->focused = fresh;
        char msg[192];
        bool ok = true, deny = false;
        tinter_use_ex(in, msg, sizeof(msg), &ok, &deny);
        CHECK(!ok);
        CHECK(deny);
        CHECK(!in->objects[fresh].mine.vein_spent);
        CHECK(in->objects[fresh].mine.vein_hp == TMINE_VEIN_HP);  // жила цела
    }

    // ---- 7. Выработано ВАЖНЕЕ сломанной кирки ---------------------------
    //  Если жила пуста И кирка сломана, отправлять за инструментом нельзя:
    //  он не нужен, идти некуда.
    {
        TInterObject *dead = &in->objects[0];
        char why[48];
        CHECK(dead->mine.vein_spent);
        CHECK(tinter_unavailable_reason_pick(dead, &in->pick, why, sizeof(why)));
        CHECK(!strcmp(why, "выработано"));
    }

    // ---- 8. Сломалась — кирки в сумке больше нет ------------------------
    //  Иначе «износ» был бы числом на панели, а не ценой: игрок махал бы
    //  сломанной киркой, которой нет.
    {
        int third = tinter_add(in, THING_ORE, (Vector3){ 0.0f, 0.0f, 2.4f }, "железо", 3);
        CHECK(third == 2);

        //  Выкидываем все кирки, что накопились в предыдущих блоках: здесь
        //  нужна РОВНО одна, чтобы «сломалась — выбыла» было видно.
        tinter_add_item(in, "кирка", -tinter_count(in, "кирка"));
        CHECK(tinter_count(in, "кирка") == 0);

        tinter_add_item(in, "кирка", 1);        // новая, целая
        CHECK(in->pick.hp == TMINE_PICK_HP);

        in->pick.hp = 1;                        // последний удар
        in->focused = third;

        //  Сколько руды было ДО слома: после слома должно остаться столько же.
        int ore_before = tinter_count(in, "железо");

        char msg[192];
        bool ok = true, deny = false;
        tinter_use_ex(in, msg, sizeof(msg), &ok, &deny);

        fprintf(stderr, "  слом: '%s', кирок в сумке %d, кирка %d\n",
                msg, tinter_count(in, "кирка"), in->pick.hp);

        CHECK(!ok && deny);
        CHECK(in->last_mine_hit == (int)TMINE_HIT_PICK_BROKE);
        CHECK(tinter_count(in, "кирка") == 0);          // вещь выбыла
        CHECK(in->pick.hp == 0);
        CHECK(!in->objects[third].mine.vein_spent);     // руда не упала
        CHECK(tinter_count(in, "железо") == ore_before); // и в сумку не пришла

        // Взяли запасную — она целая и сразу в руках.
        CHECK(tinter_add_item(in, "кирка", 1));
        CHECK(in->pick.hp == TMINE_PICK_HP);
        CHECK(tinter_count(in, "кирка") == 1);
    }

    tinv_close(&in->bag);
    free(in);
}
