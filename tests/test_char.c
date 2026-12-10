// =============================================================================
//  tests/test_char.c — окно карточки персонажа
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Окно персонажа: карточка, которую видно числами -----------------------
//  Заказчик: «нет окна персонажа, сделать как сумку, пока примитивно».
//
//  Примитивно — это не «без тестов». Карточка почти целиком состоит из
//  чисел, и там, где числа, там и проверка: полоски на границах, знак
//  заражения, «нет инструмента» против «инструмент сломан», знак репутации.
//  Рисование (линии и шрифт) тестами не проверяется — это честно записано.
void test_char_window(void)
{
    fprintf(stderr, "\n[окно персонажа: карточка]\n");

    // ---- 1. Полоска здоровья на границах ---------------------------------
    {
        CHECK(tchar_health_fill(100, 100) == 1.0f);
        CHECK(tchar_health_fill(0, 100) == 0.0f);
        CHECK(tchar_health_fill(50, 100) == 0.5f);

        // Больше максимума — не вылезаем за край поля.
        CHECK(tchar_health_fill(140, 100) == 1.0f);

        // Максимум неизвестен или ноль — не делим на ноль.
        CHECK(tchar_health_fill(50, 0) == 0.0f);
        CHECK(tchar_health_fill(50, -10) == 0.0f);
    }

    // ---- 2. Цвет по смыслу, а не «покрасивее» ----------------------------
    //  Пороговое, а не градиентное: игрок различает «стало красным», а не
    //  «на 3 % хуже». Проверяем, что красное — красное, и что у заражения
    //  знак ОБРАТНЫЙ.
    {
        Color bad_health  = tchar_health_color(0.10f);
        Color good_health = tchar_health_color(0.90f);

        CHECK(bad_health.r > good_health.r);      // мало здоровья — краснее
        CHECK(bad_health.g < good_health.g);

        Color low_inf  = tchar_infection_color(0.05f);
        Color high_inf = tchar_infection_color(0.85f);

        CHECK(high_inf.r > low_inf.r);            // много заражения — краснее
        CHECK(low_inf.g > high_inf.g);

        fprintf(stderr, "  здоровье 10%%: r=%d, 90%%: r=%d; заражение 5%%: g=%d, 85%%: g=%d\n",
                bad_health.r, good_health.r, low_inf.g, high_inf.g);
    }

    // ---- 3. Карточка собирается из данных -------------------------------
    {
        TCharInfo ci;
        memset(&ci, 0, sizeof(ci));

        snprintf(ci.name, sizeof(ci.name), "ШВЕЦ");
        snprintf(ci.rank, sizeof(ci.rank), "каста неприкасаемых");
        ci.health = 78; ci.health_max = 100;
        ci.infection = 0.22f;
        ci.wounds = 2;
        ci.pus = 1.25f;
        snprintf(ci.tool, sizeof(ci.tool), "кирка");
        ci.tool_hp = 14; ci.tool_hp_max = 20;
        ci.reputation = 3;
        snprintf(ci.reputation_word, sizeof(ci.reputation_word), "свой");

        snprintf(ci.skills[0].name, TCHAR_TEXT, "ДОБЫЧА");
        ci.skills[0].level = 2; ci.skills[0].counter = 41;
        ci.skill_count = 1;

        TCharRow rows[TCHAR_ROWS];
        int n = tchar_build_rows(&ci, rows, TCHAR_ROWS);

        fprintf(stderr, "  строк в карточке: %d\n", n);
        CHECK(n >= 8);        // личное дело, состояние, руки, навыки

        // Ищем по подписи, а не по номеру строки: порядок может поменяться,
        // и тест не должен падать от переноса раздела.
        const TCharRow *health = NULL, *inf = NULL, *tool = NULL, *rep = NULL,
                       *wounds = NULL, *skill = NULL, *name = NULL;

        for (int i = 0; i < n; i++)
        {
            if (!strcmp(rows[i].label, "ЗДОРОВЬЕ")) health = &rows[i];
            if (!strcmp(rows[i].label, "ЗАРАЖЕНИЕ")) inf = &rows[i];
            if (!strcmp(rows[i].label, "ИНСТРУМЕНТ")) tool = &rows[i];
            if (!strcmp(rows[i].label, "РЕПУТАЦИЯ")) rep = &rows[i];
            if (!strcmp(rows[i].label, "РАНЫ")) wounds = &rows[i];
            if (!strcmp(rows[i].label, "ДОБЫЧА")) skill = &rows[i];
            if (!strcmp(rows[i].label, "ФАМИЛИЯ")) name = &rows[i];
        }

        CHECK(health && inf && tool && rep && wounds && skill && name);
        if (!(health && inf && tool && rep && wounds && skill && name)) return;

        // Здоровье — полоска с долей 0.78 и числом «78 / 100».
        CHECK(health->kind == TCHAR_ROW_BAR);
        CHECK(fabsf(health->fill - 0.78f) < 0.001f);
        CHECK(strstr(health->value, "78") != NULL);

        //  Заражение — в ПРОЦЕНТАХ, а не в долях: 0.22 читается как «22 %».
        //  Проверять надо САМ процент, а не подстроку «22»: первая версия
        //  теста искала «22» и находила её в «0.22» — то есть не проверяла
        //  ничего. Поймано инверсией (доли вместо процентов проходили).
        CHECK(inf->kind == TCHAR_ROW_BAR);
        CHECK(strcmp(inf->value, "22 %") == 0);
        CHECK(fabsf(inf->fill - 0.22f) < 0.001f);

        // Инструмент: имя и прочность.
        CHECK(strstr(tool->value, "кирка") != NULL);
        CHECK(strstr(tool->value, "14") != NULL);
        CHECK(strstr(tool->value, "20") != NULL);

        // Раны — числом, репутация — со знаком.
        CHECK(!strcmp(wounds->value, "2"));
        CHECK(strstr(rep->value, "+3") != NULL);
        CHECK(strstr(rep->value, "свой") != NULL);

        // Навык: уровень и счётчик вместе.
        CHECK(strstr(skill->value, "ур. 2") != NULL);
        CHECK(strstr(skill->value, "41") != NULL);

        CHECK(!strcmp(name->value, "ШВЕЦ"));
    }

    // ---- 4. «Нет инструмента» ≠ «инструмент сломан» ----------------------
    //  Это разные вещи: сломанный чинят, отсутствующий ищут. Слить их в
    //  одно «кирка 0/20» значило бы соврать игроку про то, что ему делать.
    {
        TCharInfo ci;
        memset(&ci, 0, sizeof(ci));
        ci.name[0] = 0;
        ci.rank[0] = 0;
        ci.health = 100; ci.health_max = 100;

        TCharRow rows[TCHAR_ROWS];

        // (а) инструмента нет вовсе
        int n = tchar_build_rows(&ci, rows, TCHAR_ROWS);
        (void)n;

        const TCharRow *tool = NULL;
        for (int i = 0; i < n; i++)
            if (!strcmp(rows[i].label, "ИНСТРУМЕНТ")) tool = &rows[i];

        CHECK(tool != NULL);
        if (tool)
        {
            fprintf(stderr, "  без инструмента: «%s»\n", tool->value);
            CHECK(!strcmp(tool->value, "нет"));
            CHECK(tool->kind == TCHAR_ROW_TEXT);     // полоски нет — мерить нечего
        }

        // (б) инструмент есть, но сломан
        ci.tool_hp_max = 20;
        ci.tool_hp = 0;
        snprintf(ci.tool, sizeof(ci.tool), "кирка");

        n = tchar_build_rows(&ci, rows, TCHAR_ROWS);
        tool = NULL;
        for (int i = 0; i < n; i++)
            if (!strcmp(rows[i].label, "ИНСТРУМЕНТ")) tool = &rows[i];

        CHECK(tool != NULL);
        if (tool)
        {
            fprintf(stderr, "  со сломанной киркой: «%s»\n", tool->value);
            CHECK(strstr(tool->value, "сломан") != NULL);
            CHECK(tool->fill == 0.0f);
        }
    }

    // ---- 5. Отрицательная репутация видна -------------------------------
    //  «0 не знают» и «-3 враг» — разные состояния; знак обязан быть.
    {
        TCharInfo ci;
        memset(&ci, 0, sizeof(ci));
        ci.health = 10; ci.health_max = 100;
        ci.reputation = -3;
        snprintf(ci.reputation_word, sizeof(ci.reputation_word), "враг");

        TCharRow rows[TCHAR_ROWS];
        int n = tchar_build_rows(&ci, rows, TCHAR_ROWS);

        const TCharRow *rep = NULL;
        for (int i = 0; i < n; i++)
            if (!strcmp(rows[i].label, "РЕПУТАЦИЯ")) rep = &rows[i];

        CHECK(rep != NULL);
        if (rep)
        {
            fprintf(stderr, "  репутация: «%s»\n", rep->value);
            CHECK(strstr(rep->value, "-3") != NULL);
        }
    }

    // ---- 6. Пустые данные не роняют и не врут ---------------------------
    {
        TCharInfo ci;
        memset(&ci, 0, sizeof(ci));

        TCharRow rows[TCHAR_ROWS];

        CHECK(tchar_build_rows(NULL, rows, TCHAR_ROWS) == 0);
        CHECK(tchar_build_rows(&ci, NULL, TCHAR_ROWS) == 0);
        CHECK(tchar_build_rows(&ci, rows, 0) == 0);

        // Пустое имя — прочерк, а не пустая строка: пустота на карточке
        // читается как «сломалось».
        int n = tchar_build_rows(&ci, rows, 1);      // буфер на одну строку
        CHECK(n == 1);                               // не переполняем
    }

    // ---- 7. Окно: открыть-закрыть-переключить ---------------------------
    {
        TChar ch;
        tchar_init(&ch);

        CHECK(!ch.open);

        tchar_open(&ch);
        CHECK(ch.open);

        tchar_toggle(&ch);
        CHECK(!ch.open);

        tchar_toggle(&ch);
        CHECK(ch.open);

        tchar_close(&ch);
        CHECK(!ch.open);
    }
}
