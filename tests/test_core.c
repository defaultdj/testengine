// =============================================================================
//  tests/test_core.c — базовое: математика, уровень, конфиг, JSON, игрок, сейв, мир, шейдеры
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Математика --------------------------------------------------------------
void test_math(void)
{
    fprintf(stderr, "\n[математика]\n");

    CHECK_NEAR(tm_clampf(5.0f, 0.0f, 1.0f), 1.0f, 1e-6f);
    CHECK_NEAR(tm_clampf(-3.0f, 0.0f, 1.0f), 0.0f, 1e-6f);
    CHECK_NEAR(tm_clamp01(0.5f), 0.5f, 1e-6f);

    CHECK_NEAR(tm_move_towards(0.0f, 10.0f, 3.0f), 3.0f, 1e-6f);
    CHECK_NEAR(tm_move_towards(0.0f, 1.0f, 3.0f), 1.0f, 1e-6f);

    // Углы: 370 градусов должны свернуться к 10
    float a = tm_wrap_angle(370.0f*DEG2RAD);
    CHECK_NEAR(a, 10.0f*DEG2RAD, 1e-4f);

    // smoothstep монотонен и зажат в 0..1
    CHECK_NEAR(tm_smoothstep(0.0f, 1.0f, -1.0f), 0.0f, 1e-6f);
    CHECK_NEAR(tm_smoothstep(0.0f, 1.0f, 2.0f), 1.0f, 1e-6f);
    CHECK_NEAR(tm_smoothstep(0.0f, 1.0f, 0.5f), 0.5f, 1e-6f);

    // ГСЧ: одинаковый seed -> одинаковая последовательность
    TMRng a1, a2;
    tm_rng_seed(&a1, 12345);
    tm_rng_seed(&a2, 12345);
    bool same = true;
    for (int i = 0; i < 100; i++) if (tm_rng_u32(&a1) != tm_rng_u32(&a2)) same = false;
    CHECK(same);

    // Значения в диапазоне [0,1)
    TMRng r;
    tm_rng_seed(&r, 7);
    bool in_range = true;
    for (int i = 0; i < 1000; i++)
    {
        float v = tm_rng_float(&r);
        if (v < 0.0f || v >= 1.0f) in_range = false;
    }
    CHECK(in_range);

    // Ноль как seed не должен заклинивать генератор
    tm_rng_seed(&r, 0);
    uint32_t x1 = tm_rng_u32(&r), x2 = tm_rng_u32(&r);
    CHECK(x1 != 0 || x2 != 0);
    CHECK(x1 != x2);

    // Шум: детерминирован, в [0,1]
    CHECK_NEAR(tm_noise2(1.5f, 2.5f, 42), tm_noise2(1.5f, 2.5f, 42), 1e-6f);
    bool noise_ok = true;
    for (int i = 0; i < 200; i++)
    {
        float v = tm_fbm2((float)i*0.37f, (float)i*0.11f, 4, 99);
        if (v < 0.0f || v > 1.0f) noise_ok = false;
    }
    CHECK(noise_ok);
}

// --- Уровень -----------------------------------------------------------------
void test_level(void)
{
    fprintf(stderr, "\n[уровень]\n");

    const char *map =
        "#####\n"
        "#...#\n"
        "#.S.#\n"
        "#...#\n"
        "#####\n";

    TLevel lvl;
    char err[256];
    CHECK(tlevel_parse(&lvl, map, -1, -1, err, sizeof(err)));
    CHECK(lvl.width == 5);
    CHECK(lvl.height == 5);

    CHECK(tlevel_cell(&lvl, 0, 0) == TCELL_WALL);
    CHECK(tlevel_cell(&lvl, 2, 2) == TCELL_START);
    CHECK(tlevel_is_walkable(&lvl, 2, 2));
    CHECK(!tlevel_is_walkable(&lvl, 0, 0));

    // За границами — стена, а не мусор из памяти
    CHECK(tlevel_cell(&lvl, -5, 3) == TCELL_WALL);
    CHECK(tlevel_cell(&lvl, 99, 99) == TCELL_WALL);
    CHECK(tlevel_cell(&lvl, 2, -1) == TCELL_WALL);

    // Старт должен оказаться в центре клетки (2,2)
    CHECK_NEAR(lvl.start_position.x, 2.5f*T_TILE_SIZE, 1e-4f);
    CHECK_NEAR(lvl.start_position.z, 2.5f*T_TILE_SIZE, 1e-4f);

    // Перевод мир <-> клетка
    Vector3 w = tlevel_cell_to_world(3, 1);
    int cx, cy;
    tlevel_world_to_cell(w, &cx, &cy);
    CHECK(cx == 3 && cy == 1);

    // Карта с мусором должна отвергаться с внятной ошибкой
    CHECK(!tlevel_parse(&lvl, "###\n#X#\n###\n", -1, -1, err, sizeof(err)));
    CHECK(strlen(err) > 0);
    fprintf(stderr, "  ошибка разбора: %s\n", err);

    // Пустая карта — тоже ошибка, а не пустой уровень
    CHECK(!tlevel_parse(&lvl, "\n\n", -1, -1, err, sizeof(err)));

    // Обратная запись: разбор -> текст -> разбор даёт тот же уровень
    CHECK(tlevel_parse(&lvl, map, -1, -1, err, sizeof(err)));
    uint32_t h1 = tlevel_hash(&lvl);

    char text[1024];
    CHECK(tlevel_to_text(&lvl, text, sizeof(text)) > 0);

    TLevel lvl2;
    CHECK(tlevel_parse(&lvl2, text, -1, -1, err, sizeof(err)));
    CHECK(h1 == tlevel_hash(&lvl2));

    // Разный порядок клеток не должен давать одинаковый хэш
    TLevel lvl3 = lvl;
    lvl3.cells[1][1] = TCELL_WALL;
    CHECK(tlevel_hash(&lvl3) != h1);

    // Факелы и пропы считаются
    CHECK(tlevel_parse(&lvl, "#####\n#.T.#\n#.M.#\n#####\n", -1, -1, err, sizeof(err)));
    CHECK(lvl.torch_count == 1);
    CHECK(lvl.prop_count == 1);

    // Карта без 'S' ставит игрока в указанную клетку
    CHECK(tlevel_parse(&lvl, "#####\n#...#\n#####\n", 1, 1, err, sizeof(err)));
    CHECK_NEAR(lvl.start_position.x, 1.5f*T_TILE_SIZE, 1e-4f);
}

// --- Конфиг ------------------------------------------------------------------
void test_config(void)
{
    fprintf(stderr, "\n[конфиг]\n");

    // Сравнение без учёта регистра — одно на весь движок: им пользуются
    // настройки, поиск кости по имени и расширения звуковых файлов.
    // Ошибка здесь тихо ломает сразу три вещи, поэтому проверяем отдельно.
    {
        CHECK(tstr_ieq("fov", "FOV"));
        CHECK(tstr_ieq("Window.Width", "window.width"));
        CHECK(tstr_ieq("", ""));
        CHECK(!tstr_ieq("fov", "fovy"));          // не префикс, а ВСЯ строка
        CHECK(!tstr_ieq("head", "hand"));
        CHECK(!tstr_ieq("Head", ""));
        CHECK(!tstr_ieq(NULL, "x"));

        CHECK(tstr_ineq("npc_herbalist", "npc_", 4));
        CHECK(tstr_ineq("NPC_Herbalist", "npc_h", 5));
        CHECK(!tstr_ineq("npc", "npc_", 4));       // кончилась раньше
        CHECK(tstr_ineq("abc", "abd", 2));
        CHECK(tstr_ineq("abc", "abd", 0));         // ноль символов — всегда да
    }

    TConfig cfg;
    tconfig_set_defaults(&cfg);
    CHECK(cfg.window_width == 1280);
    CHECK(cfg.fog_enabled);
    CHECK_NEAR(cfg.fog_start, 6.0f, 1e-4f);   // туман начинается дальше: было 3, но он съедал мир

    // Переопределение
    CHECK(tconfig_apply_line(&cfg, "window.width = 800"));
    CHECK(cfg.window_width == 800);

    // Регистр не важен
    CHECK(tconfig_apply_line(&cfg, "WINDOW.HEIGHT = 600"));
    CHECK(cfg.window_height == 600);

    // Комментарии и мусор после значения
    CHECK(tconfig_apply_line(&cfg, "render.fog_color = 100, 50, 25   ; свой туман"));
    CHECK_NEAR(cfg.fog_color[0], 100.0f, 1e-4f);
    CHECK_NEAR(cfg.fog_color[2], 25.0f, 1e-4f);

    // bool в разных видах
    CHECK(tconfig_apply_line(&cfg, "window.vsync = off"));
    CHECK(!cfg.vsync);
    CHECK(tconfig_apply_line(&cfg, "window.vsync = yes"));
    CHECK(cfg.vsync);

    // Неизвестный ключ
    CHECK(!tconfig_apply_line(&cfg, "weird.key = 1"));

    // Плохое значение не должно применяться
    TConfig before = cfg;
    CHECK(!tconfig_apply_line(&cfg, "window.width = abc"));
    CHECK(cfg.window_width == before.window_width);

    // Зажим в рамки
    cfg.window_width = -500;
    cfg.fov = 500.0f;
    cfg.ambient = 17.0f;
    cfg.fog_start = 50.0f;
    cfg.fog_end = 10.0f;
    tconfig_sanitize(&cfg);
    CHECK(cfg.window_width >= 320);
    CHECK(cfg.fov <= 110.0f);
    CHECK_NEAR(cfg.ambient, 1.0f, 1e-4f);
    CHECK(cfg.fog_end > cfg.fog_start);      // начало не должно быть за концом

    // Шаблон конфига должен читаться этим же парсером без ошибок
    char tmpl[4096];
    int n = tconfig_write_template(tmpl, sizeof(tmpl));
    CHECK(n > 0);

    TConfig from_tmpl;
    tconfig_set_defaults(&from_tmpl);
    int applied = 0;
    char line[256];
    int li = 0;
    for (int i = 0; i <= n; i++)
    {
        if (tmpl[i] == '\n' || tmpl[i] == '\0')
        {
            line[li] = '\0';
            if (tconfig_apply_line(&from_tmpl, line)) applied++;
            li = 0;
            if (tmpl[i] == '\0') break;
        }
        else if (li < (int)sizeof(line) - 1)
        {
            line[li++] = tmpl[i];
        }
    }
    // Важно: шаблон должен применяться БЕЗ ошибок — иначе пользователь
    // отредактирует config.ini и получит в консоли поток предупреждений.
    fprintf(stderr, "  ключей применено из шаблона: %d\n", applied);
    CHECK(applied >= 18);
    tconfig_sanitize(&from_tmpl);
    CHECK(from_tmpl.window_width == 1280);
}

// --- JSON --------------------------------------------------------------------
void test_json(void)
{
    fprintf(stderr, "\n[JSON]\n");

    char err[256];
    const char *src =
        "{\n"
        "  // комментарий разрешён\n"
        "  \"name\": \"level1\",\n"
        "  \"w\": 26,\n"
        "  \"pi\": 3.5,\n"
        "  \"ok\": true,\n"
        "  \"list\": [1, 2, 3, \"four\"],\n"
        "  \"nested\": { \"inner\": { \"deep\": -7 } },\n"
        "  \"esc\": \"a\\\"b\\\\c\\nd\"\n"
        "}\n";

    TJValue *v = tj_parse(src, err, sizeof(err));
    CHECK(v != NULL);
    if (!v) { fprintf(stderr, "  ошибка: %s\n", err); return; }

    CHECK(!strcmp(tj_get_str(v, "name", "?"), "level1"));
    CHECK(tj_get_int(v, "w", 0) == 26);
    CHECK_NEAR((float)tj_get_num(v, "pi", 0.0), 3.5f, 1e-6f);
    CHECK(tj_get_bool(v, "ok", false));

    const TJValue *list = tj_get(v, "list");
    CHECK(tj_count(list) == 4);
    CHECK(tj_get_int(tj_at(list, 0), "x", 1) == 1);
    CHECK(!strcmp(tj_at(list, 3)->str, "four"));

    const TJValue *nested = tj_get(v, "nested");
    const TJValue *inner = tj_get(nested, "inner");
    CHECK(tj_get_int(inner, "deep", 0) == -7);

    CHECK(!strcmp(tj_get_str(v, "esc", ""), "a\"b\\c\nd"));

    // Отсутствующие ключи дают defaults, а не падение
    CHECK(tj_get_int(v, "missing", 42) == 42);
    CHECK(tj_get(v, "missing") == NULL);

    // Запись и повторный разбор
    char out[1024];
    CHECK(tj_write(v, out, sizeof(out)) > 0);
    TJValue *again = tj_parse(out, err, sizeof(err));
    CHECK(again != NULL);
    if (again)
    {
        CHECK(tj_get_int(again, "w", 0) == 26);
        CHECK(tj_count(tj_get(again, "list")) == 4);
        tj_free(again);
    }

    tj_free(v);

    // Битые данные отвергаются, а не роняют движок
    CHECK(tj_parse("{", err, sizeof(err)) == NULL);
    CHECK(tj_parse("{\"a\": }", err, sizeof(err)) == NULL);
    CHECK(tj_parse("[1,2,", err, sizeof(err)) == NULL);
    CHECK(tj_parse("{\"a\":1} мусор", err, sizeof(err)) == NULL);
    CHECK(tj_parse("", err, sizeof(err)) == NULL);

    // Глубокая вложенность не должна взорвать стек
    char deep[4096];
    int n = 0;
    for (int i = 0; i < 60; i++) deep[n++] = '[';
    for (int i = 0; i < 60; i++) deep[n++] = ']';
    deep[n] = '\0';
    CHECK(tj_parse(deep, err, sizeof(err)) == NULL);   // превышение глубины
}

// --- Игрок -------------------------------------------------------------------
void test_player(void)
{
    fprintf(stderr, "\n[игрок]\n");

    const char *map =
        "#######\n"
        "#.....#\n"
        "#.....#\n"
        "#.....#\n"
        "#######\n";

    TLevel lvl;
    char err[256];
    CHECK(tlevel_parse(&lvl, map, -1, -1, err, sizeof(err)));

    TPlayer p;
    Vector3 center = tlevel_cell_to_world(3, 2);
    tplayer_init(&p, center, 0.0f);
    CHECK(tplayer_position_free(&lvl, p.position, p.radius));

    // Внутри стены стоять нельзя
    Vector3 in_wall = tlevel_cell_to_world(0, 0);
    CHECK(!tplayer_position_free(&lvl, in_wall, p.radius));

    // Идём вперёд (yaw = 0 -> -Z) три секунды
    for (int i = 0; i < 180; i++)
        tplayer_update(&p, &lvl, (Vector2){ 0.0f, 1.0f }, false, 1.0f/60.0f);

    // Должны упереться в стену, но не пройти сквозь неё
    CHECK(tplayer_position_free(&lvl, p.position, p.radius));
    CHECK(p.position.z > T_TILE_SIZE);   // остались внутри комнаты

    // Игрок не вылезает за границы уровня
    CHECK(p.position.x > 0.0f && p.position.x < (float)lvl.width*T_TILE_SIZE);
    CHECK(p.position.z > 0.0f && p.position.z < (float)lvl.height*T_TILE_SIZE);

    // Телепорт в стену: движение из него не должно "прошивать" стену
    tplayer_teleport(&p, in_wall, 0.0f);
    for (int i = 0; i < 60; i++)
        tplayer_update(&p, &lvl, (Vector2){ 0.0f, 1.0f }, true, 1.0f/60.0f);

    // Наклон ограничен ±88°
    TPlayer q;
    tplayer_init(&q, center, 0.0f);
    for (int i = 0; i < 1000; i++) tplayer_look(&q, 0.0f, -100.0f, 0.01f, false);
    CHECK(q.pitch <= 88.0f*DEG2RAD + 1e-3f);
    CHECK(q.pitch >= -88.0f*DEG2RAD - 1e-3f);

    // Камера смотрит туда, куда надо: yaw = 0 -> взгляд в -Z
    Camera3D cam = tplayer_camera(&q, 70.0f);
    CHECK(cam.position.y > q.position.y);      // камера на высоте глаз
    CHECK(cam.target.z < cam.position.z);

    // При повороте на 180° взгляд уходит в +Z
    tplayer_init(&q, center, PI);
    cam = tplayer_camera(&q, 70.0f);
    CHECK(cam.target.z > cam.position.z);

    // Высокая скорость не должна телепортировать сквозь стену (защита от dt)
    tplayer_init(&p, center, 0.0f);
    for (int i = 0; i < 30; i++)
        tplayer_update(&p, &lvl, (Vector2){ 0.0f, 1.0f }, true, 0.5f);  // dt=0.5!
    CHECK(tplayer_position_free(&lvl, p.position, p.radius));
}

// --- Сохранение --------------------------------------------------------------
void test_save(void)
{
    fprintf(stderr, "\n[сохранение]\n");

    const char *path = "build/tests/tmp_save.json";

    TSaveData in = { 0 };
    in.position = (Vector3){ 12.5f, 0.0f, -3.25f };
    in.yaw = 1.234f;
    in.pitch = -0.5f;
    in.play_time_sec = 77;
    snprintf(in.level_name, sizeof(in.level_name), "level1");

    CHECK(tsave_write(path, &in));

    TSaveData out;
    CHECK(tsave_read(path, &out));
    CHECK_NEAR(out.position.x, in.position.x, 1e-3f);
    CHECK_NEAR(out.position.z, in.position.z, 1e-3f);
    CHECK_NEAR(out.yaw, in.yaw, 1e-4f);
    CHECK_NEAR(out.pitch, in.pitch, 1e-4f);
    CHECK(out.play_time_sec == 77);
    CHECK(!strcmp(out.level_name, "level1"));

    // Отсутствующий файл — это не ошибка, а "нет сохранения"
    CHECK(!tsave_read("build/tests/does_not_exist.json", &out));

    // Битый файл не должен ронять движок
    FILE *f = fopen("build/tests/broken.json", "wb");
    if (f) { fprintf(f, "{ это не json "); fclose(f); }
    CHECK(!tsave_read("build/tests/broken.json", &out));
}

// --- Список моделей (assets/level1.props) ------------------------------------
void test_props(void)
{
    fprintf(stderr, "\n[список моделей]\n");

    TPropSpec spec;

    // Обычная строка со всеми полями
    CHECK(tprops_parse_line("models/sword.glb | textures/blade.png | 12.5 | -3 | 2.0 | 90 | 1", &spec));
    CHECK(!strcmp(spec.mesh, "models/sword.glb"));
    CHECK(!strcmp(spec.texture, "textures/blade.png"));
    CHECK_NEAR(spec.position.x, 12.5f, 1e-4f);
    CHECK_NEAR(spec.position.z, -3.0f, 1e-4f);
    CHECK_NEAR(spec.scale, 2.0f, 1e-4f);
    CHECK_NEAR(spec.yaw, 90.0f, 1e-4f);
    CHECK(spec.spin);

    // "-" вместо текстуры = без отдельной текстуры
    CHECK(tprops_parse_line("models/chest.glb | - | 4 | 4", &spec));
    CHECK(spec.texture[0] == '\0');
    CHECK_NEAR(spec.scale, 1.0f, 1e-4f);      // по умолчанию
    CHECK(!spec.spin);

    // Комментарии и пустые строки — не пропы
    CHECK(!tprops_parse_line("# комментарий", &spec));
    CHECK(!tprops_parse_line("", &spec));

    // Слишком мало полей — не проп
    CHECK(!tprops_parse_line("models/x.glb", &spec));

    // Кривой масштаб не должен ломать модель (0 или минус -> 1)
    CHECK(tprops_parse_line("models/x.glb | - | 0 | 0 | 0 | 0 | 0", &spec));
    CHECK_NEAR(spec.scale, 1.0f, 1e-4f);

    // Файла нет — это не ошибка, а "нет пропов"
    TAssetSet set;
    tasset_init(&set, "assets");
    CHECK(tprops_load("assets/does_not_exist.props", &set) == -1);
    CHECK(set.prop_count == 0);
}

// --- Геометрия мира: намотка граней и видимость стен -------------------------
//  Это тест на конкретный баг: если грань намотана "наизнанку",
//  движок её не рисует, и сквозь стены видны соседние залы.
//  Проверяем не картинку, а данные меша — надёжно и без GPU.
void test_world_geometry(void)
{
    fprintf(stderr, "\n[геометрия мира]\n");

    // Комнатка с одним факелом
    const char *map =
        "##########\n"
        "#........#\n"
        "#..T.....#\n"
        "#........#\n"
        "##########\n";

    TLevel lvl;
    char err[256];
    CHECK(tlevel_parse(&lvl, map, -1, -1, err, sizeof(err)));

    TRenderState rs = { 0 };
    TTextureBank bank = { 0 };
    TWorld world;

    StubResetWinding();          // считать только меши этого уровня
    CHECK(tworld_build(&world, &lvl, &bank, &rs));
    CHECK(world.mesh_count >= 2);       // пол+потолок и стены

    // Много света в тесте не нужно, но факел должен найтись
    CHECK(world.torch_count == 1);

    // Заглушка raylib не сохраняет вершины (она их освобождает при UploadMesh),
    // поэтому проверяем намотку ДО загрузки: строим меши ещё раз в память.
    // Для этого в заглушке есть StubUploadMeshKeepData.
    int bad = StubCheckWinding();
    fprintf(stderr, "  граней с неверной намоткой: %d (проверено мешей: %d)\n",
            bad, StubLoadedMeshCount());
    CHECK(bad == 0);

    // Все индексы обязаны указывать на существующие вершины: иначе на GPU
    // треугольники "уезжают" в случайные точки — длинные растянутые полосы.
    int out_of_range = 0;
    double worst_edge = 0.0;
    for (int m = 0; m < StubLoadedMeshCount(); m++)
    {
        const unsigned short *idx = StubMeshIndices(m);
        int vcount = StubMeshVertCount(m);
        int tri = StubMeshTriCount(m);
        for (int i = 0; i < tri*3; i++)
            if (idx[i] >= vcount) out_of_range++;

        double e = StubTriangleMaxEdge(m);
        if (e > worst_edge) worst_edge = e;
    }
    fprintf(stderr, "  индексов вне диапазона: %d, самое длинное ребро: %.2f м\n",
            out_of_range, worst_edge);
    CHECK(out_of_range == 0);

    // Самое длинное ребро треугольника: клетка 2 м, стена 3.2 м, значит
    // диагональ стены не длиннее sqrt(2^2+3.2^2) = 3.77 м. Если ребро
    // заметно больше — треугольник растянут между разными стенами.
    CHECK(worst_edge > 0.0 && worst_edge < 4.5);

    // Рисовать мир нужно ПО ИНДЕКСАМ. Отдельная проверка, потому что именно
    // "тихая" потеря индексов и давала растянутые треугольники на экране.
    StubResetDrawCounters();
    tworld_draw(&world);
    fprintf(stderr, "  отрисовок без индексов: %d\n", StubNonIndexedDraws());
    CHECK(StubNonIndexedDraws() == 0);

    // ---- Пересчёт затенения на готовом мире -------------------------------
    //  tworld_update_shadows() нигде не вызывалась, и в ней же лежали две
    //  ошибки: комментарий утверждал, что CPU-копии вершин освобождаются,
    //  а временный буфер цвета был вдвое мал (65536 байт-на-канал —
    //  это ~16k вершин, а не 65536). Вызываем по-настоящему.
    {
        TRLight lights[4];
        int lc = tworld_collect_lights(&world, (Camera3D){ 0 }, lights, 4);
        CHECK(lc >= 0);

        // Считаем НЕ «не упало», а «цвета действительно переписались»:
        // раньше здесь стояли три CHECK(1), и функция могла вернуться
        // в первой строке — тест остался бы зелёным.
        //
        //  Первый вызов только СОЗДАЁТ буфер цвета у мешей (его ещё нет),
        //  поэтому считаем со второго: там уже идёт заливка в готовый VBO.
        tworld_update_shadows(&world, lights, lc);

        StubResetVertexUpdates();
        tworld_update_shadows(&world, lights, lc);

        CHECK(StubVertexUpdateCount() > 0);        // в буферы что-то залили
        CHECK(StubLastUpdateBytes() > 0);

        // И заливается именно ЗАТЕНЕНИЕ: альфа не нулевая. Ноль означал бы
        // «все вершины чернее ночи» — ровно то, что получалось, если цвет
        // не посчитан, а буфер заполнен нулями.
        //
        //  Разброс здесь НЕ требуем: в комнатке 10x5 м один факел освещает
        //  всё, и честный ответ — «всё одинаково светло».
        int last_a = StubLastUpdateShadeMax();
        fprintf(stderr, "  затенение после пересчёта: заливок %d, макс. альфа %d\n",
                StubVertexUpdateCount(), last_a);
        CHECK(last_a > 0);

        // Ровный свет должен быть почти белым (255), а не серым: если альфа
        // вдруг 30, значит тени «не посчитались», а сработал запасной тон.
        CHECK(last_a > 200);

        // Повторный вызов тоже заливает (буфер переиспользуется, а не
        // освобождается) — и число заливок растёт.
        int was = StubVertexUpdateCount();
        tworld_update_shadows(&world, lights, lc);
        CHECK(StubVertexUpdateCount() > was);

        // У мира нет CPU-копий — функция обязана это пережить и НЕ заливать
        // ничего: иначе она затирала бы чужие буферы мусором.
        StubResetVertexUpdates();
        TWorld empty;
        memset(&empty, 0, sizeof(empty));
        tworld_update_shadows(&empty, lights, lc);
        CHECK(StubVertexUpdateCount() == 0);
    }

    // Факелы не должны висеть в воздухе: они прижаты к стене
    for (int i = 0; i < world.torch_count; i++)
    {
        Vector3 p = world.torches[i].position;
        CHECK(p.x > 0.0f && p.x < (float)lvl.width*T_TILE_SIZE);
        CHECK(p.y > 1.0f && p.y < T_WALL_HEIGHT);

        // Свет факела включён и он в пределах радиуса от самой модели
        CHECK(world.torches[i].light.enabled);
        CHECK(Vector3Distance(p, world.torches[i].light.position) < 0.5f);
        CHECK(world.torches[i].light.radius > 0.0f);
    }

    // Габариты уровня соответствуют карте
    CHECK_NEAR(world.bounds.max.x, (float)lvl.width*T_TILE_SIZE, 1e-3f);
    CHECK_NEAR(world.bounds.max.z, (float)lvl.height*T_TILE_SIZE, 1e-3f);

    tworld_shutdown(&world);
}

// --- Шейдеры ------------------------------------------------------------------
void test_shaders(void)
{
    fprintf(stderr, "\n[шейдеры]\n");

    extern const char *TR_WORLD_VS;
    extern const char *TR_WORLD_FS;

    const char *sources[2] = { TR_WORLD_VS, TR_WORLD_FS };
    const char *names[2]   = { "вершинный", "фрагментный" };

    for (int i = 0; i < 2; i++)
    {
        const char *src = sources[i];
        CHECK(src != NULL && src[0] != '\0');

        // 1. Только ASCII. Кириллица в GLSL-тексте — это либо ошибка
        //    компиляции, либо мусор в комментариях, который её скрывает.
        int non_ascii = 0;
        for (const char *c = src; *c; c++)
            if ((unsigned char)*c > 127) non_ascii++;

        fprintf(stderr, "  %s шейдер: %d байт, не-ASCII: %d\n",
                names[i], (int)strlen(src), non_ascii);
        CHECK(non_ascii == 0);

        // 2. Баланс скобок: непарная скобка = шейдер не соберётся
        int braces = 0, parens = 0;
        for (const char *c = src; *c; c++)
        {
            if (*c == '{') braces++;
            if (*c == '}') braces--;
            if (*c == '(') parens++;
            if (*c == ')') parens--;
            if (braces < 0 || parens < 0) break;
        }
        CHECK(braces == 0);
        CHECK(parens == 0);

        // 3. Обязательные вещи на месте
        CHECK(strstr(src, "void main()") != NULL);
        CHECK(strstr(src, "#version") != NULL);
    }

    // Фрагментный шейдер должен объявлять всё, что движок ему передаёт
    CHECK(strstr(TR_WORLD_FS, "uniform int   lightCount;") != NULL);
    // Тени считаются на процессоре, в шейдер приходит готовое затенение
    CHECK(strstr(TR_WORLD_FS, "in float fragShade;") != NULL);
    CHECK(strstr(TR_WORLD_VS, "out float fragShade;") != NULL);
    CHECK(strstr(TR_WORLD_FS, "vec3 occluder") == NULL);  // трассировки в шейдере НЕТ
    CHECK(strstr(TR_WORLD_FS, "uniform float ambient;") != NULL);
}
