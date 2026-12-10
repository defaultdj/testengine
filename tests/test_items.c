// =============================================================================
//  tests/test_items.c — сумка, здоровье, крафт, группы предметов, торговля
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Сумка --------------------------------------------------------------------
void test_inventory(void)
{
    fprintf(stderr, "\n[сумка]\n");

    tinv_init_defs();

    // Таблица предметов
    const TItemDef *herb = tinv_def("трава");
    CHECK(herb != NULL);
    CHECK(herb->cat == TINV_CAT_HERB);
    CHECK(herb->usable);
    CHECK(herb->heal > 0);
    CHECK(tinv_def("такого нет") == NULL);
    CHECK(!strcmp(tinv_cat_name(TINV_CAT_CURRENCY), "деньги"));

    TInventory *inv = malloc(sizeof(TInventory));
    tinv_init(inv);
    CHECK(inv->used == 0);
    CHECK(tinv_free_slots(inv) == TINV_SLOTS);
    CHECK(tinv_count(inv, "трава") == 0);

    // Складывание в одну клетку
    CHECK(tinv_add(inv, "трава", 3));
    CHECK(tinv_add(inv, "трава", 2));
    CHECK(tinv_count(inv, "трава") == 5);
    CHECK(inv->used == 1);

    // Разные вещи — разные клетки
    CHECK(tinv_add(inv, "монеты", 15));
    CHECK(inv->used == 2);
    CHECK(inv->slots[0].count == 5);
    CHECK(!strcmp(inv->slots[1].name, "монеты"));

    // Переполнение клетки уходит в следующую
    tinv_init(inv);
    CHECK(tinv_add(inv, "трава", TINV_STACK + 10));
    CHECK(tinv_count(inv, "трава") == TINV_STACK + 10);
    CHECK(inv->used == 2);

    // Вычитание
    CHECK(tinv_add(inv, "трава", -(TINV_STACK + 10)));
    CHECK(tinv_count(inv, "трава") == 0);
    CHECK(inv->used == 0);

    // Нельзя забрать больше, чем есть
    tinv_add(inv, "бинт", 2);
    CHECK(!tinv_consume(inv, "бинт", 3));
    CHECK(tinv_count(inv, "бинт") == 2);
    CHECK(tinv_consume(inv, "бинт", 2));
    CHECK(tinv_count(inv, "бинт") == 0);

    // Полная сумка
    tinv_init(inv);
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        char nm[16];
        snprintf(nm, sizeof(nm), "вещь%d", i);
        CHECK(tinv_add(inv, nm, 1));
    }
    CHECK(tinv_free_slots(inv) == 0);
    CHECK(!tinv_add(inv, "лишняя", 1));   // не влезло
    CHECK(inv->used == TINV_SLOTS);

    // Уплотнение: дырки закрываются
    tinv_init(inv);
    tinv_add(inv, "трава", 1);
    tinv_add(inv, "монеты", 1);
    tinv_add(inv, "бинт", 1);
    inv->slots[0].count = 0;      // дырка в начале
    tinv_compact(inv);
    CHECK(inv->used == 2);
    CHECK(!strcmp(inv->slots[0].name, "монеты"));
    CHECK(!strcmp(inv->slots[1].name, "бинт"));

    // Открытие/закрытие
    tinv_init(inv);
    tinv_add(inv, "бинт", 1);
    tinv_open(inv);
    CHECK(inv->open);
    CHECK(inv->holding == -1);
    CHECK(inv->menu_mode == TINV_MENU_NONE);

    // Закрытие
    tinv_close(inv);
    CHECK(!inv->open);

    // Сумка через взаимодействие: те же числа, что и раньше
    TInteract inter;
    tinter_init(&inter);
    tinter_add_item(&inter, "трава", 4);
    CHECK(tinter_count(&inter, "трава") == 4);
    CHECK(inter.bag.used == 1);

    free(inv);
}

// --- Здоровье, раны, гной ------------------------------------------------------
void test_health(void)
{
    fprintf(stderr, "\n[здоровье и раны]\n");

    THealth *h = malloc(sizeof(THealth));
    thealth_init(h, 100.0f);

    CHECK(h->hp == 100.0f);
    CHECK(h->wounds == 0);
    CHECK(!thealth_has_wounds(h));
    CHECK(!thealth_needs_bandage(h));
    CHECK(!strcmp(thealth_state_text(h), ""));

    // Урон + рана
    thealth_damage(h, 30.0f, 2);
    CHECK(h->hp == 70.0f);
    CHECK(h->wounds == 2);
    CHECK(thealth_has_wounds(h));
    CHECK(thealth_needs_bandage(h));
    fprintf(stderr, "  после урона: hp %.0f, ран %d, гной %.2f\n",
            h->hp, h->wounds, thealth_dirt_total(h));

    // Гной растёт, пока рана не перевязана, и съедает здоровье
    float hp_before = h->hp;
    for (int i = 0; i < 60; i++) thealth_update(h, 0.5f);   // 30 секунд
    CHECK(h->dirt[0] > 0.1f);
    CHECK(h->hp < hp_before);
    fprintf(stderr, "  через 30 с без бинта: hp %.1f, гной %.2f\n",
            h->hp, thealth_dirt_total(h));

    // Бинт НЕ лечит: здоровье не растёт, но гной перестаёт расти
    float hp_at_bandage = h->hp;
    int bandaged = thealth_bandage(h);
    CHECK(bandaged >= 0);
    CHECK(h->hp == hp_at_bandage);            // здоровье не изменилось
    CHECK(h->bandaged[bandaged]);

    float dirt_at_bandage = h->dirt[bandaged];
    for (int i = 0; i < 20; i++) thealth_update(h, 0.5f);
    CHECK(h->dirt[bandaged] < dirt_at_bandage);   // гной уменьшается

    // Второй бинт на уже перевязанную рану
    int second = thealth_bandage(h);
    CHECK(second >= 0);
    CHECK(second != bandaged);
    CHECK(!thealth_needs_bandage(h));             // обе перевязаны
    CHECK(thealth_bandage(h) == -1);

    // Восстановление здоровья со временем: давно не били, ран с гноем нет
    THealth *h2 = malloc(sizeof(THealth));
    thealth_init(h2, 100.0f);
    thealth_damage(h2, 40.0f, 1);
    thealth_bandage(h2);

    float hp2 = h2->hp;
    for (int i = 0; i < 120; i++) thealth_update(h2, 0.5f);   // 60 секунд
    CHECK(h2->hp > hp2);
    fprintf(stderr, "  после перевязки и 60 с: hp %.1f\n", h2->hp);

    // Зелье лечит сразу и снимает гной
    THealth *h3 = malloc(sizeof(THealth));
    thealth_init(h3, 100.0f);
    thealth_damage(h3, 50.0f, 1);
    CHECK(h3->dirt[0] > 0.0f);
    float before = h3->dirt[0];
    thealth_heal(h3, 30.0f);
    CHECK(h3->hp == 80.0f);
    // Гной снимает НАСТОЯЩАЯ функция, а не тест руками. Раньше здесь стояло
    // h3->dirt[0] *= 0.35f — строка из боевого кода, скопированная в тест:
    // сломайся настойка, тест остался бы зелёным.
    thealth_cure(h3, 0.35f);
    CHECK(h3->dirt[0] < before);
    CHECK(fabsf(h3->dirt[0] - before*0.35f) < 0.001f);
    CHECK(h3->bar_timer > 0.0f);       // и полоска взвелась

    // Повторное снятие не уводит гной в минус и не трогает зажившее.
    thealth_cure(h3, 0.35f);
    CHECK(h3->dirt[0] >= 0.0f);

    // Здоровье не уходит выше максимума и ниже нуля
    thealth_heal(h3, 999.0f);
    CHECK(h3->hp == 100.0f);
    thealth_damage(h3, 999.0f, 0);
    CHECK(h3->hp == 0.0f);
    CHECK(!strcmp(thealth_state_text(h3), "мёртв"));

    // Раны не бесконечны
    THealth *h4 = malloc(sizeof(THealth));
    thealth_init(h4, 100.0f);
    thealth_damage(h4, 10.0f, 99);
    CHECK(h4->wounds == THEALTH_MAX_WOUNDS);

    free(h);
    free(h2);
    free(h3);
    free(h4);
}

// --- Крафт --------------------------------------------------------------------
void test_craft(void)
{
    fprintf(stderr, "\n[крафт]\n");

    tinv_init_defs();

    CHECK(tinv_recipe_count() >= 5);
    CHECK(tinv_recipe(0) != NULL);
    CHECK(tinv_recipe(999) == NULL);

    // Рецепт находится в обе стороны
    const TRecipe *r = tinv_find_recipe("ткань", "спирт");
    CHECK(r != NULL);
    CHECK(!strcmp(r->result, "бинт"));
    CHECK(tinv_find_recipe("спирт", "ткань") == r);
    CHECK(tinv_find_recipe("трава", "ключ") == NULL);

    TInventory *inv = malloc(sizeof(TInventory));
    tinv_init(inv);

    // Без ингредиентов — не выйдет
    char res[64];
    CHECK(!tinv_craft(inv, "ткань", "спирт", res, sizeof(res)));
    CHECK(inv->message[0] != '\0');

    // С ингредиентами — выйдет, оба тратятся
    tinv_add(inv, "ткань", 2);
    tinv_add(inv, "спирт", 2);
    CHECK(tinv_craft(inv, "ткань", "спирт", res, sizeof(res)));
    CHECK(!strcmp(res, "бинт"));
    CHECK(tinv_count(inv, "ткань") == 1);
    CHECK(tinv_count(inv, "спирт") == 1);
    CHECK(tinv_count(inv, "бинт") == 2);   // рецепт даёт сразу пару бинтов
    fprintf(stderr, "  ткань + спирт = %s (бинтов %d)\n", res, tinv_count(inv, "бинт"));

    // Цепочка для настойки: сосуд + спирт -> основа, основа + полынь -> настойка
    tinv_init(inv);
    tinv_add(inv, "сосуд", 1);
    tinv_add(inv, "спирт", 1);
    tinv_add(inv, "полынь", 1);

    CHECK(tinv_craft(inv, "сосуд", "спирт", res, sizeof(res)));
    CHECK(!strcmp(res, "основа"));
    CHECK(tinv_count(inv, "основа") == 1);

    CHECK(tinv_craft(inv, "основа", "полынь", res, sizeof(res)));
    CHECK(!strcmp(res, "настойка"));
    CHECK(tinv_count(inv, "настойка") == 1);
    CHECK(tinv_count(inv, "основа") == 0);
    fprintf(stderr, "  сосуд + спирт -> основа, основа + полынь -> %s\n", res);

    // Мухомор даёт яд, а не настойку
    tinv_init(inv);
    tinv_add(inv, "основа", 1);
    tinv_add(inv, "мухомор", 1);
    CHECK(tinv_craft(inv, "основа", "мухомор", res, sizeof(res)));
    CHECK(!strcmp(res, "яд"));

    // Несовместимое
    tinv_init(inv);
    tinv_add(inv, "трава", 1);
    tinv_add(inv, "ключ", 1);
    CHECK(!tinv_craft(inv, "трава", "ключ", res, sizeof(res)));

    // --- Травы разные: одна лечит, другая калечит ---------------------------
    const TItemDef *good = tinv_def("полынь");
    const TItemDef *bad  = tinv_def("белладонна");
    CHECK(good && good->cure == 1);
    CHECK(bad && bad->heal < 0.0f);
    fprintf(stderr, "  полынь лечит гной, белладонна: %.0f hp\n", bad->heal);

    // --- Раны берутся из ядовитой травы, а не из воздуха ---------------------
    //  Раньше thealth_damage(...) вызывался только здесь и всегда с
    //  wounds_add = 0, поэтому ран в игре не появлялось НИКОГДА: бинт,
    //  гной и весь модуль здоровья были мёртвым кодом.
    {
        TInventory *inv2 = &shared_bag_storage;
        THealth h;
        tinv_init(inv2);
        thealth_init(&h, 100.0f);

        tinv_add(inv2, "мухомор", 1);
        CHECK(tinv_use(inv2, 0, &h));
        CHECK(thealth_has_wounds(&h));
        CHECK(thealth_dirt_total(&h) > 0.0f);
        CHECK(tinv_count(inv2, "мухомор") == 0);   // съеден

        // Бинт теперь есть что перевязать
        CHECK(thealth_needs_bandage(&h));
        tinv_add(inv2, "бинт", 1);
        CHECK(tinv_use(inv2, 0, &h));
        CHECK(!thealth_needs_bandage(&h));
        CHECK(tinv_count(inv2, "бинт") == 0);
    }

    // --- Полная сумка здоровья не тратит траву впустую -----------------------
    //  Было: проверялось только «здоровье полное», поэтому полынь, которой
    //  нечем помочь, всё равно съедалась.
    {
        TInventory *inv2 = &shared_bag_storage;
        THealth h;
        tinv_init(inv2);
        thealth_init(&h, 100.0f);       // полное здоровье, ран нет

        tinv_add(inv2, "полынь", 1);
        CHECK(!tinv_use(inv2, 0, &h));  // «пока не нужно»
        CHECK(tinv_count(inv2, "полынь") == 1);   // и осталась в сумке
    }

    // --- Настойка при полном здоровье, но гноящейся ране — работает ----------
    {
        TInventory *inv2 = &shared_bag_storage;
        THealth h;
        tinv_init(inv2);
        thealth_init(&h, 100.0f);

        thealth_damage(&h, 0.0f, 1);            // одна открытая рана
        h.dirt[0] = 0.8f;                       // уже гноится
        h.hp = h.hp_max;                        // а здоровье при этом полное

        CHECK(thealth_needs_bandage(&h));
        float before = thealth_dirt_total(&h);

        tinv_add(inv2, "настойка", 1);
        CHECK(tinv_use(inv2, 0, &h));
        CHECK(thealth_dirt_total(&h) < before); // гной снят
        CHECK(tinv_count(inv2, "настойка") == 0);

        // И полоска здоровья должна появиться: раньше лечили гной и на экране
        // не менялось НИЧЕГО — bar_timer никто не взводил, потому что
        // thealth_heal(0.0f) выходит на первой же строке.
        CHECK(h.bar_timer > 0.0f);
    }

    // --- Деньги отдельно от слотов -----------------------------------------
    tinv_init(inv);
    CHECK(inv->money == 0);
    tinv_add_money(inv, 15);
    CHECK(inv->money == 15);
    CHECK(inv->used == 0);            // слоты не заняты
    tinv_add_money(inv, -100);
    CHECK(inv->money == 0);

    // --- Стопка 25, а не 99 ------------------------------------------------
    CHECK(TINV_STACK == 25);
    tinv_init(inv);
    tinv_add(inv, "трава", 30);
    CHECK(tinv_count(inv, "трава") == 30);
    CHECK(inv->used == 2);            // 25 + 5

    // --- Слотов 12 ---------------------------------------------------------
    CHECK(TINV_SLOTS == 12);

    free(inv);
}

// --- Группы предметов и квест на травы -----------------------------------------
void test_groups(void)
{
    fprintf(stderr, "\n[травы скопом: квест не ломается]\n");

    tinv_init_defs();

    TInventory *inv = malloc(sizeof(TInventory));
    tinv_init(inv);

    // «травы» — это категория, а не предмет
    CHECK(tinv_category_from_name("травы") == TINV_CAT_HERB);
    CHECK(tinv_category_from_name("травы") == TINV_CAT_HERB);
    CHECK(tinv_category_from_name("деньги") == TINV_CAT_CURRENCY);
    CHECK(tinv_category_from_name("такого нет") < 0);

    // Пусто — ноль
    CHECK(tinv_count_group(inv, "травы") == 0);

    // Разные травы суммируются
    tinv_add(inv, "полынь", 1);
    tinv_add(inv, "крапива", 1);
    tinv_add(inv, "мухомор", 1);
    CHECK(tinv_count_group(inv, "травы") == 3);
    fprintf(stderr, "  полынь+крапива+мухомор = %d травы\n", tinv_count_group(inv, "травы"));

    // Не травы в счёт не идут
    tinv_add(inv, "железо", 5);
    CHECK(tinv_count_group(inv, "травы") == 3);

    // Списание группы идёт от простых трав к сложным
    CHECK(tinv_consume_group(inv, "травы", 2));
    CHECK(tinv_count_group(inv, "травы") == 1);
    CHECK(tinv_count(inv, "мухомор") == 1);      // мухомор остался
    CHECK(tinv_count(inv, "железо") == 5);       // железо не тронуто

    // Больше, чем есть — отказ
    CHECK(!tinv_consume_group(inv, "травы", 5));
    CHECK(tinv_count_group(inv, "травы") == 1);

    // --- Настоящая проверка: задание «травы x3» выполняется любой травой ---
    TQuests *q = malloc(sizeof(TQuests));
    TInteract *bag = malloc(sizeof(TInteract));

    tquests_init(q);
    tinter_init(bag);
    tquests_add(q, "травница", "Три пучка травы", "травы", 3, "монеты", 15);
    tquests_start(q, "травница");

    // Собираем три РАЗНЫЕ травы, как оно и бывает в игре
    tinter_add_item(bag, "полынь", 1);
    tinter_add_item(bag, "крапива", 1);
    tinter_add_item(bag, "мухомор", 1);

    tquests_refresh(q, bag);
    CHECK(tquests_find(q, "травница")->state == TQUEST_READY);
    fprintf(stderr, "  задание с тремя разными травами: %s\n",
            tquests_state_name(tquests_find(q, "травница")->state));

    CHECK(tquests_turn_in(q, "травница", bag));
    CHECK(tquests_find(q, "травница")->state == TQUEST_DONE);
    CHECK(tinv_count_group(&bag->bag, "травы") == 0);
    CHECK(bag->bag.money == 15);

    // Ровно то же имя предмета тоже работает (обратная совместимость)
    tquests_init(q);
    tinter_init(bag);
    tquests_add(q, "кв", "Принеси траву", "трава", 3, "бинт", 1);
    tquests_start(q, "кв");
    tinter_add_item(bag, "трава", 3);
    tquests_refresh(q, bag);
    CHECK(tquests_find(q, "кв")->state == TQUEST_READY);
    CHECK(tquests_turn_in(q, "кв", bag));
    CHECK(tinv_count(&bag->bag, "бинт") == 1);

    free(inv);
    free(q);
    free(bag);
}

// --- Торговля -------------------------------------------------------------------
void test_trade(void)
{
    fprintf(stderr, "\n[торговля]\n");

    tinv_init_defs();

    // Цены
    CHECK(tinv_buy_price("бинт") == 12);
    CHECK(tinv_sell_price("бинт") == 6);       // половина
    CHECK(tinv_buy_price("ключа нет") == 0);
    CHECK(tinv_sell_price("записка") == 0);    // нечего продавать

    TTrade *t = malloc(sizeof(TTrade));
    TInventory *inv = malloc(sizeof(TInventory));

    ttrade_init(t, "Лавка");
    CHECK(!strcmp(t->title, "Лавка"));
    CHECK(t->stock_count == 0);

    CHECK(ttrade_add_stock(t, "бинт", 2, 12));
    CHECK(ttrade_add_stock(t, "ткань", 5, 0));    // цена из таблицы предметов
    CHECK(t->stock_count == 2);
    CHECK(ttrade_stock_price(t, 1) == 4);

    tinv_init(inv);
    ttrade_open(t);
    CHECK(t->open);

    // Без денег — не купить
    CHECK(!ttrade_buy(t, inv, 0));
    CHECK(t->stock[0].count == 2);
    CHECK(strstr(t->message, "не хватает") != NULL);
    fprintf(stderr, "  без денег: %s\n", t->message);

    // С деньгами — покупается, товар кончается, деньги списываются
    tinv_add_money(inv, 30);
    CHECK(ttrade_buy(t, inv, 0));
    CHECK(inv->money == 18);
    CHECK(tinv_count(inv, "бинт") == 1);
    CHECK(t->stock[0].count == 1);

    CHECK(ttrade_buy(t, inv, 0));
    CHECK(inv->money == 6);
    CHECK(t->stock[0].count == 0);

    // Товар кончился — больше не продаётся
    CHECK(!ttrade_buy(t, inv, 0));
    CHECK(strstr(t->message, "разобрали") != NULL);

    // Продажа: платят половину
    int money_before = inv->money;
    CHECK(tinv_add(inv, "настойка", 1));
    int slot = -1;
    for (int i = 0; i < TINV_SLOTS; i++)
        if (!strcmp(inv->slots[i].name, "настойка")) { slot = i; break; }
    CHECK(slot >= 0);

    CHECK(ttrade_sell(t, inv, slot));
    CHECK(inv->money == money_before + 20);    // 40/2
    CHECK(tinv_count(inv, "настойка") == 0);
    fprintf(stderr, "  продал настойку за 20, монет стало %d\n", inv->money);

    //  Проданное остаётся У ТОРГОВЦА: прилавок — его инвентарь, а не
    //  фиксированный список. Настойка легла третьей стопкой и её можно
    //  выкупить обратно по обычной цене покупки.
    CHECK(t->stock_count == 3);
    CHECK(!strcmp(t->stock[2].name, "настойка"));
    CHECK(t->stock[2].count == 1);
    CHECK(ttrade_stock_price(t, 2) == 40);

    tinv_add_money(inv, 100);
    int money_buyback = inv->money;
    CHECK(ttrade_buy(t, inv, 2));
    CHECK(tinv_count(inv, "настойка") == 1);
    CHECK(t->stock[2].count == 0);
    CHECK(inv->money == money_buyback - 40);

    //  Полные полки: торговец отказывает, а вещь остаётся в сумке. Иначе
    //  предмет исчез бы без денег — худший вид бага в торговле.
    {
        TTrade full;
        TInventory pinv;

        ttrade_init(&full, "Лавка");
        for (int i = 0; i < TTRADE_STOCK; i++)
        {
            char nm[16];
            snprintf(nm, sizeof(nm), "вещь%d", i);
            ttrade_add_stock(&full, nm, 1, 1);
        }
        CHECK(full.stock_count == TTRADE_STOCK);

        tinv_init(&pinv);
        tinv_add(&pinv, "настойка", 1);

        CHECK(!ttrade_sell(&full, &pinv, 0));
        CHECK(tinv_count(&pinv, "настойка") == 1);
        CHECK(strstr(full.message, "некуда") != NULL);
    }

    // Пустой слот не продаётся (после продажи настойки сумка уплотнилась
    // и слот 0 занят, поэтому берём заведомо пустой — последний)
    {
        int empty = -1;
        for (int i = 0; i < TINV_SLOTS; i++)
            if (inv->slots[i].count <= 0) { empty = i; break; }
        CHECK(empty >= 0);
        CHECK(!ttrade_sell(t, inv, empty));
    }
    CHECK(!ttrade_sell(t, inv, -1));

    // Полная сумка — не покупаем, деньги НЕ списываются
    tinv_init(inv);
    tinv_add_money(inv, 100);
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        char nm[16];
        snprintf(nm, sizeof(nm), "вещь%d", i);
        tinv_add(inv, nm, 1);
    }
    CHECK(tinv_free_slots(inv) == 0);

    int money_full = inv->money;
    CHECK(!ttrade_buy(t, inv, 1));                 // ткань, слота нет
    CHECK(inv->money == money_full);               // деньги целы
    CHECK(t->stock[1].count == 5);                 // товар не списан
    CHECK(strstr(t->message, "полна") != NULL);

    ttrade_close(t);
    CHECK(!t->open);

    // Пределы
    CHECK(!ttrade_buy(t, inv, 99));
    CHECK(!ttrade_buy(t, inv, -1));

    //  Геометрия магазина — чистая функция, проверяем без GPU. Слоты
    //  обязаны лежать внутри тела своего окна, а окна — на экране: иначе
    //  клик уходит мимо и «кнопка не работает» только у игрока.
    {
        TTradeLayout L;
        ttrade_layout(1280, 720, &L);

        CHECK(L.shop.body.width > 0.0f);
        CHECK(L.shop_slots[0].x >= L.shop.body.x);
        CHECK(L.shop_slots[0].y >= L.shop.body.y);
        CHECK(L.shop_slots[TTRADE_STOCK-1].y + L.shop_slots[TTRADE_STOCK-1].height
              <= L.shop.body.y + L.shop.body.height + 0.01f);
        CHECK(L.sell_slots[TINV_SLOTS-1].y + L.sell_slots[TINV_SLOTS-1].height
              <= L.sell.body.y + L.sell.body.height + 0.01f);
        CHECK(L.shop.frame.x + L.shop.frame.width <= 1280.0f);
        CHECK(L.sell.frame.x + L.sell.frame.width <= 1280.0f);
        CHECK(L.money.y >= 0.0f && L.money.y + L.money.height <= 720.0f);

        // Узкий экран: окна сжимаются, но не уезжают за край.
        ttrade_layout(640, 480, &L);
        CHECK(L.shop.frame.x >= 0.0f);
        CHECK(L.sell.frame.x + L.sell.frame.width <= 640.0f);
        CHECK(L.shop_slots[1].x + L.shop_slots[1].width
              <= L.shop.body.x + L.shop.body.width + 0.01f);
    }

    free(t);
    free(inv);
}
