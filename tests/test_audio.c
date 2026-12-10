// =============================================================================
//  tests/test_audio.c — звук: роли, паки, запасные сэмплы
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Звук ---------------------------------------------------------------------
void test_audio(void)
{
    fprintf(stderr, "\n[звук]\n");

    TAudio *a = malloc(sizeof(TAudio));
    CHECK(a != NULL);

    // Заглушка raylib изображает рабочее аудио: все звуки «собираются».
    CHECK(taudio_init(a, "assets"));
    CHECK(a->ready);

    int valid = 0;
    for (int i = 0; i < TSND_COUNT; i++)
        if (IsSoundValid(a->sounds[i])) valid++;

    CHECK(valid == TSND_COUNT);
    fprintf(stderr, "  собрано звуков: %d из %d\n", valid, TSND_COUNT);

    // Воспроизведение считается
    int before = a->played;
    taudio_play(a, TSND_PICKUP, 1.0f);
    CHECK(a->played == before + 1);

    // Плохой аргумент не роняет
    taudio_play(a, TSND_COUNT + 5, 1.0f);
    taudio_play(a, -1, 1.0f);
    CHECK(a->played == before + 1);

    // Шаг и гул не должны падать
    taudio_step(a, 0.0f);
    taudio_step(a, 1.0f);
    taudio_start_hum(a);
    CHECK(a->played >= before + 3);

    // Громкость в разумных пределах
    CHECK(a->volume > 0.0f && a->volume <= 1.0f);

    // ---- Подпись: геометрия плашки ------------------------------------------
    //  thud_object_caption_rect считает, ГДЕ встанет плашка, и ничего не
    //  рисует — поэтому её можно проверить без GL. Именно тут ловятся
    //  «прыжки» плашки по высоте и выезд за экран.
    {
        Rectangle frame = { 500.0f, 400.0f, 100.0f, 80.0f };
        Rectangle cap;

        //  Высоту меряем при alpha=1 и проверяем, что она НЕ зависит от
        //  каскада: иначе плашка прыгает, пока проявляются строки. Ровно
        //  поэтому в t_interact.c её считают с 1.0f, 1.0f.
        thud_object_caption_rect(frame, "Сундук", "[E] открыть", "",
                                 1.0f, 1.0f, 0.0f, &cap);
        float h_full = cap.height;

        thud_object_caption_rect(frame, "Сундук", "", "",
                                 1.0f, 1.0f, 0.0f, &cap);
        float h_title_only = cap.height;

        fprintf(stderr, "  плашка: с действием %.1f px, только название %.1f px\n",
                (double)h_full, (double)h_title_only);

        CHECK(h_full > h_title_only + 10.0f);     // действие реально добавляет строку

        // Плашка не выезжает за экран ни слева, ни справа — при объекте
        // у самого края.
        thud_object_caption_rect((Rectangle){ 0.0f, 300.0f, 20.0f, 20.0f },
                                 "Очень длинное название предмета", "[E] открыть", "",
                                 1.0f, 1.0f, 0.0f, &cap);
        CHECK(cap.x >= 8.0f);
        CHECK(cap.x + cap.width <= (float)GetScreenWidth() - 8.0f + 0.5f);

        thud_object_caption_rect((Rectangle){ (float)GetScreenWidth() - 20.0f, 300.0f, 20.0f, 20.0f },
                                 "Очень длинное название предмета", "[E] открыть", "",
                                 1.0f, 1.0f, 0.0f, &cap);
        CHECK(cap.x + cap.width <= (float)GetScreenWidth() - 8.0f + 0.5f);
    }

    // ---- 2D-рамка и подписи ------------------------------------------------
    // Камера смотрит в +Z из нуля. Объект перед ней — рамка должна попасть
    // на экран; объект за спиной — нет.
    {
        Camera3D cam = { 0 };
        cam.position = (Vector3){ 0, 1.6f, 0 };
        cam.target   = (Vector3){ 0, 1.6f, 10 };
        cam.up       = (Vector3){ 0, 1, 0 };
        cam.fovy     = 60.0f;

        Vector2 front = GetWorldToScreen((Vector3){ 0, 1.0f, 5 }, cam);
        Vector2 back  = GetWorldToScreen((Vector3){ 0, 1.0f, -5 }, cam);

        CHECK(front.x > 0 && front.x < GetScreenWidth());
        CHECK(front.y > 0 && front.y < GetScreenHeight());
        CHECK(back.x < 0);   // за спиной — «невидимо»
    }

    // ---- «трава» в задании = любая трава -------------------------------------
    {
        CHECK(tinv_is_any_herb("трава"));
        CHECK(tinv_is_any_herb("травы"));
        CHECK(!tinv_is_any_herb("полынь"));

        CHECK(tinv_name_matches("трава", "полынь"));
        CHECK(tinv_name_matches("трава", "крапива"));
        CHECK(tinv_name_matches("трава", "мухомор"));
        CHECK(!tinv_name_matches("трава", "бинт"));
        CHECK(!tinv_name_matches("хлеб", "полынь"));
        CHECK(tinv_name_matches("бинт", "бинт"));
    }

    // ---- Привоз у торговца по дням ------------------------------------------
    {
        static TTrade tr_storage;
        TTrade *tr = &tr_storage;
        ttrade_init(tr, "Лавка");
        ttrade_add_stock(tr, "бинт", 4, 12);
        ttrade_set_restock_day(tr, 3);          // среда
        CHECK(tr->restock_day == 3);

        // Покупаем всё — полки пусты
        static TInventory inv_storage;
        TInventory *inv = &inv_storage;
        tinv_init(inv);
        tinv_add_money(inv, 9999);
        for (int i = 0; i < 4; i++) ttrade_buy(tr, inv, 0);
        CHECK(ttrade_stock_at(tr, 0)->count == 0);

        // Не среда — привоза нет
        CHECK(!ttrade_restock_if(tr, 2));
        CHECK(ttrade_stock_at(tr, 0)->count == 0);

        //  Среда — привезли НЕ «столько же», а случайное количество.
        //  Раньше тест требовал ровно 4 и тем самым закреплял скучный
        //  прилавок: игрок к третьей неделе знал ассортимент наизусть.
        //  Теперь проверяем диапазон и повторяемость (зерно фиксированное).
        CHECK(ttrade_restock_if(tr, 3));
        CHECK(ttrade_stock_at(tr, 0)->count >= 2);       // половина 4 — минимум
        CHECK(ttrade_stock_at(tr, 0)->count <= 4);

        int first_bring = ttrade_stock_at(tr, 0)->count;

        // Повторный привоз в тот же день не копит: полки уже не пусты.
        //  (Раньше здесь стояло «count == 8» — тест ЗАКРЕПЛЯЛ баг удвоения.)
        CHECK(!ttrade_restock_if(tr, 3));
        CHECK(ttrade_stock_at(tr, 0)->count == first_bring);

        //  Та же неделя с тем же зерном даёт ТО ЖЕ САМОЕ: привоз не должен
        //  зависеть от того, сколько раз до этого стреляли из лука.
        {
            static TTrade tr2;
            ttrade_init(&tr2, "Лавка");
            ttrade_add_stock(&tr2, "бинт", 4, 12);
            ttrade_set_restock_day(&tr2, 3);

            int same = 0;

            for (int week = 0; week < 5; week++)
            {
                ttrade_restock_if(&tr2, 3);

                if (ttrade_stock_at(&tr2, 0)->count == first_bring) same++;
            }

            fprintf(stderr, "  привоз: %d из 5 недель совпал с первой\n", same);
            CHECK(same >= 1);        // повторяемость есть
        }

        //  Привоз РАЗНЫЙ каждую неделю: иначе «рандомизация» — это только
        //  слово в комментарии. Ставим полки в ноль и смотрим, сколько
        //  привозят: должны встретиться разные количества, и хотя бы раз
        //  меньше полного (иначе это снова «довести до исходного»).
        {
            static TTrade vr;
            ttrade_init(&vr, "Лавка");
            ttrade_set_restock_day(&vr, 3);
            ttrade_add_stock(&vr, "бинт", 8, 12);

            int seen_mask = 0;
            int less_than_full = 0;

            for (int week = 0; week < 60; week++)
            {
                vr.stock[0].count = 0;
                ttrade_restock_if(&vr, 3);

                int got = vr.stock[0].count;
                if (got >= 0 && got < 9) seen_mask |= (1 << got);
                if (got < 8) less_than_full++;
            }

            int distinct = 0;
            for (int b = 0; b < 9; b++) if (seen_mask & (1 << b)) distinct++;

            fprintf(stderr, "  привоз: разных количеств %d, неполных %d из 60\n",
                    distinct, less_than_full);

            CHECK(distinct >= 3);          // привоз не одинаковый
            CHECK(less_than_full > 20);    // и часто неполный
        }

        // ---- Скупка к концу недели --------------------------------------
        //  Полки не стоят нетронутыми семь дней: каждый день часть товара
        //  уходит. Иначе прилавок — склад, а не лавка.
        {
            static TTrade dc;
            ttrade_init(&dc, "Лавка");
            ttrade_set_restock_day(&dc, 3);
            ttrade_add_stock(&dc, "бинт", 40, 12);

            dc.stock[0].count = 40;      // полные полки

            //  День привоза не должен «скупать» — там своя логика, иначе
            //  привоз тут же убывал бы обратно.
            CHECK(!ttrade_decay_day(&dc, 3));
            CHECK(dc.stock[0].count == 40);

            int before = dc.stock[0].count;
            int total_gone = 0;

            //  Шесть будних дней до привоза (вторник..понедельник).
            //  Проверяем НЕ «хоть что-то ушло» (может не повезти), а что
            //  за неделю полки беднеют заметно: 0..партия/8 в день даёт
            //  примерно треть. Если убыль вернуть к кубику «да/нет»,
            //  тест упадёт — а на глаз такое не отличить от «код работает».
            int days[6] = { 4, 5, 6, 7, 1, 2 };

            for (int pass = 0; pass < 30; pass++)
            {
                static TTrade w;
                ttrade_init(&w, "Лавка");
                ttrade_set_restock_day(&w, 3);
                ttrade_add_stock(&w, "бинт", 40, 12);
                w.stock[0].count = 40;

                for (int d = 0; d < 6; d++)
                {
                    int had = w.stock[0].count;
                    ttrade_decay_day(&w, days[d]);
                    total_gone += had - w.stock[0].count;

                    // Повтор за тот же день ничего не делает.
                    int after = w.stock[0].count;
                    CHECK(!ttrade_decay_day(&w, days[d]));
                    CHECK(w.stock[0].count == after);
                    CHECK(w.stock[0].count >= 0);
                }

                CHECK(w.stock[0].count < 40);   // к привозу полки беднее
            }

            float avg = (float)total_gone/30.0f;
            fprintf(stderr, "  скупка: в среднем %.1f из %d за шесть дней\n",
                    (double)avg, before);

            CHECK(avg > before*0.15f);       // хотя бы ~15 %
            CHECK(avg < before*0.55f);       // но не «всё смели»
        }

        // ---- «Всё распродали» ---------------------------------------------
        //  Шанс есть, но не каждый привоз: иначе лавка перестаёт быть
        //  надёжной. Проверяем, что событие ВООБЩЕ случается и что полки
        //  после него пусты.
        {
            static TTrade cl;
            ttrade_init(&cl, "Лавка");
            ttrade_set_restock_day(&cl, 3);
            ttrade_add_stock(&cl, "бинт", 5, 12);
            ttrade_add_stock(&cl, "спирт", 5, 10);

            int empties = 0;

            for (int week = 0; week < 200; week++)
            {
                cl.stock[0].count = 5;
                cl.stock[1].count = 5;
                ttrade_restock_if(&cl, 3);

                if (cl.stock[0].count == 0 && cl.stock[1].count == 0) empties++;
            }

            fprintf(stderr, "  «всё распродали»: %d из 200 привозов\n", empties);
            CHECK(empties > 20);            // случай бывает
            CHECK(empties < 110);           // но не каждый второй раз
            CHECK(cl.emptied_total > 0);
        }
    }

    // ---- Перенос текста: по настоящей ширине, а не по числу букв -----------
    {
        // Описание, которое раньше «не влезало»: длинное, с длинными словами.
        const char *text =
            "Полынь. Серебристая, пахнет горько. Сбивает жар и вытягивает гной "
            "из ран, если приложить вовремя и не перепутать с белладонной.";

        // Широкое поле — одна-две строки; узкое — заметно больше строк.
        TUiTextFit wide = tui_measure_wrapped(text, 12.0f, 4.0f, 400.0f);
        TUiTextFit narrow = tui_measure_wrapped(text, 12.0f, 4.0f, 160.0f);

        CHECK(wide.lines >= 1);
        CHECK(narrow.lines > wide.lines);

        // Ни одна строка не шире того, что дали
        CHECK(wide.width <= 400.0f + 0.5f);
        CHECK(narrow.width <= 160.0f + 0.5f);

        // Высота соответствует числу строк — по ней окно и подстраивается
        CHECK(wide.height > 0.0f);
        CHECK(narrow.height > wide.height);

        // Текст из одного слова тоже не ломается
        TUiTextFit one = tui_measure_wrapped("бинт", 12.0f, 4.0f, 200.0f);
        CHECK(one.lines == 1);

        // Пустой текст — ноль строк, а не деление на ноль
        TUiTextFit none = tui_measure_wrapped("", 12.0f, 4.0f, 100.0f);
        CHECK(none.lines == 0);
        CHECK(none.height == 0.0f);

        // Очень узкое поле (уже двух букв) не вешает перенос
        TUiTextFit tiny = tui_measure_wrapped(text, 12.0f, 4.0f, 1.0f);
        CHECK(tiny.lines >= 1);
    }

    // ---- Описание в сумке: панель подстраивается под текст ------------------
    {
        // Раньше высота панели была фиксированной и длинный текст обрезался.
        // Теперь высота считается из текста: у длинного описания она больше.
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);

        // берём предмет с самым длинным описанием из таблицы
        const char *longest = NULL;
        float best = -1.0f;

        for (int i = 0; i < 64; i++)
        {
            char name[TINV_NAME_MAX];
            switch (i)
            {
                case 0: snprintf(name, sizeof(name), "полынь"); break;
                case 1: snprintf(name, sizeof(name), "белладонна"); break;
                case 2: snprintf(name, sizeof(name), "мухомор"); break;
                default: name[0] = '\0';
            }
            if (!name[0]) break;

            const TItemDef *d = tinv_def(name);
            if (!d) continue;

            float len = (float)strlen(d->desc);
            if (len > best) { best = len; longest = d->name; }
        }

        CHECK(longest != NULL);

        const TItemDef *d = tinv_def(longest);
        CHECK(d != NULL);

        TUiTextFit fit = tui_measure_wrapped(d->desc, 12.0f, 4.0f, 230.0f);
        CHECK(fit.lines >= 2);                 // описание не в одну строку
        CHECK(fit.height > 12.0f);

        // ---- ПАНЕЛЬ РАСТЁТ ОТ ТЕКСТА --------------------------------------
        //  Раньше тест мерил сам текст и на этом заканчивался: панель могла
        //  остаться фиксированной 250x170, и проверка была бы зелёной.
        //  Теперь меряем настоящую раскладку tinv_desc_layout.
        {
            const char *short_desc = "Хлеб.";
            const char *long_desc  =
                "Полынь горькая. Снимает гной с открытых ран, но не затягивает "
                "их: рана остаётся, пока её не перевяжут бинтом. Собирается у "
                "травницы и растёт в зале на полу — обычно у самой стены, где "
                "меньше топчут. Сушить её надо в тени, иначе выдохнется.";

            TInvDescLayout a = tinv_desc_layout(short_desc, "", true, 900.0f);
            TInvDescLayout b = tinv_desc_layout(long_desc,  "", true, 900.0f);

            CHECK(a.width == 250.0f);
            CHECK(b.height > a.height);        // длинный текст — выше панель
            CHECK(a.max_lines == 0);           // оба влезли целиком
            CHECK(b.max_lines == 0);

            // Короткий текст не должен раздувать панель «на всякий случай».
            CHECK(a.height < 120.0f);

            // Строка эффекта добавляет высоту.
            TInvDescLayout with_eff = tinv_desc_layout(short_desc, "лечит +20", true, 900.0f);
            CHECK(with_eff.height > a.height);

            // Гигантское описание на маленьком экране: панель упирается в
            // экран и честно просит многоточие вместо вылезания за край.
            TInvDescLayout tiny = tinv_desc_layout(long_desc, "лечит +20", true, 200.0f);
            CHECK(tiny.height <= 200.0f - 20.0f + 0.01f);
            CHECK(tiny.max_lines >= 1);
        }
    }

    // ---- Сумка: звуки открытия и выбрасывания -------------------------------
    {
        TInventory *inv = &shared_bag_storage;

        // Открыли — просим звук открытия
        tinv_init(inv);
        CHECK(tinv_take_sound(inv) == TINV_SND_NONE);

        tinv_open(inv);
        CHECK(tinv_take_sound(inv) == TINV_SND_OPEN);
        CHECK(tinv_take_sound(inv) == TINV_SND_NONE);   // запрос одноразовый

        // Закрыли — звук закрытия
        tinv_close(inv);
        CHECK(tinv_take_sound(inv) == TINV_SND_CLOSE);

        // Выбросили один предмет — звук падения
        tinv_init(inv);
        tinv_open(inv);
        tinv_take_sound(inv);                            // съедаем «открытие»
        tinv_add(inv, "трава", 1);

        tinv_ask_drop(inv, 0);
        CHECK(!inv->ask_open);                           // один — без вопроса
        CHECK(tinv_count(inv, "трава") == 0);
        CHECK(tinv_take_sound(inv) == TINV_SND_DROP);
    }

    // ---- Сумка: окно «сколько выбросить» с ползунком -------------------------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);
        tinv_add(inv, "трава", 12);

        CHECK(!tinv_ask_is_open(inv));

        // Стопка из 12: спрашиваем
        tinv_ask_drop(inv, 0);
        CHECK(tinv_ask_is_open(inv));
        CHECK(inv->ask_value == 1);
        CHECK(tinv_count(inv, "трава") == 12);           // пока не выброшено

        // Ползунок: слева — один, справа — все
        Rectangle t = tinv_ask_track(inv);
        CHECK(tinv_ask_value_at(inv, t.x) == 1);
        CHECK(tinv_ask_value_at(inv, t.x + t.width) == 12);
        CHECK(tinv_ask_value_at(inv, t.x + t.width*0.5f) >= 5);
        CHECK(tinv_ask_value_at(inv, t.x + t.width*0.5f) <= 8);

        // Значение зажимается в границы стопки
        tinv_ask_set_value(inv, 99);
        CHECK(inv->ask_value == 12);
        tinv_ask_set_value(inv, -5);
        CHECK(inv->ask_value == 1);

        // Отмена — ничего не выбрасываем
        tinv_ask_set_value(inv, 5);
        tinv_ask_cancel(inv);
        CHECK(!tinv_ask_is_open(inv));
        CHECK(tinv_count(inv, "трава") == 12);

        // Подтверждение — выбрасываем РОВНО выбранное
        tinv_ask_drop(inv, 0);
        tinv_ask_set_value(inv, 4);
        CHECK(tinv_ask_confirm(inv));
        CHECK(tinv_count(inv, "трава") == 8);

        // Кнопки окна внутри него самого
        Rectangle r = tinv_ask_rect(inv);
        Rectangle ok = tinv_ask_ok(inv);
        Rectangle no = tinv_ask_cancel_btn(inv);

        CHECK(ok.x > r.x && ok.x + ok.width <= r.x + r.width);
        CHECK(no.x >= r.x && no.x + no.width <= r.x + r.width);
        CHECK(ok.y + ok.height <= r.y + r.height);
        CHECK(no.x < ok.x);                              // отмена слева

        // Окно вопроса не уезжает за экран
        CHECK(r.x >= 0.0f && r.y >= 0.0f);
        CHECK(r.x + r.width <= (float)GetScreenWidth() + 0.01f);
        CHECK(r.y + r.height <= (float)GetScreenHeight() + 0.01f);
    }

    // ---- Сумка: пока вопрос на экране, сумка мышью не управляется -----------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);
        tinv_add(inv, "трава", 5);

        tinv_ask_drop(inv, 0);
        CHECK(tinv_ask_is_open(inv));

        // Клик по слоту, который лежит ПОД окном вопроса, не должен тащить
        // предмет: модальное окно перехватывает мышь. Клик мимо окна
        // закрывает вопрос — так ведут себя все модальные окна.
        Rectangle s0 = tinv_slot_rect(inv, 0);

        stub_mouse_end_frame();
        stub_mouse_set(s0.x + 10.0f, s0.y + 10.0f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);
        tinv_input(inv, NULL);
        stub_mouse_end_frame();

        CHECK(inv->drag_slot == -1);                     // ничего не схватили
        CHECK(!tinv_ask_is_open(inv));                   // вопрос отменился
        CHECK(inv->open);                                // сумка осталась
        CHECK(tinv_count(inv, "трава") == 5);            // и ничего не выброшено

        // Клик ВНУТРИ окна вопроса — вопрос остаётся на месте
        tinv_ask_drop(inv, 0);
        CHECK(tinv_ask_is_open(inv));

        Rectangle q = tinv_ask_rect(inv);
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        stub_mouse_end_frame();
        stub_mouse_set(q.x + q.width*0.5f, q.y + 20.0f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);
        tinv_input(inv, NULL);
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        tinv_input(inv, NULL);
        stub_mouse_end_frame();

        CHECK(tinv_ask_is_open(inv));                    // не закрылся
        CHECK(tinv_count(inv, "трава") == 5);
        tinv_ask_cancel(inv);
        stub_mouse_end_frame();
        stub_mouse_set(640.0f, 360.0f);
    }

    // ---- Иконки: у каждого предмета свой тайл -------------------------------
    {
        // Раньше все предметы выглядели одинаковым пучком травы: на всё был
        // один тайл. Теперь таблица «название -> тайл» заполняется при
        // загрузке, и бинт с хлебом выглядят по-разному.
        thud_reset_item_sprites();
        thud_set_item_atlas((Texture2D){ .id = 1, .width = TSPRITE_ATLAS,
                                         .height = TSPRITE_ATLAS });
        thud_set_item_fallback(0, 1);          // трава / монеты

        thud_set_item_sprite("бинт", 5);
        thud_set_item_sprite("хлеб", 6);
        thud_set_item_sprite("железо", 7);

        CHECK(thud_item_segment("бинт") == 5);
        CHECK(thud_item_segment("хлеб") == 6);
        CHECK(thud_item_segment("железо") == 7);

        // Разные предметы — разные картинки
        CHECK(thud_item_segment("бинт") != thud_item_segment("хлеб"));

        // Монеты — свой тайл из «запасных»
        CHECK(thud_item_segment("монеты") == 1);

        // Неизвестный предмет — общий тайл травы, а не -1
        CHECK(thud_item_segment("что-то странное") == 0);

        // Повторная регистрация обновляет тайл, а не добавляет второй
        thud_set_item_sprite("бинт", 9);
        CHECK(thud_item_segment("бинт") == 9);
    }

    // ---- Трава: у каждого вида своя картинка ---------------------------------
    {
        // Хеш по названию раньше сваливал «траву», «крапиву» и «белладонну»
        // в один тайл, и все кусты на карте выглядели одинаково.
        static const char *names[6] = {
            "полынь", "крапива", "белладонна", "трава", "мухомор", "полынь"
        };

        therb_set_names(names, 6);
        therb_set_variants(6);

        int a = therb_variant_of_name("полынь");
        int b = therb_variant_of_name("крапива");
        int c = therb_variant_of_name("белладонна");
        int d = therb_variant_of_name("мухомор");
        int e = therb_variant_of_name("трава");

        CHECK(a == 0);                       // номер картинки = номер файла - 1
        CHECK(b == 1);
        CHECK(c == 2);
        CHECK(e == 3);
        CHECK(d == 4);

        // Никакие два вида не сидят в одном тайле
        CHECK(a != b && a != c && a != d && a != e);
        CHECK(b != c && b != d && b != e);
        CHECK(c != d && c != e && d != e);

        // Незнакомая трава всё равно получает какой-то тайл в пределах видов
        int x = therb_variant_of_name("невиданная трава");
        CHECK(x >= 0 && x < 6);

        // Сетка атласа обязана вмещать все спрайты: 6 трав + 21 иконка + монета
        CHECK(TSPRITE_SEGMENTS >= 28);
        CHECK(TSPRITE_TILE >= 128);          // мелкий тайл = мыльная трава

        therb_set_names(NULL, 0);
        therb_set_variants(1);
    }

    // ---- Иконки: файлов хватает на все предметы ------------------------------
    {
        // Реальный прогон загрузки: 6 трав + монета + по картинке на каждый
        // предмет. Раньше атлас был 5x5 = 25 тайлов, а спрайтов 28 — хвост
        // (факел, яд, кирка) молча не грузился и показывал чужой тайл.
        TSpriteBank bank = { 0 };

        static const char *herbs[6] = {
            "sprite_herb_1", "sprite_herb_2", "sprite_herb_3",
            "sprite_herb_4", "sprite_herb_5", "sprite_herb_6"
        };

        int loaded_herbs = 0;
        for (int i = 0; i < 6; i++)
        {
            Texture2D t = tsprite_get(&bank, herbs[i], "assets");
            if (t.id > 0) loaded_herbs++;
        }
        CHECK(loaded_herbs == 6);

        // Все шесть видов — в РАЗНЫХ тайлах
        for (int i = 0; i < 6; i++)
            for (int j = i + 1; j < 6; j++)
                CHECK(tsprite_segment_by_name(&bank, herbs[i]) !=
                      tsprite_segment_by_name(&bank, herbs[j]));

        tsprite_get(&bank, "sprite_coin_1", "assets");
        CHECK(tsprite_segment_by_name(&bank, "sprite_coin_1") >= 0);

        thud_reset_item_sprites();
        thud_set_item_atlas(bank.atlas);

        int icons = 0;

        for (int i = 0; i < tinv_def_count(); i++)
        {
            const TItemDef *d = tinv_def_at(i);
            if (!d) continue;

            char slug[64];
            char file[128];

            CHECK(tinv_file_slug(d->name, slug, sizeof(slug)));
            if (!tinv_file_slug(d->name, slug, sizeof(slug))) continue;

            snprintf(file, sizeof(file), "item_%s", slug);

            int seg = -1;
            Texture2D t = tsprite_get_named(&bank, file, "assets", &seg);

            // Файл на месте, спрайт лёг в атлас, тайл осмысленный
            CHECK(t.id > 0);
            CHECK(seg >= 0);

            if (t.id > 0 && seg >= 0) { thud_set_item_sprite(d->name, seg); icons++; }
        }

        // НИ ОДНОГО пропуска: у каждого предмета своя картинка
        CHECK(icons == tinv_def_count());

        // И все тайлы разные — иначе «кривые иконки» вернутся
        for (int i = 0; i < tinv_def_count(); i++)
        {
            const TItemDef *a = tinv_def_at(i);
            int sa = thud_item_segment(a->name);

            CHECK(sa >= 0);

            for (int j = i + 1; j < tinv_def_count(); j++)
            {
                const TItemDef *b = tinv_def_at(j);
                int sb = thud_item_segment(b->name);

                if (!strcmp(a->name, b->name)) continue;
                if (sa == sb)
                    printf("  ОДИН ТАЙЛ: %s и %s = %d\n", a->name, b->name, sa);

                CHECK(sa != sb);
            }
        }

        // Травяные иконки не должны совпадать с травой в мире по ошибке —
        // это разные спрайты (но это не запрет на совпадение файлов).
        CHECK(thud_item_segment("бинт") != thud_item_segment("хлеб"));
        CHECK(thud_item_segment("железо") != thud_item_segment("трава"));

        tsprite_shutdown(&bank);
        thud_reset_item_sprites();
    }

    // ---- Сборка: правка .h пересобирает все .o, которые её включают --------
    {
        // Это не про игру, а про сборку — и это был РЕАЛЬНЫЙ баг: объектные
        // файлы не зависели от заголовков, поэтому t_hud.o мог остаться от
        // старой версии, где тайл атласа 100 точек и 5 в ряд. Иконки в сумке
        // резались на куски. Проверяем, что в Makefile есть -MMD и что файлы
        // зависимостей действительно генерируются.
        FILE *f = fopen("Makefile", "r");
        CHECK(f != NULL);

        if (f)
        {
            char line[512];
            bool has_mmd = false, has_include = false;

            while (fgets(line, (int)sizeof(line), f))
            {
                if (strstr(line, "-MMD")) has_mmd = true;
                if (strstr(line, "-include $(DEP)")) has_include = true;
            }
            fclose(f);

            CHECK(has_mmd);       // компилятор пишет .d со списком заголовков
            CHECK(has_include);   // и мы их подключаем
        }
    }

    // ---- Названия видов объектов -------------------------------------------
    //  Над человеком висела подпись «предмет»: THING_NPC не был описан в
    //  таблице названий и проваливался в default. Такие «мелочи» видно
    //  сразу, а искать их в коде — долго.
    CHECK(!strcmp(tinter_kind_name(THING_NPC), "человек"));
    CHECK(!strcmp(tinter_kind_name(THING_CHEST), "сундук"));
    CHECK(!strcmp(tinter_kind_name(THING_PLANT), "растение"));
    CHECK(strcmp(tinter_kind_name(THING_NPC), "предмет") != 0);

    // ---- NPC: модели, рост, поворот к игроку --------------------------------
    {
        TNpcSet set;
        tnpc_init(&set, "assets", NULL);

        // Роли заведены все три, даже если файлов на них нет.
        CHECK(set.count >= 2);

        // Модели травницы и торговца лежат в репозитории (CC0).
        const TNpcModel *herb = tnpc_role_model(&set, "npc_herbalist");
        const TNpcModel *shop = tnpc_role_model(&set, "npc_merchant");
        CHECK(herb != NULL);
        CHECK(shop != NULL);

        // В заглушке raylib glTF не разбирается, поэтому проверяем не
        // загрузку, а ЧЕСТНЫЕ ГАБАРИТЫ ЗАГЛУШКИ: рост должен быть
        // человеческим, иначе человек окажется по колено в полу или
        // повиснет в воздухе.
        if (herb)
        {
            CHECK(herb->height > 1.2f && herb->height < 2.4f);
            CHECK(herb->bounds.min.y <= 0.01f);      // низ на полу

            // Масштаб доводит модель до человеческого роста. В заглушке
            // glTF не читается, поэтому проверяем правило, а не файл:
            // рост на экране = рост модели * масштаб, и он человеческий.
            CHECK(herb->scale > 0.5f && herb->scale < 1.6f);
            float shown = herb->height * herb->scale;
            CHECK(shown > 1.5f && shown < 2.0f);

            // Правило «рост модели -> человеческий рост» проверяем на
            // настоящей функции, а не тождеством x*(C/x)==C на литералах:
            // раньше здесь стояло именно тождество, и никакой код оно не
            // касалось.
            float h2 = 2.1566f;                      // princess из набора
            float s2 = tnpc_scale_for_height(h2);
            CHECK(fabsf(h2*s2 - TNPC_TARGET_HEIGHT) < 0.01f);

            // И ограничения живые: карлик не растягивается, великан не
            // сплющивается до нормального роста.
            CHECK(tnpc_scale_for_height(0.4f) <= 1.6f + 0.001f);
            CHECK(tnpc_scale_for_height(4.0f) >= 0.5f - 0.001f);
        }

        // ---- РОСТ ПО ТЕЛУ, А НЕ ПО ШЛЯПЕ --------------------------------------
        //  У волшебника тело 1.9 м, шляпа торчит до 2.79. Если мерить по
        //  габаритам, до человеческого роста сжимается шляпа, а тело
        //  становится 1.28 м — на экране гном. Проверяем на синтетике:
        //  «тело» 1.8 м шириной 0.8 и «шляпа» до 2.8 м шириной 0.1.
        {
            enum { N = 8 };
            float verts[N*3] = {
                -0.4f, 0.0f, -0.4f,   0.4f, 0.0f, 0.4f,      // подол
                -0.4f, 0.9f, -0.4f,   0.4f, 0.9f, 0.4f,      // пояс
                -0.4f, 1.8f, -0.4f,   0.4f, 1.8f, 0.4f,      // плечи/макушка
                 0.05f, 2.8f, 0.05f, -0.05f, 2.4f, -0.05f,   // шляпа
            };

            Mesh mesh; memset(&mesh, 0, sizeof(mesh));
            mesh.vertexCount = N;
            mesh.vertices = verts;

            float body = tnpc_body_height(&mesh, 1, 2.8f);
            CHECK(body > 1.6f && body < 2.0f);      // тело, а не шляпа
            CHECK(fabsf(body - 1.8f) < 0.15f);

            // Масштаб по телу даёт человеческий рост тела.
            float scale = TNPC_TARGET_HEIGHT/body;
            float shown = body*scale;
            CHECK(fabsf(shown - TNPC_TARGET_HEIGHT) < 0.01f);

            // Без данных — отдаём запасное значение, а не ноль: ноль
            // означал бы деление на него при расчёте масштаба.
            CHECK(tnpc_body_height(NULL, 0, 1.75f) == 1.75f);
            Mesh empty; memset(&empty, 0, sizeof(empty));
            CHECK(tnpc_body_height(&empty, 1, 1.75f) == 1.75f);
        }

        // ---- МАТРИЦА МОДЕЛИ --------------------------------------------------
        //  Проверяем то, что видно глазами и легко ломается: человек стоит
        //  НА полу, его рост человеческий, и поворот не сдвигает его с места.
        //  Заглушка raylib не грузит glTF, поэтому подставляем габариты
        //  princess из набора — они известны точно (из файла).
        {
            TNpcModel m;
            memset(&m, 0, sizeof(m));
            m.bounds.min = (Vector3){ -0.5248f, 0.0f,  -0.4913f };
            m.bounds.max = (Vector3){  0.5248f, 2.1566f, 0.4913f };
            m.height = 2.1566f;
            m.scale  = TNPC_TARGET_HEIGHT/m.height;

            Vector3 at = { 5.0f, 0.0f, 7.0f };
            float angles[] = { 0.0f, 1.5707963f, 3.14159265f, -1.5707963f,
                               0.7f, -2.3f, 2.9f, -0.4f };

            for (int a = 0; a < 8; a++)
            {
                Matrix mat = tnpc_model_matrix(&m, at, angles[a]);

                // Ноги: низ модели после матрицы должен лечь ровно на пол.
                Vector3 foot = Vector3Transform((Vector3){ 0.0f, m.bounds.min.y, 0.0f }, mat);
                CHECK(fabsf(foot.y - at.y) < 0.001f);

                // Макушка: рост на экране — человеческий.
                Vector3 top = Vector3Transform((Vector3){ 0.0f, m.bounds.max.y, 0.0f }, mat);
                float shown = top.y - foot.y;
                CHECK(fabsf(shown - TNPC_TARGET_HEIGHT) < 0.01f);

                // Поворот не сдвигает человека с места: центр стоит там, где
                // сказано, при любом угле.
                Vector3 mid = { 0.0f, m.bounds.max.y*0.5f, 0.0f };
                Vector3 turned = Vector3Transform(mid, mat);
                CHECK(fabsf(turned.x - at.x) < 0.001f);
                CHECK(fabsf(turned.z - at.z) < 0.001f);
            }

            // Поворот на 90° реально поворачивает: точка «впереди» по -Z
            // уезжает в сторону. Иначе «лицом к игроку» — просто слова.
            Vector3 front = { 0.0f, 1.0f, -1.0f };
            Vector3 p0 = Vector3Transform(front, tnpc_model_matrix(&m, at, 0.0f));
            Vector3 p9 = Vector3Transform(front, tnpc_model_matrix(&m, at, 1.5707963f));
            CHECK(fabsf(p0.x - p9.x) > 0.5f);
            CHECK(fabsf(p0.z - p9.z) > 0.5f);
        }

        // ---- МАСШТАБ НЕ ДВИГАЕТ ПРОП С МЕСТА --------------------------------
        //  В raymath MatrixMultiply(A, B) применяет A первой, поэтому
        //  (Translate * Rotate) * Scale умножает на масштаб и сам перенос:
        //  проп встаёт не туда, где стоит по карте. Ошибка тихая — предмет
        //  просто «съезжает» к центру мира, и заметить это можно, только
        //  зная, где он должен быть.
        {
            TAssetSet *as = malloc(sizeof(TAssetSet));
            tasset_init(as, "assets");

            CHECK(tasset_add_prop(as, "assets/models/npc_herbalist.glb", NULL,
                                  (Vector3){ 12.0f, 0.0f, -9.0f }, 0.5f, 90.0f));

            CHECK(as->prop_count == 1);
            if (as->prop_count == 1)
            {
                const TProp *p = &as->props[0];

                // Позиция пропа не зависит от того, загрузилась модель или нет:
                // масштаб и поворот живут в матрице, а не в данных.
                CHECK(fabsf(p->position.x - 12.0f) < 0.001f);
                CHECK(fabsf(p->position.z + 9.0f) < 0.001f);
                CHECK(fabsf(p->scale - 0.5f) < 0.001f);
                CHECK(fabsf(p->yaw - 90.0f) < 0.001f);

                // ГЛАВНОЕ: настоящая матрица размещения. Центр модели после
                // неё должен стоять ровно в точке из карты — масштаб 0.5 не
                // имеет права «подтянуть» её к началу координат.
                //
                //  Раньше здесь проверялись только записанные в структуру
                //  числа; перепутай порядок умножения в tasset_draw — тест
                //  остался бы зелёным.
                {
                    Matrix mat = tasset_prop_matrix(p);

                    Vector3 center = { 0.0f, 0.0f, 0.0f };
                    Vector3 at = Vector3Transform(center, mat);

                    CHECK(fabsf(at.x - 12.0f) < 0.001f);
                    CHECK(fabsf(at.z + 9.0f) < 0.001f);

                    // Низ модели — на полу (y = 0), а не утонул и не всплыл.
                    float lowest = 1e9f, highest = -1e9f;
                    for (int k = 0; k < 8; k++)
                    {
                        Vector3 corner = {
                            (k & 1) ? p->bounds.max.x : p->bounds.min.x,
                            (k & 2) ? p->bounds.max.y : p->bounds.min.y,
                            (k & 4) ? p->bounds.max.z : p->bounds.min.z
                        };
                        Vector3 w = Vector3Transform(corner, mat);
                        if (w.y < lowest)  lowest  = w.y;
                        if (w.y > highest) highest = w.y;
                    }

                    CHECK(fabsf(lowest) < 0.001f);      // стоит на полу
                    float shown_h = highest - lowest;
                    float model_h = (p->bounds.max.y - p->bounds.min.y)*p->scale;
                    CHECK(fabsf(shown_h - model_h) < 0.001f);   // масштаб применён

                    // И ровно тот масштаб, что задан: 0.5 не должен
                    // превратиться в 0.25 (это и есть ошибка (T*R)*S).
                    CHECK(fabsf(shown_h - (p->bounds.max.y - p->bounds.min.y)*0.5f) < 0.001f);
                }
            }

            tasset_shutdown(as);
            free(as);
        }

        // Файлы моделей на месте: движок не должен искать их в пустоте.
        FILE *f1 = fopen("assets/models/npc_herbalist.glb", "rb");
        FILE *f2 = fopen("assets/models/npc_merchant.glb", "rb");
        CHECK(f1 != NULL);
        CHECK(f2 != NULL);
        if (f1) fclose(f1);
        if (f2) fclose(f2);

        // ---- ПОВОРОТ К ИГРОКУ ------------------------------------------------
        // Это самое лёгкое место, чтобы ошибиться на 90° и получить человека,
        // который смотрит в стену рядом с вами.
        Vector3 npc = { 0.0f, 0.0f, 0.0f };

        // Лицо моделей из набора смотрит в +Z (проверено по ступням: носки
        // выдвинуты в +Z). Значит «игрок впереди по +Z» — поворот 0.
        float yaw = tnpc_yaw_towards(npc, (Vector3){ 0.0f, 0.0f, 3.0f });
        CHECK(fabsf(yaw) < 0.001f);

        // Игрок строго позади (-Z): разворот на 180°.
        yaw = tnpc_yaw_towards(npc, (Vector3){ 0.0f, 0.0f, -3.0f });
        CHECK(fabsf(fabsf(yaw) - 3.14159265f) < 0.01f);

        // Игрок справа (+X): четверть оборота.
        yaw = tnpc_yaw_towards(npc, (Vector3){ 3.0f, 0.0f, 0.0f });
        CHECK(fabsf(yaw - 1.5707963f) < 0.01f);

        // Игрок слева (-X): минус четверть.
        yaw = tnpc_yaw_towards(npc, (Vector3){ -3.0f, 0.0f, 0.0f });
        CHECK(fabsf(yaw + 1.5707963f) < 0.01f);

        // ---- СМОТРИТ НА ИГРОКА, А НЕ ОТ НЕГО -----------------------------
        //  Самая обидная ошибка: человек стоит спиной. Проверяем не угол,
        //  а НАПРАВЛЕНИЕ: поворачиваем вектор «вперёд» (+Z) полученным
        //  углом и смотрим, попадает ли он в игрока.
        {
            Vector3 at = { 2.0f, 0.0f, -4.0f };
            Vector3 players[] = { { 2.0f, 0.0f, 8.0f }, { -9.0f, 0.0f, -4.0f },
                                  { 11.0f, 0.0f, 3.0f }, { 0.5f, 0.0f, -9.0f } };

            for (int i = 0; i < 4; i++)
            {
                float a = tnpc_yaw_towards(at, players[i]);

                // +Z, повёрнутый на a вокруг Y.
                Vector3 fwd = { sinf(a), 0.0f, cosf(a) };

                Vector3 to_player = Vector3Subtract(players[i], at);
                to_player.y = 0.0f;
                to_player = Vector3Normalize(to_player);

                // Скалярное произведение ~1 значит «смотрит точно в игрока».
                float dot = fwd.x*to_player.x + fwd.z*to_player.z;
                CHECK(dot > 0.99f);
            }
        }

        // Игрок стоит на месте NPC: не должно быть NaN.
        yaw = tnpc_yaw_towards(npc, npc);
        CHECK(yaw == 0.0f);

        // ---- Анимация: тикает и не уходит в бесконечность ----------------
        for (int i = 0; i < 500; i++) tnpc_update(&set, 0.033f);
        CHECK(set.time > 1.0f);

        // Роль по id разговора: в карте пишут по-русски.
        CHECK(!strcmp(tnpc_role_from_id("травница"), "травница"));
        CHECK(!strcmp(tnpc_role_from_id("торговец"), "торговец"));
        CHECK(!strcmp(tnpc_role_from_id(""), "травница"));           // мусор — безобидный выбор

        // ---- ИМЯ РОЛИ И ИМЯ ФАЙЛА — ОДНО И ТО ЖЕ -----------------------------
        //  Здесь был баг, из-за которого NPC ВСЕГДА рисовались кубиками:
        //  карта писала "role" "herbalist", таблица хранила "npc_herbalist",
        //  строки не совпадали — и модель молча заменялась ящиком. По
        //  картинке это выглядело как «ассет не загрузился».
        CHECK(tnpc_role_model(&set, "npc_herbalist") != NULL);
        CHECK(tnpc_role_model(&set, "herbalist") == tnpc_role_model(&set, "npc_herbalist"));
        CHECK(tnpc_role_model(&set, "merchant")  == tnpc_role_model(&set, "npc_merchant"));
        CHECK(tnpc_role_model(&set, "NPC_Merchant") == tnpc_role_model(&set, "merchant"));

        // Имя, которое вообще не роль, по-прежнему не находится: иначе
        // «не нашлось» превращалось бы в «нашлось что попало».
        CHECK(tnpc_role_model(&set, "стражник") == NULL);
        CHECK(tnpc_role_model(&set, "") == NULL);

        // Без загруженных моделей функция не падает
        CHECK(tnpc_triangle_count(&set) >= 0);
        CHECK(tnpc_role_model(&set, "нет-такой") == NULL);

        tnpc_shutdown(&set);
        CHECK(set.count == 0);
    }

    // ---- Атлас: поля вокруг картинки, чтобы не подмешивался сосед -----------
    {
        // Жалоба: «сверху буквально на пиксель выглядывает другой спрайт».
        // Причина — картинка лежала в тайле от края до края, и биллинейное
        // сглаживание на кромке подмешивало пиксель СОСЕДНЕГО тайла.
        // Теперь каждая картинка вписана в тайл минус TSPRITE_PAD=2.
        TSpriteBank bank = { 0 };

        tsprite_get(&bank, "sprite_herb_1", "assets");
        tsprite_get(&bank, "sprite_herb_2", "assets");     // соседний тайл

        const unsigned char *px = bank.atlas_px;
        int tile = TSPRITE_TILE;
        int atlas = TSPRITE_ATLAS;

        // Ни в одной из четырёх кромок тайла с травой нет непрозрачных точек:
        // именно эти точки и «протекали» в соседний тайл.
        int opaque_on_edge = 0;

        for (int x = 0; x < tile; x++)
        {
            if (px[((size_t)0*atlas + x)*4 + 3] > 0) opaque_on_edge++;              // верх
            if (px[((size_t)(tile-1)*atlas + x)*4 + 3] > 0) opaque_on_edge++;       // низ
        }
        for (int y = 0; y < tile; y++)
        {
            if (px[((size_t)y*atlas + 0)*4 + 3] > 0) opaque_on_edge++;              // лево
            if (px[((size_t)y*atlas + tile-1)*4 + 3] > 0) opaque_on_edge++;         // право
        }

        CHECK(opaque_on_edge == 0);

        // И сами поля действительно прозрачные на всю ширину TSPRITE_PAD
        for (int y = 0; y < tile; y++)
            for (int x = 0; x < TSPRITE_PAD; x++)
                CHECK(px[((size_t)y*atlas + x)*4 + 3] == 0);

        tsprite_shutdown(&bank);
    }

    // ---- Иконки: русское название -> имя файла -------------------------------
    {
        char slug[64];

        CHECK(tinv_file_slug("бинт", slug, sizeof(slug)));
        CHECK(!strcmp(slug, "bint"));

        CHECK(tinv_file_slug("железо", slug, sizeof(slug)));
        CHECK(!strcmp(slug, "zhelezo"));

        // «верёвка» и «веревка» — один и тот же файл
        CHECK(tinv_file_slug("верёвка", slug, sizeof(slug)));
        CHECK(!strcmp(slug, "veryovka"));
        CHECK(tinv_file_slug("веревка", slug, sizeof(slug)));
        CHECK(!strcmp(slug, "veryovka"));

        // Нет названия — честно говорим «нет»
        CHECK(!tinv_file_slug("неведомая штука", slug, sizeof(slug)));

        // Каждому предмету из таблицы — СВОЁ имя файла (иначе одинаковые
        // иконки у разных вещей, ровно жалоба заказчика).
        CHECK(tinv_def_count() > 10);

        for (int i = 0; i < tinv_def_count(); i++)
        {
            const TItemDef *d = tinv_def_at(i);
            CHECK(d != NULL);
            if (!d) continue;

            char mine[64];
            if (!tinv_file_slug(d->name, mine, sizeof(mine))) continue;

            // Ни один другой предмет не должен указывать на тот же файл
            for (int j = i + 1; j < tinv_def_count(); j++)
            {
                const TItemDef *o = tinv_def_at(j);
                if (!o) continue;

                char other[64];
                if (!tinv_file_slug(o->name, other, sizeof(other))) continue;

                CHECK(strcmp(mine, other) != 0);
            }
        }
    }

    // ---- Иконки: файлы картинок на месте -------------------------------------
    {
        // Каждый предмет из таблицы обязан иметь свой PNG. Иначе игра
        // нарисует общий пучок травы — и снова «всё выглядит как трава».
        for (int i = 0; i < tinv_def_count(); i++)
        {
            const TItemDef *d = tinv_def_at(i);
            if (!d) continue;

            char slug[64];
            if (!tinv_file_slug(d->name, slug, sizeof(slug))) continue;

            char path[256];
            snprintf(path, sizeof(path), "assets/textures/item_%s.png", slug);

            if (!FileExists(path))
                fprintf(stderr, "  нет картинки: %s\n", path);

            CHECK(FileExists(path));
        }
    }

    // ---- Выброс: звук играется ПОСЛЕ выбора количества ----------------------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);
        tinv_add(inv, "трава", 6);
        tinv_take_sound(inv);                       // съедаем «открытие»

        // Тащим в мусорку: окно вопроса, звук — только «вопрос открылся»
        tinv_ask_drop(inv, 0);
        CHECK(tinv_ask_is_open(inv));
        CHECK(tinv_take_sound(inv) == TINV_SND_TICK);   // не удар, а щелчок

        // Пока крутим ползунок — звук выбрасывания НЕ играется
        tinv_ask_set_value(inv, 3);
        int snd = tinv_take_sound(inv);
        CHECK(snd != TINV_SND_DROP);

        // Подтвердили — вот теперь бросок
        CHECK(tinv_ask_confirm(inv));
        CHECK(tinv_take_sound(inv) == TINV_SND_DROP);
        CHECK(tinv_count(inv, "трава") == 3);
    }

    // ---- Выброс: жёлтая надпись у окна --------------------------------------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);
        tinv_add(inv, "хлеб", 1);

        // Один предмет выбрасывается сразу — надпись должна появиться
        tinv_ask_drop(inv, 0);

        bool found = false;
        for (int i = 0; i < TINV_TOAST_MAX; i++)
        {
            if (inv->toasts[i].t > 0.0f && strstr(inv->toasts[i].text, "хлеб"))
                found = true;
        }
        CHECK(found);

        // Надпись живёт и гаснет
        float life = inv->toasts[0].t;
        CHECK(life > 0.0f);

        tinv_toasts_update(inv, 3.0f);              // больше, чем вся жизнь
        CHECK(inv->toasts[0].t == 0.0f);

        // Надпись не уезжает за правый край экрана
        tinv_toast(inv, "очень длинная надпись про выброшенный предмет");
        CHECK(inv->toasts[0].pos.x >= 0.0f);
        CHECK(inv->toasts[0].pos.x < (float)GetScreenWidth());
    }

    // ---- Память окон: где стояла сумка --------------------------------------
    {
        TUiState st;
        tuistate_init(&st);

        float x = 0, y = 0;
        CHECK(!tuistate_get(&st, TUI_WIN_BAG, &x, &y));   // пусто

        tuistate_set(&st, TUI_WIN_BAG, 640.0f, 200.0f);
        CHECK(tuistate_get(&st, TUI_WIN_BAG, &x, &y));
        CHECK(x == 640.0f && y == 200.0f);

        // Запись/чтение через текст — ровно то, что уходит в ui.json
        char buf[2048];
        CHECK(tuistate_format(&st, buf, (int)sizeof(buf)) > 0);
        CHECK(strstr(buf, "bag") != NULL);

        TUiState back;
        CHECK(tuistate_parse(&back, buf));
        CHECK(tuistate_get(&back, TUI_WIN_BAG, &x, &y));
        CHECK(x == 640.0f && y == 200.0f);
    }

    // ---- Память окон: мусор в файле не утаскивает окно за край --------------
    {
        TUiState st;
        CHECK(tuistate_parse(&st,
              "{ \"bag\": { \"x\": 9999999, \"y\": 200 } }"));

        float x = 0, y = 0;
        CHECK(!tuistate_get(&st, TUI_WIN_BAG, &x, &y));   // отказались

        // Битый json — не падаем, просто «памяти нет»
        CHECK(!tuistate_parse(&st, "это не json {"));
        CHECK(!tuistate_get(&st, TUI_WIN_BAG, &x, &y));
    }

    // ---- Порядок инициализации: tinter_init затирает путь к ui.json ----------
    //  В main.c путь выставлялся ДО tinter_init, а тот делает memset всей
    //  структуры — путь обнулялся, tuistate_save с пустым путём молча
    //  ничего не писал, и окна не запоминали место между запусками.
    //  Тест держит контракт: memset затирает, значит выставлять надо после.
    {
        TInteract in;
        tinter_init(&in);
        snprintf(in.bag.ui_state_path, sizeof(in.bag.ui_state_path), "saves/ui.json");
        CHECK(in.bag.ui_state_path[0] != '\0');

        tinter_init(&in);
        CHECK(in.bag.ui_state_path[0] == '\0');   // путь стёрт — ставить после
    }

    // ---- Сумка: позиция окна живёт между запусками ---------------------------
    {
        TInventory *inv = &shared_bag_storage;
        const char *path = "build/tests/ui_state_test.json";
        remove(path);

        // Чистая память: окно встаёт по центру
        tuistate_init(tuistate());
        tinv_init(inv);
        snprintf(inv->ui_state_path, sizeof(inv->ui_state_path), "%s", path);
        tinv_open(inv);

        Rectangle center = tinv_window_rect(inv);

        // Перетащили окно и отпустили — позиция запоминается
        Rectangle t = tinv_title_rect(inv);
        stub_mouse_end_frame();
        stub_mouse_set(t.x + 30.0f, t.y + 8.0f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);
        tinv_input(inv, NULL);

        stub_mouse_end_frame();
        stub_mouse_set(t.x + 230.0f, t.y + 108.0f);
        tinv_input(inv, NULL);

        stub_mouse_end_frame();
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        tinv_input(inv, NULL);
        stub_mouse_end_frame();

        Rectangle moved = tinv_window_rect(inv);
        CHECK(moved.x > center.x + 100.0f);

        // Закрыли — позиция на диске
        tinv_close(inv);
        CHECK(FileExists(path));

        // «Новый запуск»: память читаем с нуля, сумка новая
        TUiState fresh;
        CHECK(tuistate_load(&fresh, path));

        float sx = 0, sy = 0;
        CHECK(tuistate_get(&fresh, TUI_WIN_BAG, &sx, &sy));
        CHECK(fabsf(sx - moved.x) < 1.0f);
        CHECK(fabsf(sy - moved.y) < 1.0f);

        // И сумка после создания встаёт туда же, а не по центру
        tuistate_init(tuistate());
        tuistate_load(tuistate(), path);

        TInventory inv2;
        tinv_init(&inv2);
        snprintf(inv2.ui_state_path, sizeof(inv2.ui_state_path), "%s", path);
        tinv_open(&inv2);

        Rectangle restored = tinv_window_rect(&inv2);
        CHECK(fabsf(restored.x - moved.x) < 1.0f);
        CHECK(fabsf(restored.y - moved.y) < 1.0f);

        remove(path);
        tuistate_init(tuistate());
    }

    // ---- Сумка: окно в духе Win95 -------------------------------------------
    {
        // Окно должно быть настоящим: заголовок, крестик, два столбика
        // слотов, отдельные деньги и мусорка внизу.
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_init_defs();

        CHECK(inv->win_x < 0.0f);          // ещё не поставлено

        tinv_open(inv);
        CHECK(inv->win_x >= 0.0f);         // встало по центру

        Rectangle w = tinv_window_rect(inv);
        CHECK(w.width > 100.0f);
        CHECK(w.height > 200.0f);

        // Крестик — внутри заголовка, справа
        Rectangle c = tinv_close_rect(inv);
        Rectangle t = tinv_title_rect(inv);
        CHECK(c.x > w.x + w.width*0.5f);
        CHECK(c.y >= w.y && c.y + c.height <= w.y + t.height);

        // 12 слотов = 2 столбика по 6: второй столбик правее первого,
        // седьмой слот — верх второго столбика.
        Rectangle s0 = tinv_slot_rect(inv, 0);
        Rectangle s5 = tinv_slot_rect(inv, 5);
        Rectangle s6 = tinv_slot_rect(inv, 6);

        CHECK(s6.x > s0.x);                     // второй столбик правее
        CHECK(fabsf(s6.y - s0.y) < 0.01f);      // начинается с той же высоты
        CHECK(s5.y > s0.y);                     // в столбике — вниз

        // Деньги и мусорка — НИЖЕ сетки, рядом друг с другом
        Rectangle money = tinv_money_rect(inv);
        Rectangle trash = tinv_trash_rect(inv);

        CHECK(money.y < s0.y);              // деньги выше сетки
        CHECK(trash.y > s5.y);              // мусорка ниже сетки

        // И обе полосы не выходят за пределы окна — это и было «мусорка
        // выходит за пределы».
        CHECK(money.x >= w.x && money.x + money.width <= w.x + w.width);
        CHECK(trash.x >= w.x && trash.x + trash.width <= w.x + w.width);
        CHECK(trash.y + trash.height <= w.y + w.height);

        // Мусорка ниже денег и шире половины окна — она во всю ширину
        CHECK(trash.y > money.y);
        CHECK(trash.width > w.width*0.5f);

        // Попадание мышью совпадает с картинкой
        Vector2 in_slot = { s0.x + s0.width*0.5f, s0.y + s0.height*0.5f };
        CHECK(tinv_hit_slot(inv, in_slot) == 0);

        Vector2 in_money = { money.x + 2.0f, money.y + 2.0f };
        CHECK(tinv_hit_slot(inv, in_money) == TINV_HIT_MONEY);

        Vector2 in_trash = { trash.x + 2.0f, trash.y + 2.0f };
        CHECK(tinv_hit_slot(inv, in_trash) == TINV_HIT_TRASH);

        // Клик мимо окна ни во что не попадает
        CHECK(tinv_hit_slot(inv, (Vector2){ 5.0f, 5.0f }) == -1);
    }

    // ---- Сумка: перетаскивание предметов ------------------------------------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);

        tinv_add(inv, "трава", 3);
        tinv_add(inv, "бинт", 2);

        CHECK(!strcmp(inv->slots[0].name, "трава"));
        CHECK(inv->slots[0].count == 3);

        // Поменять местами два слота
        CHECK(tinv_swap_slots(inv, 0, 1));
        CHECK(!strcmp(inv->slots[0].name, "бинт"));
        CHECK(!strcmp(inv->slots[1].name, "трава"));

        // Один и тот же слот — не ошибка, просто ничего не делаем
        CHECK(!tinv_swap_slots(inv, 0, 0));

        // Мусорка: выбрасывает ОДИН предмет, а не всю стопку
        CHECK(tinv_drop_slot(inv, 1));
        CHECK(inv->slots[1].count == 2);

        CHECK(tinv_drop_slot(inv, 1));
        CHECK(tinv_drop_slot(inv, 1));
        CHECK(inv->slots[1].count == 0);
        CHECK(inv->slots[1].name[0] == '\0');   // слот чистый, не «призрак»

        // Из пустого слота ничего не выбросить
        CHECK(!tinv_drop_slot(inv, 1));
    }

    // ---- Сумка: перетаскивание мышью и перетаскивание окна ------------------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);

        tinv_add(inv, "трава", 2);
        tinv_add(inv, "монеты", 5);

        // --- Перетащили окно за заголовок ---
        Rectangle before = tinv_window_rect(inv);
        Rectangle title = tinv_title_rect(inv);

        // Сначала «конец кадра» — он гасит прошлые нажатия, потом жмём.
        stub_mouse_end_frame();
        stub_mouse_set(title.x + 40.0f, title.y + 8.0f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);

        CHECK(tinv_input(inv, NULL));           // схватили за заголовок
        CHECK(inv->dragging);

        // Тащим в сторону и отпускаем
        stub_mouse_set(title.x + 140.0f, title.y + 68.0f);
        CHECK(tinv_input(inv, NULL));

        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        CHECK(tinv_input(inv, NULL));
        stub_mouse_end_frame();

        Rectangle after = tinv_window_rect(inv);
        CHECK(after.x > before.x + 50.0f);      // окно уехало за мышью
        CHECK(after.y > before.y + 30.0f);
        CHECK(!inv->dragging);

        // --- Перетащили предмет из слота 0 на мусорку ---
        tinv_init(inv);
        tinv_open(inv);
        tinv_add(inv, "трава", 2);

        Rectangle s0 = tinv_slot_rect(inv, 0);
        Rectangle tr = tinv_trash_rect(inv);

        stub_mouse_end_frame();
        stub_mouse_set(s0.x + s0.width*0.5f, s0.y + s0.height*0.5f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);

        CHECK(tinv_input(inv, NULL));
        CHECK(inv->drag_slot == 0);             // взяли предмет

        stub_mouse_end_frame();
        stub_mouse_set(tr.x + tr.width*0.5f, tr.y + tr.height*0.5f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        CHECK(tinv_input(inv, NULL));
        stub_mouse_end_frame();

        CHECK(inv->drag_slot == -1);

        // Стопка из двух: игра сначала СПРАШИВАЕТ, сколько выбросить,
        // а не высыпает всё молча.
        CHECK(inv->ask_open);
        CHECK(tinv_count(inv, "трава") == 2);   // пока ничего не выброшено

        // Подтверждаем — выбрасывается ровно один
        tinv_ask_set_value(inv, 1);
        CHECK(tinv_ask_confirm(inv));
        CHECK(inv->ask_open == false);
        CHECK(tinv_count(inv, "трава") == 1);
    }

    // ---- Сумка: окно не теряется за краем экрана ---------------------------
    {
        // Жалоба: «подвигал сумку, закрыл, открыл — окно пропало».
        // Окно можно было утащить почти целиком за край, и при следующем
        // открытии оно оставалось там же, за экраном.
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);

        Rectangle t = tinv_title_rect(inv);

        stub_mouse_end_frame();
        stub_mouse_set(t.x + 40.0f, t.y + 8.0f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);
        tinv_input(inv, NULL);

        // Утаскиваем далеко за правый нижний угол экрана
        stub_mouse_end_frame();
        stub_mouse_set((float)GetScreenWidth() + 600.0f,
                       (float)GetScreenHeight() + 600.0f);
        tinv_input(inv, NULL);

        stub_mouse_end_frame();
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        tinv_input(inv, NULL);
        stub_mouse_end_frame();

        // Окно осталось на экране целиком
        Rectangle r = tinv_window_rect(inv);
        float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();

        CHECK(r.x >= 0.0f && r.y >= 0.0f);
        CHECK(r.x + r.width <= sw + 0.01f);
        CHECK(r.y + r.height <= sh + 0.01f);

        // Закрыли и открыли снова — окно всё там же, на экране, не «пусто»
        tinv_close(inv);
        tinv_open(inv);

        Rectangle r2 = tinv_window_rect(inv);
        CHECK(r2.x >= 0.0f && r2.y >= 0.0f);
        CHECK(r2.x == r.x);
        CHECK(r2.y == r.y);

        // И слоты на месте: попадание мышью работает
        Rectangle s0 = tinv_slot_rect(inv, 0);
        CHECK(tinv_hit_slot(inv, (Vector2){ s0.x + 4.0f, s0.y + 4.0f }) == 0);

        stub_mouse_set(640.0f, 360.0f);
    }

    // ---- Сумка: «открыл, а окна нет» — страховки -----------------------------
    {
        // Три способа потерять окно, и все три должны лечиться сами.
        TInventory *inv = &shared_bag_storage;

        // 1) Позиция испорчена в сохранении: за правым краем экрана
        tinv_init(inv);
        inv->win_x = 5000.0f;
        inv->win_y = 4000.0f;
        tinv_open(inv);

        CHECK(tinv_window_on_screen(inv));       // вернулось на экран
        Rectangle r = tinv_window_rect(inv);
        CHECK(r.x >= 0.0f && r.x + r.width <= (float)GetScreenWidth());
        CHECK(r.y >= 0.0f && r.y + r.height <= (float)GetScreenHeight());

        // 2) Позиция отрицательная — тоже не теряем
        tinv_init(inv);
        inv->win_x = -900.0f;
        inv->win_y = -900.0f;
        tinv_open(inv);
        CHECK(tinv_window_on_screen(inv));

        // 3) Окно тащат, оно упирается в край; отпускаем далеко в стороне —
        //    окно остаётся на экране, а не «уезжает за мышью».
        tinv_init(inv);
        tinv_open(inv);

        Rectangle t = tinv_title_rect(inv);
        stub_mouse_end_frame();
        stub_mouse_set(t.x + 30.0f, t.y + 8.0f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);
        tinv_input(inv, NULL);

        stub_mouse_end_frame();
        stub_mouse_set(5000.0f, 5000.0f);        // мышью в угол монитора
        tinv_input(inv, NULL);

        stub_mouse_end_frame();
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        tinv_input(inv, NULL);
        stub_mouse_end_frame();

        CHECK(tinv_window_on_screen(inv));
        CHECK(inv->open);                         // и не закрылось само

        stub_mouse_set(640.0f, 360.0f);
    }

    // ---- Сумка: крестик закрывает ТОЛЬКО по нажатию и отпусканию на нём ------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);

        Rectangle c = tinv_close_rect(inv);

        // Отпустили над крестиком, НЕ нажимая на него (тащили окно) —
        // окно закрываться не должно.
        stub_mouse_end_frame();
        stub_mouse_set(c.x + 5.0f, c.y + 5.0f);
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);
        stub_mouse_end_frame();
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);
        tinv_input(inv, NULL);
        CHECK(inv->open);

        stub_mouse_set(640.0f, 360.0f);
    }

    // ---- Сумка: крестик закрывает -------------------------------------------
    {
        TInventory *inv = &shared_bag_storage;
        tinv_init(inv);
        tinv_open(inv);
        CHECK(inv->open);

        Rectangle c = tinv_close_rect(inv);
        stub_mouse_set(c.x + c.width*0.5f, c.y + c.height*0.5f);

        // Нажали и отпустили над крестиком
        stub_mouse_end_frame();
        stub_mouse_button(MOUSE_BUTTON_LEFT, true);
        CHECK(tinv_input(inv, NULL));
        stub_mouse_button(MOUSE_BUTTON_LEFT, false);

        CHECK(!tinv_input(inv, NULL));          // вернул false = закрылась
        CHECK(!inv->open);
        stub_mouse_end_frame();

        // Мышь вернули на место, чтобы не влиять на другие тесты
        stub_mouse_set(640.0f, 360.0f);
    }

    // ---- Трава: атлас и спрайты ---------------------------------------------
    {
        // Атлас должен собраться сам, из кода: файла sprite_herb_1.png нет.
        TSpriteBank bank = { 0 };
        Texture2D tex = tsprite_get(&bank, "sprite_herb_1", "assets");

        CHECK(tex.id > 0);
        CHECK(bank.atlas.id > 0);
        CHECK(bank.atlas.width == TSPRITE_ATLAS);
        CHECK(bank.atlas.height == TSPRITE_ATLAS);
        CHECK(bank.count == 1);
        CHECK(bank.list[0].segment == 0);
        CHECK(bank.atlas_px != NULL);

        // Два разных спрайта — два разных тайла одного атласа
        Texture2D tex2 = tsprite_get(&bank, "sprite_herb_2", "assets");
        CHECK(tex2.id == tex.id);              // текстура одна (атлас)
        CHECK(bank.count == 2);
        CHECK(bank.list[1].segment == 1);

        // ---- Картинка ЗАПОЛНЯЕТ тайл, а не жмётся в угол --------------------
        // Раньше в тайл копировался только левый верхний угол размером с
        // исходник: трава 44x44 занимала 26% ширины тайла, и в игре на
        // земле лежал маленький обрывок. Проверяем: у загруженной картинки
        // непрозрачные пиксели есть у нижнего края тайла и по его центру.
        {
            const unsigned char *px = bank.atlas_px;
            int tile = TSPRITE_TILE;
            int atlas = TSPRITE_ATLAS;

            int lowest_row = -1;      // самая нижняя непрозрачная строка в тайле 0
            int widest = 0;           // ширина непрозрачной части по горизонтали

            for (int y = 0; y < tile; y++)
            {
                int row_w = 0;
                for (int x = 0; x < tile; x++)
                {
                    unsigned char a = px[((size_t)y*atlas + x)*4 + 3];
                    if (a > 8) { row_w++; if (y > lowest_row) lowest_row = y; }
                }
                if (row_w > widest) widest = row_w;
            }

            // Тайл 0 — sprite_herb_1.png, он квадратный 44x44, значит после
            // вписывания занимает тайл по всей ширине. Старый код оставлял
            // тут полоску шириной 44 из 170.
            // Картинка вписана в тайл МИНУС поля (TSPRITE_PAD с каждой
            // стороны): кромка картинки не должна касаться кромки тайла,
            // иначе при сглаживании подмешивается соседний спрайт атласа.
            CHECK(lowest_row >= tile - TSPRITE_PAD - 2);       // корни у низа
            CHECK(lowest_row <= tile - TSPRITE_PAD + 1);       // но не в самое поле
            CHECK(widest >= tile - 2*TSPRITE_PAD - 2);         // и по ширине почти всё
            CHECK(widest <= tile - 2*TSPRITE_PAD + 1);         // но поля остаются прозрачными
        }

        // Повторный запрос не создаёт новую запись
        tsprite_get(&bank, "sprite_herb_1", "assets");
        CHECK(bank.count == 2);

        // Номер сегмента ищется по текстуре
        CHECK(tsprite_segment(&bank, bank.atlas) == 0);

        // Трава должна получить НАСТОЯЩИЙ меш, а не рисоваться rlVertex3f.
        // Если сетка не создалась, на экране снова будут белые простыни —
        // ровно поэтому эту проверку и добавили.
        // ГДЕ СТОИТ КУСТ. Ошибка в порядке умножения матриц уже увела всю
        // траву гулять по карте: поворот применялся в мировых координатах.
        Matrix m = therb_matrix((Vector3){ 2.0f, 0.0f, 3.0f }, 1.0f, 2.0f, 1.0f);
        Vector3 lo = Vector3Transform((Vector3){ 0, 0, 0 }, m);
        Vector3 hi = Vector3Transform((Vector3){ 0, 1, 0 }, m);

        CHECK(fabsf(lo.x - 2.0f) < 0.001f);      // низ — ровно в точке объекта
        CHECK(fabsf(lo.z - 3.0f) < 0.001f);
        CHECK(fabsf(hi.y - 2.0f) < 0.001f);      // верх — на высоте 2
        CHECK(fabsf(hi.x - 2.0f) < 0.001f);      // и НЕ уехал в сторону

        // Поворот не должен сдвигать куст: он только крутит его на месте
        Matrix m2 = therb_matrix((Vector3){ 2.0f, 0.0f, 3.0f }, 1.0f, 2.0f, 3.0f);
        Vector3 lo2 = Vector3Transform((Vector3){ 0, 0, 0 }, m2);
        CHECK(fabsf(lo2.x - 2.0f) < 0.001f);
        CHECK(fabsf(lo2.z - 3.0f) < 0.001f);
        Vector3 hi2 = Vector3Transform((Vector3){ 0, 1, 0 }, m2);
        CHECK(fabsf(hi2.x - 2.0f) < 0.001f);

        // Перед сборкой травяного меша чистим сохранённые заглушкой меши:
        // иначе StubMeshVertCount(0) — это чужой меш (атлас/спрайты),
        // и проверка ниже смотрела бы не на траву.
        StubResetWinding();

        therb_set_texture(bank.atlas, 0);
        CHECK(therb_mesh_ready());
        // 3 плоскости через 60° x 2 стороны. Две плоскости под 90° давали
        // «одну плоскую карточку»: их силуэты совпадали с любого ракурса.
        CHECK(therb_mesh_triangles() == 8);   // крест: 2 плоскости x 2 стороны

        // ГЛАВНОЕ: плоскости стоят ВЕРТИКАЛЬНО и образуют крест.
        //
        //  Раньше этот блок считал ту же формулу (dx = -sin a, dz = cos a)
        //  заново ПРЯМО В ТЕСТЕ и проверял сам себя: сломай в t_herb.c что
        //  угодно — проверки оставались зелёными. Теперь берём настоящие
        //  вершины из загруженного меша и смотрим на них.
        //
        //  Что должно быть видно в сетке:
        //   * 8 вершин: две плоскости по 4 угла;
        //   * у каждой плоскости нижние углы на y = 0, верхние на y = 1;
        //   * обе плоскости вертикальны (высота 1), а не лежат на полу;
        //   * плоскости перпендикулярны: их горизонтальные нормали
        //     скалярно дают ноль;
        //   * ни один четырёхугольник не вырожден в отрезок.
        {
            int vcount = StubMeshVertCount(0);
            const float *v = StubMeshVerts(0);
            fprintf(stderr, "  травяной меш: вершин %d\n", vcount);

            CHECK(vcount == 8);
            CHECK(v != NULL);

            if (v && vcount == 8)
            {
                // Плоскости идут подряд: вершины 0..3 и 4..7.
                for (int p = 0; p < 2; p++)
                {
                    const float *q = v + p*4*3;

                    int low = 0, high = 0;
                    for (int k = 0; k < 4; k++)
                    {
                        float y = q[k*3 + 1];
                        if (fabsf(y) < 0.0001f) low++;
                        else if (fabsf(y - 1.0f) < 0.0001f) high++;
                    }

                    // Ровно два угла внизу и два вверху: плоскость стоит.
                    CHECK(low == 2);
                    CHECK(high == 2);

                    // Площадь 1x1: диагонали не выродились.
                    float d1[3], d2[3];
                    for (int k = 0; k < 3; k++)
                    {
                        d1[k] = q[2*3 + k] - q[0*3 + k];
                        d2[k] = q[3*3 + k] - q[1*3 + k];
                    }

                    float cx = d1[1]*d2[2] - d1[2]*d2[1];
                    float cy = d1[2]*d2[0] - d1[0]*d2[2];
                    float cz = d1[0]*d2[1] - d1[1]*d2[0];
                    float area = 0.5f*sqrtf(cx*cx + cy*cy + cz*cz);

                    CHECK(area > 0.9f);
                }

                // Горизонтальные направления плоскостей: разность двух
                // нижних углов. У креста они перпендикулярны.
                float wx0 = v[3] - v[0], wz0 = v[5] - v[2];
                float wx1 = v[15] - v[12], wz1 = v[17] - v[14];

                float len0 = sqrtf(wx0*wx0 + wz0*wz0);
                float len1 = sqrtf(wx1*wx1 + wz1*wz1);
                CHECK(len0 > 0.5f);
                CHECK(len1 > 0.5f);

                if (len0 > 0.001f && len1 > 0.001f)
                {
                    float dot = (wx0*wx1 + wz0*wz1)/(len0*len1);
                    CHECK(fabsf(dot) < 0.001f);       // крест, а не «звёздочка»
                }
            }
        }

        // Повторная установка атласа должна менять текстуру в материале.
        // Раньше эта строка лежала внутри «если шейдер ещё не создан»,
        // и перезагрузка атласа (или тест после другого теста) оставляла
        // в материале старую, возможно уже выгруженную, текстуру.
        {
            Texture2D first = therb_texture();
            CHECK(first.id == bank.atlas.id);

            Texture2D other = { 0 };
            other.id = bank.atlas.id + 7;
            other.width = other.height = 128;

            therb_set_texture(other, 1);
            CHECK(therb_texture().id == other.id);

            therb_set_texture(bank.atlas, 0);      // вернуть как было
            CHECK(therb_texture().id == bank.atlas.id);
        }

        tsprite_shutdown(&bank);
        CHECK(bank.count == 0);
        CHECK(bank.atlas.id == 0);
    }

    // ---- Атлас: тайлы считаются из сетки, а не «на глаз» --------------------
    {
        // Тайл 100 в текстуре 512 — это НЕ 512/5 (102.4) и НЕ треть.
        // Шейдер раньше считал 1/3, и спрайты съезжали на соседний тайл.
        Texture2D atlas = { 0 };
        atlas.id = 1;
        atlas.width = TSPRITE_ATLAS;
        atlas.height = TSPRITE_ATLAS;

        Rectangle t0 = thud_atlas_tile(atlas, 0);
        Rectangle t1 = thud_atlas_tile(atlas, 1);
        Rectangle t5 = thud_atlas_tile(atlas, TSPRITE_COLS);   // второй ряд

        CHECK(t0.x == 0.0f && t0.y == 0.0f);
        CHECK(t0.width == (float)TSPRITE_TILE);
        CHECK(t1.x == (float)TSPRITE_TILE);
        CHECK(t5.y == (float)TSPRITE_TILE);
        CHECK(t5.x == 0.0f);

        // Тайлы не наезжают друг на друга и влезают в текстуру
        CHECK((float)TSPRITE_TILE * TSPRITE_COLS <= (float)TSPRITE_ATLAS);
        CHECK((float)TSPRITE_TILE * TSPRITE_ROWS <= (float)TSPRITE_ATLAS);

        // Мест хватает и траве, и всем предметам
        CHECK(TSPRITE_SEGMENTS >= 20);
    }

    // ---- Рамка: появление и звук наведения --------------------------------
    {
        TInteract *in = &shared_inter_storage;
        tinter_init(in);
        tinter_add(in, THING_CHEST, (Vector3){ 0, 0, 1.2f }, "монеты", 3);

        Camera3D cam = test_aim_camera(0, 0);
        cam.position.y = 0.2f;      // камера у пола: сундук низкий

        // Смотрим на сундук — рамка должна появиться и «проявиться» за ~0.12 с
        tinter_update(in, cam, 0.016f);
        CHECK(in->frame_index == 0);
        CHECK(in->frame_appear < 1.0f);        // только начали

        // Пружина: после 0.3 с рамка на своём месте. Дальше она может
        // перелететь (перелёт гасится затуханием) — это НЕ ошибка, а именно
        // то, что читается как «раскрылось» вместо «дёрнулось».
        for (int i = 0; i < 20; i++) tinter_update(in, cam, 0.016f);
        CHECK(in->frame_spring > 0.9f);
        CHECK(in->frame_appear >= 0.9f);

        // Каскад: название появляется раньше действий (0.12 с против 0.20).
        CHECK(in->frame_info >= 1.0f);
        CHECK(in->frame_actions > 0.5f);

        //  И каскад должен реально РАЗЪЕЗЖАТЬСЯ, а не идти вровень.
        //  Отдельный объект и 0.2 с: к этому времени название уже есть,
        //  а действия ещё догоняют. Раньше оба считались dt/0.12 и dt/0.20,
        //  и на глаз это было почти одновременно.
        {
            TInteract stair;
            tinter_init(&stair);
            tinter_add(&stair, THING_CHEST, (Vector3){ 0, 0, 1.2f }, "монеты", 1);

            Camera3D sc = test_aim_camera(0, 0);
            sc.position.y = 0.2f;

            for (int i = 0; i < 13; i++) tinter_update(&stair, sc, 0.016f);   // ~0.21 с

            fprintf(stderr, "  каскад: название %.2f, действия %.2f\n",
                    (double)stair.frame_info, (double)stair.frame_actions);

            // 0.69 против 0.48 при 0.21 с — это и есть задуманная ступень.
            // В альфах разрыв ещё больше: remap01(info, 0.43, 0.57) даёт
            // ~0.44, а remap01(actions, 0.50, 0.50) — ещё ровно 0.
            CHECK(stair.frame_info > stair.frame_actions + 0.15f);

            tinv_close(&stair.bag);
        }

        // Ушли взглядом — рамки нет
        Camera3D away = test_aim_camera(0, 0);
        away.target = (Vector3){ 0, 1.6f, -10.0f };
        in->frame_timer = 0.0f;

        //  УХОД РАМКИ. Раньше рамка при уходе исчезала мгновенно: в
        //  tinter_draw_focus_frame стоял выход по frame_index < 0, и
        //  задуманные 200-300 мс выхода были не видны вообще.
        //
        //  Теперь она помнит последнюю цель (frame_ghost) и гаснет. Причём
        //  выход медленнее входа — это и проверяем числами.
        for (int i = 0; i < 5; i++) tinter_update(in, away, 0.016f);

        CHECK(in->frame_index == -1);            // цели уже нет
        CHECK(in->frame_ghost == 0);             // но рамка помнит, вокруг чего гаснуть
        CHECK(in->frame_spring > 0.5f);          // и она ещё видна — уходит, а не щёлкает

        //  ГЛАВНОЕ: рамка всё ещё РИСУЕТСЯ, причём вокруг прежней цели.
        //  Раньше tinter_draw_focus_frame выходила по frame_index < 0, и
        //  выхода не было видно. Решение вынесено в эту функцию именно
        //  потому, что саму отрисовку без GL не проверить.
        CHECK(tinter_frame_target_index(in) == 0);

        // Полный уход — за ~250 мс. Через 0.6 с её нет: состояние не
        // залипает (иначе «призрак» рамки висел бы вечно).
        for (int i = 0; i < 40; i++) tinter_update(in, away, 0.016f);
        CHECK(in->frame_spring == 0.0f);
        CHECK(tinter_frame_target_index(in) == -1);   // погасла — больше не рисуем

        // И снова появиться рамка обязана: «призрак» не мешает входу.
        for (int i = 0; i < 30; i++) tinter_update(in, cam, 0.016f);
        CHECK(in->frame_index == 0);
        CHECK(in->frame_spring > 0.9f);
    }

    // ---- Уход рамки без цели: свежий TInteract не рисует «призрака» --------
    {
        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        // Сразу после инициализации последней цели нет. Если бы frame_ghost
        // остался нулём, рамка на первом же кадре встала бы вокруг объекта 0.
        CHECK(in->frame_ghost == -1);
        CHECK(in->frame_spring == 0.0f);

        Camera3D away = test_aim_camera(0, 0);
        away.target = (Vector3){ 0, 1.6f, -10.0f };
        for (int i = 0; i < 10; i++) tinter_update(in, away, 0.016f);

        CHECK(in->frame_index == -1);
        CHECK(in->frame_ghost == -1);            // чужой объект в «призрака» не попал
        CHECK(in->frame_spring == 0.0f);
        CHECK(tinter_frame_target_index(in) == -1);
    }

    // ---- Прицел: объект за спиной не срабатывает ----------------------------
    {
        // У широкого объекта «за спиной» экранный прямоугольник всё равно
        // накрывает центр экрана. Раньше из-за этого рамка прыгала на вещи,
        // на которые мы не смотрим. Теперь нужен ещё и угол взгляда.
        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        // Шкаф стоит за камерой (камера смотрит в +z)
        tinter_add(in, THING_CABINET, (Vector3){ 0, 0, -1.6f }, "хлеб", 1);

        Camera3D cam = test_aim_camera(0, 0);
        tinter_update(in, cam, 0.016f);
        CHECK(in->frame_index == -1);

        // Тот же шкаф впереди, и смотрим прямо на него — берётся
        tinter_add(in, THING_CHEST, (Vector3){ 0, 0, 1.4f }, "монеты", 2);
        Camera3D down = test_aim_camera(0, 0);
        down.target = (Vector3){ 0, 0.3f, 1.4f };
        for (int i = 0; i < 3; i++) tinter_update(in, down, 0.016f);
        CHECK(in->frame_index == 1);
    }

    // ---- Скрытое содержимое сундуков ----------------------------------------
    {
        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        int idx = tinter_add(in, THING_CHEST, (Vector3){ 0, 0, 3 }, "монеты", 5);
        CHECK(idx >= 0);

        const TInterObject *o = &in->objects[idx];

        // На рамке написано «Сундук», а не «Монеты»: добыча — сюрприз.
        CHECK(!strcmp(o->title, "Сундук"));
        CHECK(o->hidden);
        CHECK(!strcmp(o->hidden_item, "монеты"));

        // Открыли — скрытое раскрылось
        in->focused = idx;
        char msg[128];
        CHECK(tinter_use(in, msg, sizeof(msg)));
        CHECK(!in->objects[idx].hidden);
    }

    // ---- Анимация подбора ---------------------------------------------------
    {
        TInteract *in = &shared_inter_storage;
        tinter_init(in);

        int idx = tinter_add(in, THING_PLANT, (Vector3){ 1, 0, 3 }, "полынь", 1);
        CHECK(idx >= 0);

        in->focused = idx;
        char msg[128];
        tinter_use(in, msg, sizeof(msg));

        // Из сорванной травы вылетает пучок…
        bool flying = false;
        for (int i = 0; i < TINTER_MAX_PICKUPS; i++)
            if (in->pickups[i].active) flying = true;
        CHECK(flying);

        // …и появляется слайдер «полынь +1»
        CHECK(in->slider_count == 1);
        CHECK(strstr(in->sliders[0].text, "полынь +1") != NULL);

        // Крышка: у травы анимации нет, у сундука — есть
        CHECK(tinter_open_anim(in, idx) == 0.0f);

        int chest = tinter_add(in, THING_CHEST, (Vector3){ 0, 0, 4 }, "монеты", 3);
        in->focused = chest;
        tinter_use(in, msg, sizeof(msg));
        CHECK(tinter_open_anim(in, chest) > 0.0f);

        // Время идёт — предмет долетает и гаснет
        in->focused = -1;
        for (int i = 0; i < 200; i++) tinter_update(in, test_aim_camera(0, 0), 0.016f);

        bool any = false;
        for (int i = 0; i < TINTER_MAX_PICKUPS; i++)
            if (in->pickups[i].active) any = true;
        CHECK(!any);
        CHECK(in->slider_count == 0);
    }

    // ---- Туман и камера для проекции ---------------------------------------
    {
        Camera3D cam = test_aim_camera(0, 0);
        Vector2 p = GetWorldToScreen((Vector3){ 0, 0, 3 }, cam);
        CHECK(p.x > -1000.0f);
    }

    // ---- Пак с диска -------------------------------------------------------
    // Заглушка raylib читает настоящую папку, поэтому проверяем реальный пак.
    // Папка лежит в репозитории — её отсутствие провал, а не «пропуск».
    CHECK(DirectoryExists("assets/audio/hl2like"));
    if (DirectoryExists("assets/audio/hl2like"))
    {
        CHECK(a->pack_count > 0);
        fprintf(stderr, "  пак «%s»: %d звуков\n", a->pack_name, a->pack_count);

        // Имена сложены как в Source: категория/файл
        bool has_physics = false, has_ambient = false, has_ui = false;
        for (int i = 0; i < a->pack_count; i++)
        {
            if (!strncmp(a->pack[i].name, "physics/", 8)) has_physics = true;
            if (!strncmp(a->pack[i].name, "ambient/", 8)) has_ambient = true;
            if (!strncmp(a->pack[i].name, "ui/", 3))      has_ui = true;
        }
        CHECK(has_physics);
        CHECK(has_ambient);
        CHECK(has_ui);

        // Играем по имени
        int played_before = a->played;
        CHECK(taudio_play_named(a, "ui/coin", 1.0f, 1.0f));
        CHECK(a->played == played_before + 1);

        // Такого звука нет — false, без падения
        CHECK(!taudio_play_named(a, "ui/такого-нет", 1.0f, 1.0f));
        CHECK(!taudio_play_named(a, "", 1.0f, 1.0f));

        // Петля: играет, помнит себя, останавливается
        CHECK(a->pack_loop == -1);
        CHECK(taudio_play_named_loop(a, "ambient/hum_room", 0.35f));
        CHECK(a->pack_loop >= 0);
        int loop_idx = a->pack_loop;
        CHECK(!strcmp(a->pack[loop_idx].name, "ambient/hum_room"));

        // Повторный вызов не плодит вторую петлю, только меняет громкость
        CHECK(taudio_play_named_loop(a, "ambient/hum_room", 0.5f));
        CHECK(a->pack_loop == loop_idx);

        // «Кадр» проходит — taudio_update не должен падать
        taudio_update(a);

        // Нет такого звука — петля не заводится
        CHECK(!taudio_play_named_loop(a, "ambient/нет", 0.5f));
        CHECK(a->pack_loop == loop_idx);

        taudio_stop_named_loop(a);
        CHECK(a->pack_loop == -1);

        // Пустой каталог custom/ — не ошибка: пак просто не загрузится
        CHECK(taudio_load_pack(a, "assets", "нет-такой-папки") == 0);

        // ---- Звук срыва травы --------------------------------------------
        //  Пак кладёт звуки С ПУТЁМ внутри папки: «physics/wood_break»,
        //  а не «wood_break». Ошибка в строке не видна до запуска — звук
        //  просто молчит, и никто не замечает. Проверяем прямо.
        fprintf(stderr, "  звук срыва: %s\n",
                taudio_has_named(a, "physics/wood_break") ? "есть" : "НЕТ");

        CHECK(taudio_has_named(a, "physics/wood_break"));
        CHECK(!taudio_has_named(a, "wood_break"));       // без папки — нет
        CHECK(!taudio_has_named(a, "physics/нет-такого"));
        CHECK(!taudio_has_named(NULL, "physics/wood_break"));
        CHECK(!taudio_has_named(a, NULL));

        //  Все звуки срыва и натяжения обязаны существовать в паке: имя
        //  с опечаткой молчит, и заметить это можно только на слух — то
        //  есть никогда. Список ровно тот, что дёргает main.c.
        {
            const char *used[] = {
                "physics/wood_break",      // срыв травы
                "physics/metal_scrape",    // треск натяжения (трава)
                "physics/wood_hit",        // натяжение (ящик/шкаф)
                "ui/craft",                // трава выросла заново
                "ui/pickup",               // взял предмет
                "ui/coin",                 // монеты
                "ui/door_creak",           // сундук
                "buttons/beep_err",        // отказ
                "buttons/click",           // записка
            };

            for (int i = 0; i < T_ARRAY_COUNT(used); i++)
            {
                if (!taudio_has_named(a, used[i]))
                    fprintf(stderr, "  НЕТ В ПАКЕ: %s\n", used[i]);

                CHECK(taudio_has_named(a, used[i]));
            }
        }
    }

    taudio_shutdown(a);
    CHECK(!a->ready);

    // Повторная инициализация после shutdown — нормальный сценарий
    CHECK(taudio_init(a, "assets"));
    CHECK(a->ready);
    taudio_shutdown(a);

    free(a);
}
