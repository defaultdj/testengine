// =============================================================================
//  tests/test_story.c — задания и диалоги, включая файл assets/dialogs/
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Задания -----------------------------------------------------------------
void test_quests(void)
{
    fprintf(stderr, "\n[задания]\n");

    TQuests q;
    TInteract bag;

    tquests_init(&q);
    tinter_init(&bag);

    CHECK(q.count == 0);
    CHECK(tquests_tracked(&q) == NULL);

    TQuest *quest = tquests_add(&q, "травница", "Травница просит три пучка",
                                "трава", 3, "монеты", 15);
    CHECK(quest != NULL);
    CHECK(q.count == 1);
    CHECK(quest->state == TQUEST_NONE);

    // Повторное добавление не плодит дубли
    tquests_add(&q, "травница", "другое название", "трава", 3, "монеты", 15);
    CHECK(q.count == 1);
    CHECK(!strcmp(tquests_find(&q, "травница")->title, "Травница просит три пучка"));

    // Нельзя сдать то, что не взято
    CHECK(!tquests_turn_in(&q, "травница", &bag));

    CHECK(tquests_start(&q, "травница"));
    CHECK(quest->state == TQUEST_ACTIVE);

    tinter_add_item(&bag, "трава", 2);
    tquests_refresh(&q, &bag);
    CHECK(quest->state == TQUEST_ACTIVE);
    CHECK(tquests_tracked(&q) == quest);

    // Не хватает — сдача не проходит
    CHECK(!tquests_turn_in(&q, "травница", &bag));

    tinter_add_item(&bag, "трава", 1);
    tquests_refresh(&q, &bag);
    CHECK(quest->state == TQUEST_READY);
    fprintf(stderr, "  задание: %s (%d/%d)\n",
            tquests_state_name(quest->state),
            tquests_have(quest, &bag), quest->need);

    // Сдача: траву забрали, монеты дали
    CHECK(tquests_turn_in(&q, "травница", &bag));
    CHECK(quest->state == TQUEST_DONE);
    CHECK(tinter_count(&bag, "трава") == 0);
    CHECK(bag.bag.money == 15);      // награда деньгами идёт в кошелёк

    // Повторно сдать нельзя, награда не дублируется
    CHECK(!tquests_turn_in(&q, "травница", &bag));
    CHECK(bag.bag.money == 15);      // награда деньгами идёт в кошелёк

    // Сданное задание больше не висит на экране
    CHECK(tquests_tracked(&q) == NULL);

    // Неизвестное задание
    CHECK(!tquests_start(&q, "нет такого"));
    CHECK(tquests_find(&q, "нет такого") == NULL);
}

// --- Диалоги ------------------------------------------------------------------
void test_dialogs(void)
{
    fprintf(stderr, "\n[диалоги]\n");

    const char *path = "assets/dialogs/npc.txt";

    // Файл диалогов лежит в архиве рядом с тестами, поэтому его отсутствие —
    // это НЕ «нечего проверять», а поломка: раньше здесь стоял молчаливый
    // return, и тест зелёным проходил на пустом месте.
    CHECK(FileExists(path));
    if (!FileExists(path))
    {
        fprintf(stderr, "  НЕТ %s — проверять нечего, это провал\n", path);
        return;
    }

    TDialogBank *bank = malloc(sizeof(TDialogBank));
    TQuests *q = malloc(sizeof(TQuests));
    TInteract *bag = malloc(sizeof(TInteract));
    TDialogState *st = malloc(sizeof(TDialogState));

    char err[256];
    CHECK(tdialog_load(bank, path, err, sizeof(err)));
    fprintf(stderr, "  шагов: %d, говорящих: %d\n", bank->page_count, bank->npc_count);

    CHECK(bank->page_count > 0);
    CHECK(bank->npc_count >= 1);
    CHECK(!strcmp(tdialog_npc_display(bank, "травница"), "Травница"));

    tquests_init(q);
    tinter_init(bag);
    tquests_add(q, "травница", "Травница просит три пучка травы",
                "трава", 3, "монеты", 15);
    tdialog_init(st);

    // Кто говорит и что говорит — прочиталось
    const TDialogPage *first = NULL;
    for (int i = 0; i < bank->page_count; i++)
        if (!strcmp(bank->pages[i].page_id, "начать") && !strcmp(bank->pages[i].owner, "травница"))
        { first = &bank->pages[i]; break; }
    CHECK(first != NULL);
    CHECK(first->text[0] != '\0');
    CHECK(first->choice_count == 3);

    // Открываем разговор так же, как это делает игра при нажатии E
    CHECK(tdialog_open(st, bank, "Травница", "начать"));
    CHECK(st->open);
    CHECK(tdialog_visible_choices(st, q) == 3);

    char msg[192];

    // Ответ 2 — «Хорошо, принесу»: берёт задание
    tdialog_choose(st, 2, q, bag, msg, sizeof(msg));
    CHECK(tquests_find(q, "травница")->state == TQUEST_ACTIVE);
    CHECK(!strcmp(msg, "новое задание: Травница просит три пучка травы"));
    fprintf(stderr, "  после ответа 2: %s\n", msg);

    // Разговор ушёл на шаг «взял»
    CHECK(st->open);
    CHECK(!strcmp(bank->pages[st->page].speaker, "взял"));

    // Ответ 1 — «Уже иду», закрывает разговор
    tdialog_choose(st, 1, q, bag, msg, sizeof(msg));
    CHECK(!st->open);

    // --- Второй заход: травы нет, ответа «сдать» не видно -------------------
    CHECK(tdialog_open(st, bank, "Травница", "собрал"));
    CHECK(tdialog_visible_choices(st, q) == 1);   // только «Подожди»
    fprintf(stderr, "  ответов в «собрал» без травы: %d\n",
            tdialog_visible_choices(st, q));
    tdialog_close(st);

    // --- Третий заход: травы хватает ---------------------------------------
    tinter_add_item(bag, "трава", 3);
    tquests_refresh(q, bag);
    CHECK(tquests_find(q, "травница")->state == TQUEST_READY);

    CHECK(tdialog_open(st, bank, "Травница", "собрал"));
    CHECK(tdialog_visible_choices(st, q) == 2);   // «Вот, держи» появился

    // Ответ 1 — «Вот, держи»: сдача + переход на «награда»
    tdialog_choose(st, 1, q, bag, msg, sizeof(msg));
    CHECK(tquests_find(q, "травница")->state == TQUEST_DONE);
    CHECK(tinter_count(bag, "трава") == 0);
    CHECK(bag->bag.money == 15);
    CHECK(!strcmp(msg, "получено: монеты ×15"));
    CHECK(!strcmp(bank->pages[st->page].page_id, "награда"));

    // «Спасибо» закрывает разговор
    tdialog_choose(st, 1, q, bag, msg, sizeof(msg));
    CHECK(!st->open);

    // --- Сданное задание открывает реплику «сдал» ---------------------------
    CHECK(tdialog_open(st, bank, "Травница", "сдал"));

    // E без ответов: шаг «сдал» имеет ответы, значит E ничего не закрывает
    CHECK(tdialog_visible_choices(st, q) == 2);
    tdialog_advance(st, q, bag, msg, sizeof(msg));
    CHECK(st->open);

    // --- Разговоры НЕ СЛИПАЮТСЯ ---------------------------------------------
    //  Раньше шаги были глобальными: «шаг начать» у торговца подменял
    //  «начать» у травницы (он объявлен в файле позже и находился первым
    //  при поиске с конца). Теперь у шага есть хозяин.
    {
        CHECK(tdialog_open_for(st, bank, "торговец", "Торговец", "начать"));
        CHECK(!strcmp(bank->pages[st->page].owner, "торговец"));

        // У торговца 3 ответа, у травницы в «начать» — другое число.
        int trade_choices = tdialog_visible_choices(st, q);
        tdialog_close(st);

        CHECK(tdialog_open_for(st, bank, "травница", "Травница", "начать"));
        CHECK(!strcmp(bank->pages[st->page].owner, "травница"));
        int herb_choices = tdialog_visible_choices(st, q);
        tdialog_close(st);

        CHECK(trade_choices != herb_choices);

        // Переход внутри разговора не уводит к чужому шагу с тем же id.
        CHECK(tdialog_open_for(st, bank, "торговец", "Торговец", "товар"));
        CHECK(!strcmp(bank->pages[st->page].owner, "торговец"));
        tdialog_choose(st, 1, q, bag, msg, sizeof(msg));
        CHECK(st->open);
        CHECK(!strcmp(bank->pages[st->page].owner, "торговец"));
        tdialog_close(st);

        // Шаг, которого у говорящего нет, — честный отказ, а не чужой
        // разговор: «товар» есть только у торговца.
        CHECK(!tdialog_open_for(st, bank, "робот", "Робот", "товар"));

        // --- Из разговора можно открыть прилавок --------------------------
        //  Ответ 1 в «товар» ведёт на «торговать», а там действие торговать.
        //  Разговор закрывается, флаг просит main.c открыть прилавок.
        CHECK(tdialog_open_for(st, bank, "торговец", "Торговец", "товар"));
        tdialog_choose(st, 1, q, bag, msg, sizeof(msg));
        CHECK(st->open);
        CHECK(!strcmp(bank->pages[st->page].page_id, "торговать"));
        CHECK(!st->want_trade);

        // На шаге «торговать» ответов нет, значит E (advance) выполняет
        // действие самой реплики — открыть прилавок и закрыть разговор.
        tdialog_advance(st, q, bag, msg, sizeof(msg));
        CHECK(!st->open);                                    // разговор закрыт
        CHECK(st->want_trade);                               // прилавок просят
        st->want_trade = false;
    }

    // Esc — закрыть
    tdialog_close(st);
    CHECK(!st->open);

    // ---- Магазин на живом диалоге: путь E -> разговор -> полки ----------
    //  Берём НАСТОЯЩИЙ assets/dialogs/npc.txt: раньше полки открывались
    //  прямо по E (ttrade_open), и до разговора дело не доходило — файл
    //  диалога у торговца был мёртвым грузом. Теперь единственный путь в
    //  магазин — шаг «торговать» внутри разговора.
    {
        TDialogBank *live = malloc(sizeof(TDialogBank));
        TQuests     *lq   = malloc(sizeof(TQuests));
        TInteract   *lbag = malloc(sizeof(TInteract));
        TDialogState *lst = malloc(sizeof(TDialogState));

        char lerr[256];
        CHECK(tdialog_load(live, "assets/dialogs/npc.txt", lerr, sizeof(lerr)));
        tquests_init(lq);
        tinter_init(lbag);

        // Торговец есть на карте (иначе прилавок некому открыть).
        tinter_add(lbag, THING_NPC, (Vector3){ 0.8f, 0.0f, 4.2f }, "", 0);
        snprintf(lbag->objects[0].shop, sizeof(lbag->objects[0].shop), "лавка");
        snprintf(lbag->objects[0].dialog, sizeof(lbag->objects[0].dialog), "торговец");
        snprintf(lbag->objects[0].name, sizeof(lbag->objects[0].name), "Торговец");

        // Нажали E у торговца: должен открыться РАЗГОВОР, а не прилавок.
        CHECK(tdialog_open_for(lst, live, "торговец", "Торговец", "начать"));
        CHECK(lst->open);
        CHECK(!lst->want_trade);      // полки сами не открываются

        // «Что почём?» -> «товар», «Покажи полки.» -> «торговать», E -> флаг.
        tdialog_choose(lst, 1, lq, lbag, msg, sizeof(msg));
        tdialog_choose(lst, 1, lq, lbag, msg, sizeof(msg));
        CHECK(!strcmp(live->pages[lst->page].page_id, "торговать"));
        tdialog_advance(lst, lq, lbag, msg, sizeof(msg));
        CHECK(lst->want_trade);       // вот теперь прилавок просят
        CHECK(!lst->open);

        // Хозяин разговора находится по id — по нему main.c и открывает
        // прилавок (open_trade_for_talker), когда прицел уже пуст.
        int found = -1;
        for (int i = 0; i < lbag->object_count; i++)
            if (!strcmp(lbag->objects[i].dialog, lst->owner)) found = i;
        CHECK(found == 0);

        // И у найденного действительно есть прилавок: без него
        // open_trade_for_talker открыл бы пустое окно.
        CHECK(lbag->objects[found].shop[0] != '\0');

        fprintf(stderr, "  магазин: E -> разговор '%s' -> прилавок\n", lst->owner);

        tinv_close(&lbag->bag);
        free(live); free(lq); free(lbag); free(lst);
    }

    // ---- Геометрия окна разговора -------------------------------------------
    //  Чистая функция без GPU: окно должно влезать на экран, а текст и
    //  ответы — в его тело. Раньше высота считалась по числу символов, и
    //  длинная реплика уезжала за край.
    {
        TDialogLayout L;
        const char *long_text =
            "Ну что, принёс траву? Мне нужна полынь, крапива и ещё немного "
            "белладонны, но с ней поосторожнее — она ядовитая. Принеси три пучка, "
            "и я дам тебе монет и бинтов на дорогу.";

        tdialog_layout(1280, 720, long_text, 3, &L);

        CHECK(L.win.body.width > 0.0f);
        CHECK(L.text.x >= L.win.body.x);
        CHECK(L.text.y >= L.win.body.y);
        CHECK(L.text.x + L.text.width <= L.win.body.x + L.win.body.width + 0.01f);
        CHECK(L.text.y + L.text.height <= L.win.body.y + L.win.body.height + 0.01f);
        CHECK(L.choice_count == 3);
        CHECK(L.choices[2].y + L.choices[2].height
              <= L.win.body.y + L.win.body.height + 0.01f);
        CHECK(L.win.frame.y >= 0.0f);
        CHECK(L.win.frame.y + L.win.frame.height <= 720.0f);

        // Мышь: попадание считается по тем же прямоугольникам, что видит
        // игрок. Иначе подсветка была бы на одной строке, а клик — на другой.
        CHECK(tdialog_choice_at(&L, (Vector2){ L.choices[1].x + 4.0f,
                                               L.choices[1].y + 4.0f }) == 1);
        CHECK(tdialog_choice_at(&L, (Vector2){ L.text.x + 4.0f,
                                               L.text.y + 4.0f }) == -1);
        CHECK(tdialog_choice_at(&L, (Vector2){ L.choices[0].x - 10.0f,
                                               L.choices[0].y }) == -1);

        // Закрытый разговор никуда не попадает.
        {
            TDialogState shut;
            tdialog_init(&shut);
            CHECK(tdialog_hit(&shut, q, 1280, 720,
                              (Vector2){ L.choices[0].x + 4.0f,
                                         L.choices[0].y + 4.0f }) == -1);
        }

        // Узкий экран: окно сжимается, но остаётся на экране.
        tdialog_layout(640, 480, long_text, 4, &L);
        CHECK(L.win.frame.x >= 0.0f);
        CHECK(L.win.frame.x + L.win.frame.width <= 640.0f);
        CHECK(L.choices[3].x + L.choices[3].width
              <= L.win.body.x + L.win.body.width + 0.01f);
    }

    // Шага, которого нет в файле, открыть нельзя
    CHECK(!tdialog_open(st, bank, "Травница", "такого шага нет"));

    free(bank);
    free(q);
    free(bag);
    free(st);
}

// --- Целостность файла диалогов -----------------------------------------------
//  Файл диалогов — данные, которые правят без сборки. Поэтому ошибки в нём
//  (ссылка на несуществующий шаг, шаг без текста, говорящий без «начать»)
//  не должны доезжать до игрока: разговор просто обрывается, и это выглядит
//  как «диалог сломался». Здесь читаем ТОТ ЖЕ файл, что и игра.
void test_dialogs_file(void)
{
    fprintf(stderr, "\n[файл диалогов]\n");

    const char *path = "assets/dialogs/npc.txt";

    // Файл есть всегда (лежит в архиве) — молчаливый пропуск здесь прятал
    // бы поломку данных за зелёным итогом.
    CHECK(FileExists(path));
    if (!FileExists(path))
    {
        fprintf(stderr, "  НЕТ %s — проверять нечего, это провал\n", path);
        return;
    }

    TDialogBank *bank = malloc(sizeof(TDialogBank));
    char err[256];
    CHECK(tdialog_load(bank, path, err, sizeof(err)));

    int broken = 0;

    for (int i = 0; i < bank->page_count; i++)
    {
        const TDialogPage *p = &bank->pages[i];

        // Шаг без текста и без перехода — тупик: игрок жмёт E, и ничего.
        if (!p->text[0] && !p->next[0] && p->action_count == 0 && p->choice_count == 0)
        {
            fprintf(stderr, "  тупик: %s/%s\n", p->owner, p->page_id);
            broken++;
        }

        bool found = !p->next[0];
        for (int j = 0; j < bank->page_count && !found; j++)
            if (!strcmp(bank->pages[j].owner, p->owner) &&
                !strcmp(bank->pages[j].page_id, p->next)) found = true;

        if (!found)
        {
            fprintf(stderr, "  «дальше» ведёт в никуда: %s/%s -> %s\n",
                    p->owner, p->page_id, p->next);
            broken++;
        }
    }

    CHECK(broken == 0);

    // У каждого говорящего есть точка входа «начать»: иначе E на нём
    // открывает разговор, которого нет.
    for (int n = 0; n < bank->npc_count; n++)
    {
        bool has_start = false;
        for (int i = 0; i < bank->page_count && !has_start; i++)
            if (!strcmp(bank->pages[i].owner, bank->npc_id[n]) &&
                !strcmp(bank->pages[i].page_id, "начать")) has_start = true;

        if (!has_start)
            fprintf(stderr, "  у говорящего «%s» нет шага «начать»\n", bank->npc_id[n]);

        CHECK(has_start);
    }

    fprintf(stderr, "  шагов %d, говорящих %d, ошибок %d\n",
            bank->page_count, bank->npc_count, broken);

    free(bank);
}
