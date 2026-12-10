// =============================================================================
//  tests/test_sndmap.c — карта звуков и подхват своих файлов (sndmap, textures, шаги)
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Карта звуков: роль в игре → файл в чужом наборе -------------------------
//  Игрок скачал готовый набор звуков (папку sound/ из HL2) и не хочет
//  ничего переименовывать. Значит имена должны совпадать САМИ, а «что за
//  что отвечает» — жить в таблице ролей. Здесь проверяется, что таблица
//  настоящая: каждое правило находит свой файл, лишние файлы не цепляются,
//  а своё правило перекрывает встроенное целиком.
void test_sndmap(void)
{
    fprintf(stderr, "\n[карта звуков: роль → файл]\n");

    // ---- 1. Встроенная таблица не пустая и без опечаток в ролях ----------
    {
        tsnd_reset();
        int n = tsnd_count();
        fprintf(stderr, "  ролей во встроенной таблице: %d\n", n);
        CHECK(n >= 14);

        // Роль, которую зовёт main.c, обязана существовать. Список взят из
        // кода: если роль переименуют в одном месте, тест скажет.
        const char *used[] = {
            "snd_step", "snd_bag_open", "snd_bag_close", "snd_pickup",
            "snd_coin", "snd_deny", "snd_ui_click", "snd_chest", "snd_drop",
            "snd_pluck_pull", "snd_pluck", "snd_hold_wood", "snd_grow",
            "snd_heartbeat", "snd_groan_a", "snd_groan_b", "snd_drip", "snd_hurt",
            "snd_mine",
        };

        for (int i = 0; i < T_ARRAY_COUNT(used); i++)
        {
            int idx = tsnd_index(used[i]);
            if (idx < 0) fprintf(stderr, "  НЕТ РОЛИ: %s\n", used[i]);

            CHECK(idx >= 0);
            CHECK(tsnd_rule(idx) && tsnd_rule(idx)->key_count > 0);
        }

        // Одна и та же роль не должна встречаться дважды: вторая молча
        // перекрыла бы первую, и правка «в конец таблицы» ничего бы не дала.
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++)
                CHECK(strcmp(tsnd_rule(i)->role, tsnd_rule(j)->role) != 0);
    }

    // ---- 2. Путь файла → роль -------------------------------------------
    {
        tsnd_reset();

        // Так файлы зовутся в наборе HL2 (папка sound/ — она же по смыслу
        // «корень», поэтому в правилах без неё).
        CHECK(tsnd_role_of_path("player/footsteps/concrete1.wav") == tsnd_index("snd_step"));
        CHECK(tsnd_role_of_path("sound/player/footsteps/concrete4.wav") == tsnd_index("snd_step"));
        CHECK(tsnd_role_of_path("ambient/levels/labs/coinslot1.wav") == tsnd_index("snd_coin"));
        CHECK(tsnd_role_of_path("player/heartbeat1.wav") == tsnd_index("snd_heartbeat"));
        CHECK(tsnd_role_of_path("common/wpn_denyselect.wav") == tsnd_index("snd_deny"));

        // Варианты с цифрой на конце — та же роль, а не «другой файл».
        CHECK(tsnd_role_of_path("physics/wood/wood_box_impact_soft2.wav")
              == tsnd_index("snd_bag_open"));

        // Наш собственный пак тоже попадает в роли: правило знает оба имени.
        CHECK(tsnd_role_of_path("ui/coin.ogg") == tsnd_index("snd_coin"));

        // А вот «concrete10» — уже другой файл: совпадение обязано кончаться
        // на границе пути, иначе правило забирает чужие звуки.
        CHECK(tsnd_role_of_path("player/footsteps/concrete10.wav") < 0);

        // Чужой для карты файл — не ошибка: в наборе тысячи лишних звуков.
        CHECK(tsnd_role_of_path("vo/citadel/eli_alyxsweetheart.wav") < 0);
        CHECK(tsnd_role_of_path("") < 0);
        CHECK(tsnd_role_of_path(NULL) < 0);
    }

    // ---- 3. Своё правило из roles.txt перекрывает встроенное -------------
    {
        tsnd_reset();
        int coin = tsnd_index("snd_coin");

        CHECK(tsnd_add("snd_coin = my/coins1.wav, my/coins2.ogg"));
        CHECK(tsnd_index("snd_coin") == coin);       // роль та же, номер тот же

        const TSndRule *r = tsnd_rule(coin);
        CHECK(r->key_count == 2);
        CHECK(!strcmp(r->key[0], "my/coins1"));      // расширение срезано
        CHECK(!strcmp(r->key[1], "my/coins2"));

        // Старое правило (ambient/levels/labs/coinslot1) больше не звучит:
        // «свои монеты» должно значить «только мои».
        CHECK(tsnd_role_of_path("ambient/levels/labs/coinslot1.wav") != coin);
        CHECK(tsnd_role_of_path("my/coins1.wav") == coin);

        // Строки, из которых правило не собрать, не ломают карту.
        CHECK(!tsnd_add(""));
        CHECK(!tsnd_add("   "));
        CHECK(!tsnd_add("# комментарий"));
        CHECK(!tsnd_add("без знака равенства"));
        CHECK(!tsnd_add("snd_x ="));
        CHECK(!tsnd_add("snd_y = , ,"));

        // Новая роль из файла тоже принимается: игроку не нужно ждать нас.
        CHECK(tsnd_add("snd_my_own = my/thing"));
        int mine = tsnd_index("snd_my_own");
        CHECK(mine >= 0);
        CHECK(tsnd_role_of_path("my/thing.wav") == mine);
    }

    // ---- 3a. Срыв травы не звучит «мясом» (правка по замечанию игрока) --
    //  Было physics/body/body_medium_break3 — в HL2 это разрыв плоти, и
    //  игрок услышал «как будто мясо ударил». Растение — это шелест травы,
    //  и в наборе он есть: player/footsteps/grass1..4.
    {
        tsnd_reset();
        int pluck = tsnd_index("snd_pluck");
        CHECK(pluck >= 0);

        const TSndRule *r = tsnd_rule(pluck);
        CHECK(r->rotating);                        // набор, а не одна запись

        bool has_grass = false, has_flesh = false;
        for (int k = 0; k < r->key_count; k++)
        {
            if (strstr(r->key[k], "footsteps/grass")) has_grass = true;
            if (strstr(r->key[k], "flesh") || strstr(r->key[k], "body_medium_break"))
                has_flesh = true;
        }

        fprintf(stderr, "  срыв травы: трава=%d, плоть=%d\n", has_grass, has_flesh);
        CHECK(has_grass);
        CHECK(!has_flesh);                         // «мясо» больше не играет

        // Первым кандидатом идёт именно трава: если набор из четырёх файлов
        // есть, «дерево» в конце — только запасной.
        CHECK(strstr(r->key[0], "footsteps/grass") != NULL);

        // Натяжение куста — тоже шелест, а не скрежет металла первым.
        int pull = tsnd_index("snd_pluck_pull");
        CHECK(pull >= 0);
        CHECK(tsnd_rule(pull)->rotating);
        CHECK(strstr(tsnd_rule(pull)->key[0], "footsteps/grass") != NULL);

        // Звёздочка в своём файле тоже делает роль набором, и имя роли при
        // этом не меняется — иначе main.c не нашёл бы её вовсе.
        int coin = tsnd_index("snd_coin");
        CHECK(tsnd_add("snd_coin* = my/coins1, my/coins2"));
        CHECK(tsnd_index("snd_coin") == coin);
        CHECK(tsnd_rule(coin)->rotating);
        CHECK(tsnd_index("snd_coin*") < 0);        // звёздочку не тащим в имя
    }

    // ---- 3b. Набор играет разными файлами, обычная роль — первым --------
    {
        tsnd_reset();

        CHECK(taudio_role_rotates("snd_pluck"));
        CHECK(taudio_role_rotates("snd_pluck_pull"));
        CHECK(!taudio_role_rotates("snd_coin"));       // не набор
        CHECK(!taudio_role_rotates("snd_нет-такой"));

        // Проверяем на настоящих файлах: четыре «травяных» шага на диске.
        mkdir("build/tests/sndrot", 0777);
        mkdir("build/tests/sndrot/audio", 0777);
        mkdir("build/tests/sndrot/audio/gl2", 0777);
        mkdir("build/tests/sndrot/audio/gl2/player", 0777);
        mkdir("build/tests/sndrot/audio/gl2/player/footsteps", 0777);

        for (int i = 1; i <= 4; i++)
        {
            char gp[200];
            snprintf(gp, sizeof(gp),
                     "build/tests/sndrot/audio/gl2/player/footsteps/grass%d.wav", i);

            FILE *gf = fopen(gp, "wb");
            CHECK(gf != NULL);
            if (gf) { fputs("RIFF....WAVE", gf); fclose(gf); }
        }

        TAudio disk;
        memset(&disk, 0, sizeof(disk));
        disk.ready = true;
        disk.volume = 0.7f;
        snprintf(disk.assets_dir, sizeof(disk.assets_dir), "%s", "build/tests/sndrot");

        // Все четыре варианта должны хотя бы раз сыграть: если всегда
        // первый, «набор» — это фикция. Смотрим, КАКОЙ ключ сыграл, а не
        // только «сколько раз позвали»: иначе тест был бы пустым.
        int before = disk.played;
        int distinct = 0;

        // Копии строк, а не указатели: taudio_last_role_key отдаёт адрес
        // СТАТИЧЕСКОГО буфера, и массив указателей «схлопнулся» бы в один
        // элемент — тест стал бы пустым (поймано на первом прогоне).
        char seen[8][TSDM_KEY_LEN];
        memset(seen, 0, sizeof(seen));

        for (int i = 0; i < 40; i++)
        {
            CHECK(taudio_play_role(&disk, "snd_pluck", 1.0f, 0.5f, TAUDIO_FOREIGN_PACK));

            const char *key = taudio_last_role_key();
            CHECK(key[0] != '\0');

            bool known = false;
            for (int j = 0; j < distinct; j++)
                if (!strcmp(seen[j], key)) { known = true; break; }

            if (!known && distinct < 8)
                snprintf(seen[distinct++], sizeof(seen[0]), "%s", key);
        }

        fprintf(stderr, "  вариантов срыва сыграло: %d из 4\n", distinct);
        CHECK(disk.played == before + 40);
        CHECK(distinct >= 3);

        for (int i = 1; i <= 4; i++)
        {
            char gp[200];
            snprintf(gp, sizeof(gp),
                     "build/tests/sndrot/audio/gl2/player/footsteps/grass%d.wav", i);
            remove(gp);
        }
    }

    // ---- 3c. Набор важнее нашего пака --------------------------------
    //  У роли-набора в списке есть и наши файлы (physics/wood_break лежит в
    //  hl2like). Если порядок неважен, из пака играет ОН — а травяные файлы
    //  из скачанного набора остаются не слышны. Именно так и было: игрок
    //  скачал HL2, а слышал наше дерево.
    {
        tsnd_reset();

        // Настоящий пак из репозитория: в нём есть physics/wood_break.
        TAudio *a = malloc(sizeof(TAudio));
        CHECK(a != NULL);
        CHECK(taudio_init(a, "assets"));

        // Подкладываем набор: 4 травяных шага на диске, пака для них нет —
        // ровно как у игрока, который просто скачал папку.
        mkdir("build/tests/sndprio", 0777);
        mkdir("build/tests/sndprio/audio", 0777);
        mkdir("build/tests/sndprio/audio/gl2", 0777);
        mkdir("build/tests/sndprio/audio/gl2/player", 0777);
        mkdir("build/tests/sndprio/audio/gl2/player/footsteps", 0777);

        for (int i = 1; i <= 4; i++)
        {
            char gp[220];
            snprintf(gp, sizeof(gp),
                     "build/tests/sndprio/audio/gl2/player/footsteps/grass%d.wav", i);

            FILE *gf = fopen(gp, "wb");
            CHECK(gf != NULL);
            if (gf) { fputs("RIFF....WAVE", gf); fclose(gf); }
        }

        snprintf(a->assets_dir, sizeof(a->assets_dir), "%s", "build/tests/sndprio");

        // 20 срывов: НИ ОДИН не должен взять наш запасной.
        int ours = 0, theirs = 0;

        for (int i = 0; i < 20; i++)
        {
            CHECK(taudio_play_role(a, "snd_pluck", 1.0f, 0.5f, TAUDIO_FOREIGN_PACK));

            const char *key = taudio_last_role_key();

            if (strstr(key, "wood_break")) ours++;
            if (strstr(key, "footsteps/grass")) theirs++;
        }

        fprintf(stderr, "  срыв травы: из набора %d, наш запасной %d\n", theirs, ours);
        CHECK(theirs == 20);
        CHECK(ours == 0);

        for (int i = 1; i <= 4; i++)
        {
            char gp[220];
            snprintf(gp, sizeof(gp),
                     "build/tests/sndprio/audio/gl2/player/footsteps/grass%d.wav", i);
            remove(gp);
        }

        taudio_shutdown(a);
        free(a);
    }

    // ---- 4. Настоящий файл roles.txt (если игрок его положил) ------------
    {
        tsnd_reset();
        int before = tsnd_count();
        int read = tsnd_load("assets");

        // Файла нет — 0 прочитанных, карта целая. Это нормальный случай:
        // в репозитории своих правил не лежит, они личные.
        fprintf(stderr, "  своих правил в roles.txt: %d\n", read);
        CHECK(read >= 0);
        CHECK(tsnd_count() >= before);
    }

    // ---- 5. Роль играет файл, а если файлов нет — запасной --------------
    {
        tsnd_reset();

        TAudio *a = malloc(sizeof(TAudio));
        CHECK(a != NULL);
        CHECK(taudio_init(a, "assets"));

        // В нашем паке файл для роли есть — играет он.
        CHECK(taudio_has_role(a, "snd_coin", TAUDIO_FOREIGN_PACK));
        CHECK(taudio_play_role(a, "snd_coin", 1.0f, 1.0f, TAUDIO_FOREIGN_PACK));

        // Роль без файлов вообще: честно false, без падения. Вызывающий
        // сыграет запасной — так работает play_role в main.c.
        CHECK(!taudio_play_role(a, "snd_нет-такой", 1.0f, 1.0f, TAUDIO_FOREIGN_PACK));

        // ---- скачанный набор целиком: файлы на диске, пака нет ----------
        //  Это главный сценарий игрока: положил папку, ничего не настраивал.
        //  Проверяем на настоящих файлах — пака нет (pack_count = 0), и роль
        //  обязана найти файл прямо на диске.
        {
            mkdir("build/tests/sndtest", 0777);
            mkdir("build/tests/sndtest/audio", 0777);
            mkdir("build/tests/sndtest/audio/gl2", 0777);
            mkdir("build/tests/sndtest/audio/gl2/player", 0777);

            const char *hp = "build/tests/sndtest/audio/gl2/player/heartbeat1.wav";
            FILE *fh = fopen(hp, "wb");
            CHECK(fh != NULL);
            if (fh) { fputs("RIFF....WAVE", fh); fclose(fh); }

            TAudio disk;
            memset(&disk, 0, sizeof(disk));
            disk.ready = true;
            disk.volume = 0.7f;
            snprintf(disk.assets_dir, sizeof(disk.assets_dir), "%s", "build/tests/sndtest");

            CHECK(disk.pack_count == 0);                       // пака нет
            CHECK(taudio_has_role(&disk, "snd_heartbeat", TAUDIO_FOREIGN_PACK));
            CHECK(taudio_play_role(&disk, "snd_heartbeat", 1.0f, 0.4f, TAUDIO_FOREIGN_PACK));

            // Роли, файла для которой нет, — честно false.
            CHECK(!taudio_has_role(&disk, "snd_coin", TAUDIO_FOREIGN_PACK));

            // Распаковали с лишним уровнем (gl2/sound/player/...) — движок
            // должен найти и это: иначе «положил папку» снова требует
            // объяснений, куда именно её класть.
            remove(hp);
            mkdir("build/tests/sndtest/audio/gl2/sound", 0777);
            mkdir("build/tests/sndtest/audio/gl2/sound/player", 0777);

            const char *hp2 = "build/tests/sndtest/audio/gl2/sound/player/heartbeat1.wav";
            fh = fopen(hp2, "wb");
            CHECK(fh != NULL);
            if (fh) { fputs("RIFF....WAVE", fh); fclose(fh); }

            CHECK(taudio_has_role(&disk, "snd_heartbeat", TAUDIO_FOREIGN_PACK));

            remove(hp2);
        }

        // ---- шаги из папки набора: player/footsteps/concrete1..4 ----------
        //  Игрок не должен переименовывать их в steps/: в HL2 шаг и так
        //  лежит папкой, и ждёт он, что «положил набор — и заиграло».
        {
            mkdir("build/tests/sndtest/audio/gl2/player/footsteps", 0777);

            const char *variants[] = { "concrete1", "concrete2", "concrete3", "concrete4" };
            for (int i = 0; i < 4; i++)
            {
                char sp[200];
                snprintf(sp, sizeof(sp),
                         "build/tests/sndtest/audio/gl2/player/footsteps/%s.wav", variants[i]);

                FILE *sv = fopen(sp, "wb");
                CHECK(sv != NULL);
                if (sv) { fputs("RIFF....WAVE", sv); fclose(sv); }
            }

            TAudio disk;
            memset(&disk, 0, sizeof(disk));
            disk.ready = true;
            disk.volume = 0.7f;
            snprintf(disk.assets_dir, sizeof(disk.assets_dir), "%s", "build/tests/sndtest");

            // Набора своих шагов нет — значит работает чужой, и он играет.
            int before = disk.played;
            int first = taudio_step_foreign(&disk, 0.5f);

            fprintf(stderr, "  шаг из набора: %s\n", first >= 0 ? "играет" : "НЕТ");
            CHECK(first >= 0 && first < 4);
            CHECK(disk.played == before + 1);

            // Все четыре варианта участвуют: иначе это один файл, а не набор.
            int seen[4] = { 0, 0, 0, 0 };
            for (int i = 0; i < 60; i++)
            {
                int v = taudio_step_foreign(&disk, 0.5f);
                if (v >= 0 && v < 4) seen[v]++;
            }

            for (int i = 0; i < 4; i++)
            {
                if (seen[i] == 0) fprintf(stderr, "  вариант %d ни разу\n", i + 1);
                CHECK(seen[i] > 0);
            }

            // И пары одинаковых подряд нет — это тот самый «метроном».
            int prev = -1;
            for (int i = 0; i < 30; i++)
            {
                int v = taudio_step_foreign(&disk, 0.5f);
                if (prev >= 0) CHECK(v != prev);
                prev = v;
            }
        }

        // Запасной звук у каждой роли задан и в пределах набора.
        for (int i = 0; i < tsnd_count(); i++)
            CHECK(tsnd_fallback(i) >= 0 && tsnd_fallback(i) < TSND_COUNT);

        taudio_shutdown(a);
        free(a);
    }

    tsnd_reset();
}

// --- Свои текстуры: custom/ перекрывает встроенную ---------------------------
//  Игрок хочет класть СВОИ текстуры рядом, не трогая наши заглушки. Правило:
//  assets/textures/custom/<имя>.png важнее assets/textures/<имя>.png, и
//  папка custom/ не попадает в git. Проверяем на настоящих файлах: заглушка
//  раньше искала только один путь, и «положил, а не подхватилось» было
//  неотличимо от опечатки в имени.
void test_textures_custom(void)
{
    fprintf(stderr, "\n[свои текстуры: custom/ важнее]\n");

    // Имя каталога НЕ содержит слова custom: иначе проверка «файл из custom/»
    // находила бы подстроку в собственном пути теста и всегда «проходила».
    const char *dir  = "build/tests/textest";
    const char *cust = "build/tests/textest/textures/custom";

    // Каталоги создаём по-настоящему: MakeDirectory() в заглушке raylib
    // ничего не делает, а тут нужны живые файлы. Ошибку создания игнорируем:
    // каталог мог остаться от прошлого прогона, и это не беда.
    mkdir("build/tests", 0777);
    mkdir(dir, 0777);
    mkdir("build/tests/textest/textures", 0777);
    mkdir(cust, 0777);

    // Прошлый прогон мог упасть до уборки, и тогда свой файл остался бы
    // лежать — тест начал бы проверять не то. Начинаем с чистого листа.
    remove("build/tests/textest/textures/custom/stone_wall.png");
    remove("build/tests/textest/textures/custom/brick_red.png");

    // Настоящий PNG 2x2: заглушка raylib читает ширину/высоту из заголовка,
    // значит размеры в тесте будут ровно те, что мы записали.
    static const unsigned char png_2x2[] = {
        0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
        0x00, 0x00, 0x00, 0x0D, 'I', 'H', 'D', 'R',
        0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02,
        0x08, 0x06, 0x00, 0x00, 0x00
    };

    const char *base_path = "build/tests/textest/textures/stone_wall.png";
    const char *cust_path = "build/tests/textest/textures/custom/stone_wall.png";

    FILE *f = fopen(base_path, "wb");
    CHECK(f != NULL);
    if (f) { fwrite(png_2x2, 1, sizeof(png_2x2), f); fclose(f); }

    // 1. Своего файла нет — берётся встроенный.
    {
        TTextureBank bank;
        ttex_init(&bank, dir, false);
        CHECK(bank.from_file[TEX_INDEX_STONE_WALL]);

        // Свой каталог пуст — файл всё равно найден (в корне textures/).
        CHECK(!FileExists(cust_path));
        CHECK(strstr(ttex_which_file(dir, "stone_wall"), "custom/") == NULL);

        ttex_shutdown(&bank);
    }

    // 2. Появился свой — он и играет, хотя старый файл на месте.
    {
        f = fopen(cust_path, "wb");
        CHECK(f != NULL);
        if (f) { fwrite(png_2x2, 1, sizeof(png_2x2), f); fclose(f); }

        CHECK(FileExists(base_path));       // заглушка не тронута
        CHECK(ttex_which_file(dir, "stone_wall") != NULL);
        CHECK(strstr(ttex_which_file(dir, "stone_wall"), "custom/") != NULL);

        TTextureBank bank;
        ttex_init(&bank, dir, false);
        CHECK(bank.from_file[TEX_INDEX_STONE_WALL]);

        ttex_shutdown(&bank);
    }

    // 3. Материал из карты ищется тем же правилом: свой brick_red.png
    //    перекрывает всё, что подставилось бы «по смыслу слова».
    {
        const char *cb = "build/tests/textest/textures/custom/brick_red.png";
        f = fopen(cb, "wb");
        CHECK(f != NULL);
        if (f) { fwrite(png_2x2, 1, sizeof(png_2x2), f); fclose(f); }

        CHECK(strstr(ttex_which_file(dir, "brick_red"), "custom/") != NULL);

        TTextureBank bank;
        ttex_init(&bank, dir, false);

        // Материала из карты в пачке ещё не было: он попадёт в extra как
        // ФАЙЛ, а не как подставленная «по смыслу» стена.
        CHECK(bank.extra_count == 0);
        Texture2D t = ttex_get_by_name(&bank, "brick_red", dir, false);
        CHECK(t.id > 0);
        CHECK(bank.extra_count == 1);
        CHECK(!strcmp(bank.extra_name[0], "brick_red"));

        ttex_shutdown(&bank);
    }

    remove(base_path);
    remove(cust_path);
    remove("build/tests/textest/textures/custom/brick_red.png");
}

// --- Шаги: набор вариантов из пака -------------------------------------------
//  Игрок положил свои записи шага (concrete1..4.wav) в custom/ — и хотел
//  услышать их ВМЕСТО шага по камню, с разбросом по кругу. Старое место
//  выбора (main.c) знало ровно три имени ui/step_stone_N: четвёртый файл
//  и любые свои имена не играли вовсе. Здесь проверяется правило набора.
void test_audio_step_set(void)
{
    fprintf(stderr, "\n[шаги: набор вариантов]\n");

    // Пака нет — taudio_step обязан не падать и играть встроенный звук.
    {
        TAudio none;
        CHECK(taudio_init(&none, "assets"));
        none.pack_count = 0;                 // как будто паки не загрузились

        const char *names[TAUDIO_STEP_VARIANTS];
        CHECK(taudio_collect_steps(&none, names, TAUDIO_STEP_VARIANTS) == 0);

        int before = none.played;
        taudio_step(&none, 0.5f);
        CHECK(none.played == before + 1);     // встроенный, а не тишина

        taudio_shutdown(&none);
    }

    // Пак из репозитория: шагов в нём НЕТ вовсе. Игрок попросил слышать
    // только свои файлы, и наши step_stone_* удалены из hl2like — иначе они
    // лезли в набор между его записями.
    {
        TAudio *a = malloc(sizeof(TAudio));
        CHECK(a != NULL);

        //  Грузим ТОЛЬКО пак из репозитория, а не весь assets/. Иначе
        //  локальная папка custom/ (личные звуки игрока, в git не попадает)
        //  ломает проверку «в репозитории шагов нет»: тест зависел бы от
        //  того, что у человека на диске, и у каждого был бы свой результат.
        CHECK(taudio_init(a, "build/tests/audio_empty"));
        CHECK(taudio_load_pack(a, "assets", "hl2like") > 0);

        //  Корень для поиска файлов НА ДИСКЕ оставляем пустым: иначе
        //  taudio_step найдёт скачанный чужой набор (assets/audio/gl2) и
        //  сыграет его шаги вместо проверяемого набора. Паки уже в памяти,
        //  путь к ним не нужен.
        snprintf(a->assets_dir, sizeof(a->assets_dir), "%s", "build/tests/audio_empty");

        const char *names[TAUDIO_STEP_VARIANTS];
        int n = taudio_collect_steps(a, names, TAUDIO_STEP_VARIANTS);

        fprintf(stderr, "  вариантов шага в репозитории: %d\n", n);
        CHECK(n == 0);

        // И в самом паке их больше нет: файл вернули — тест это скажет.
        CHECK(!taudio_has_named(a, "ui/step_stone_1"));
        CHECK(!taudio_has_named(a, "ui/step_stone_2"));
        CHECK(!taudio_has_named(a, "ui/step_stone_3"));

        // Даже если кто-то положит в пак файл с «шаговым» именем, в набор он
        // не попадёт: признак варианта — папка steps/, а не имя файла.
        {
            int keep = a->pack_count;
            snprintf(a->pack[keep].name, sizeof(a->pack[keep].name), "ui/step_stone_9");
            a->pack[keep].sound = a->pack[0].sound;
            a->pack_count = keep + 1;

            CHECK(taudio_collect_steps(a, names, TAUDIO_STEP_VARIANTS) == 0);

            a->pack_count = keep;
        }

        // Свои файлы в steps/ играют: имя может быть ЛЮБЫМ — человек не
        // обязан переименовывать concrete1.wav.
        // Подкладываем в пак вручную: на диске папки custom/ нет (личные
        // звуки в репозиторий не попадают).
        {
            int keep = a->pack_count;

            snprintf(a->pack[keep].name, sizeof(a->pack[keep].name), "steps/concrete1");
            a->pack[keep].sound = a->pack[0].sound;
            a->pack_count = keep + 1;

            const char *mine[TAUDIO_STEP_VARIANTS];
            int m = taudio_collect_steps(a, mine, TAUDIO_STEP_VARIANTS);

            CHECK(m == 1);                    // только свой, ничего лишнего
            CHECK(!strcmp(mine[0], "steps/concrete1"));

            n = m;

            // Один и тот же файл в двух паках не должен считаться дважды:
            // иначе один вариант звучал бы вдвое чаще остальных.
            snprintf(a->pack[keep + 1].name, sizeof(a->pack[keep + 1].name), "steps/concrete1");
            a->pack[keep + 1].sound = a->pack[0].sound;
            a->pack_count = keep + 2;

            CHECK(taudio_collect_steps(a, mine, TAUDIO_STEP_VARIANTS) == m);

            a->pack_count = keep;
        }

        // Шаги идут разными: подряд один и тот же вариант — это «метроном»,
        // на который игрок и жаловался. Проверяем на серии из трёх своих
        // файлов и на паре, а не на одном вызове.
        {
            int keep = a->pack_count;
            const char *four[3] = { "steps/concrete1", "steps/concrete2", "steps/concrete3" };

            for (int i = 0; i < 3; i++)
            {
                snprintf(a->pack[keep + i].name, sizeof(a->pack[keep + i].name), "%s", four[i]);
                a->pack[keep + i].sound = a->pack[0].sound;
            }
            a->pack_count = keep + 3;

            n = taudio_collect_steps(a, names, TAUDIO_STEP_VARIANTS);
            CHECK(n == 3);

            bool all_same = true;
            int first = -1, prev = -1;

            for (int i = 0; i < 20; i++)
            {
                int before = a->played;
                taudio_step(a, 0.4f);
                CHECK(a->played == before + 1);

                int pick = a->last_step;
                CHECK(pick >= 0 && pick < n);

                if (first < 0) first = pick;
                else if (pick != first) all_same = false;

                if (prev >= 0) CHECK(pick != prev);   // два подряд — нельзя
                prev = pick;
            }

            CHECK(!all_same);

            a->pack_count = keep;
        }

        taudio_shutdown(a);
        free(a);
    }
}
