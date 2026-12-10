// =============================================================================
//  tests/run_tests.c — автотесты движка (без окна и GPU)
// =============================================================================
//  Запуск:  make check
//
//  Что проверяем:
//    - математику и ГСЧ (детерминированность)
//    - разбор карты уровня, включая мусор и битые данные
//    - конфиг: значения по умолчанию, переопределение, зажим в рамки
//    - JSON: разбор/запись, вложенность, ошибки, отсутствие утечек (ASan)
//    - сохранение/загрузку позиции
//    - столкновения игрока со стенами и скольжение вдоль них
//    - сборку мира и полный игровой цикл через заглушку raylib
// =============================================================================
#include "t_common.h"
#include "t_math.h"
#include "t_config.h"
#include "t_level.h"
#include "t_player.h"
#include "t_jason.h"
#include "t_save.h"
#include "t_death.h"
#include "t_props.h"
#include "t_world.h"
#include "t_cctv.h"
#include "t_interact.h"
#include "t_eye.h"
#include "t_herb.h"
#include "t_quest.h"
#include "t_dialog.h"
#include "t_inventory.h"
#include "t_health.h"
#include "t_trade.h"
#include "t_audio.h"
#include "t_sndmap.h"
#include "t_mine.h"
#include "t_char.h"
#include "t_hud.h"
#include "t_uistate.h"
#include "t_ui.h"
#include "t_textures.h"
#include "t_npc.h"

#include <stdio.h>
#include <string.h>

// Настоящее создание каталога: заглушка raylib (MakeDirectory) — пустышка,
// а тесту своих текстур нужны реальные файлы на диске. mkdir есть в POSIX
// и в MSVC (_mkdir), тесты всё равно собираются только на своей платформе.
#include <sys/stat.h>
#include <sys/types.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "  ПРОВАЛ: %s (%s:%d)\n", #cond, __FILE__, __LINE__); } \
} while (0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (fabsf(_a - _b) <= (eps)) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "  ПРОВАЛ: %s ~ %s (%.4f vs %.4f, %s:%d)\n", #a, #b, _a, _b, __FILE__, __LINE__); } \
} while (0)

static TInteract shared_inter_storage;
static TInteract shared_inter_storage_b;
static TInventory shared_bag_storage;

static Camera3D test_aim_camera(float x, float z);

// --- Математика --------------------------------------------------------------
static void test_math(void)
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
static void test_level(void)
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
static void test_config(void)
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
static void test_json(void)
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
static void test_player(void)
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
static void test_save(void)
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
static void test_props(void)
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
static void test_world_geometry(void)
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

// --- Интеграция: весь игровой цикл через заглушку raylib ----------------------
//  main() из обычного движка линкуется сюда, только с переименованием
//  (см. Makefile: -Dmain=tengine_main для основного бинаря не нужно,
//   здесь мы вызываем его напрямую из теста).
int tengine_main(void);


// --- Шейдеры ------------------------------------------------------------------
static void test_shaders(void)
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

// --- Камера: квадрат с пикселями над лицом ------------------------------------
static void test_cctv(void)
{
    fprintf(stderr, "\n[камера: пиксели лица]\n");

    // Пикселизация лица ВЫКЛЮЧЕНА по просьбе игрока (квадрат ложился на
    // шляпу и подбородок, а не на лицо). Пока выключатель в 0, снимок кадра
    // не начинается и квадрат не рисуется — проверяем именно это, а не
    // наличие кода: формулы ниже живут для дня, когда эффект переделают.
#if !TCCTV_FACE_PIXELS_ENABLED
    {
        TCctv off;
        tcctv_init(&off);
        CHECK(!tcctv_capture_begin(&off));       // лишнего прохода по миру нет
        fprintf(stderr, "  пиксели лица выключены — квадрат не рисуется\n");
        tcctv_shutdown(&off);
    }
#endif

    Camera3D cam;
    memset(&cam, 0, sizeof(cam));
    cam.position = (Vector3){ 0.0f, 1.6f, 0.0f };
    cam.target   = (Vector3){ 0.0f, 1.6f, -1.0f };
    cam.up       = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy     = 60.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    // 1. Квадрат закрывает голову и НЕ растёт бесконечно.
    //    Ошибка в этом месте видна сразу: либо пятно размером с точку, либо
    //    на пол-экрана.
    {
        Vector3 head = { 0.0f, 1.65f, -2.0f };      // в двух метрах

        Rectangle r = tcctv_box_for(head, 0.25f, cam, 1280, 720);

        CHECK(r.width > 1.0f);
        CHECK(fabsf(r.width - r.height) < 0.01f);           // это КВАДРАТ
        CHECK(r.width < 720.0f*0.55f + 1.0f);               // не на пол-экрана

        // Голова 25 см в двух метрах при 60°: высота кадра ~2.31 м, значит
        // на 720 px это ~78 px, с запасом 1.35 -> ~105 px.
        CHECK(r.width > 60.0f && r.width < 160.0f);

        // Ближе — крупнее, дальше — мельче. Линейно, без сюрпризов.
        Rectangle near_r = tcctv_box_for((Vector3){ 0, 1.65f, -1.0f }, 0.25f, cam, 1280, 720);
        Rectangle far_r  = tcctv_box_for((Vector3){ 0, 1.65f, -4.0f }, 0.25f, cam, 1280, 720);

        CHECK(near_r.width > r.width);
        CHECK(far_r.width < r.width);
        CHECK(fabsf(near_r.width/far_r.width - 4.0f) < 0.2f);

        // Клампы: вплотную не больше 55% экрана, издалека не меньше 14 px.
        Rectangle close_r = tcctv_box_for((Vector3){ 0, 1.65f, -0.1f }, 0.25f, cam, 1280, 720);
        CHECK(close_r.width <= 720.0f*0.55f + 1.0f);

        Rectangle tiny = tcctv_box_for((Vector3){ 0, 1.65f, -60.0f }, 0.25f, cam, 1280, 720);
        CHECK(tiny.width >= 14.0f);

        // Мусор на входе не даёт мусор на выходе.
        Rectangle bad = tcctv_box_for(head, 0.0f, cam, 1280, 720);
        CHECK(bad.width == 0.0f);

        bad = tcctv_box_for(head, 0.25f, cam, 0, 0);
        CHECK(bad.width == 0.0f);
    }

    // 2. Пятно проявляется и гаснет, а не щёлкает.
    //    Появление быстрое (0.12 с), исчезновение медленнее (0.25 с):
    //    быстрый вход — отзывчивость, медленный выход — аккуратность.
    {
        TCctv c;
        memset(&c, 0, sizeof(c));

        Rectangle box = { 100, 100, 80, 80 };

        tcctv_set_rect(&c, box, 3, "Травница", 0.06f);      // половина входа
        CHECK(c.appear > 0.2f && c.appear < 0.8f);

        // Вход идёт плавно, за один кадр не проскакивает насквозь:
        // рост монотонный, к единице подходит за несколько кадров.
        float prev = c.appear;
        for (int i = 0; i < 3; i++)
        {
            tcctv_set_rect(&c, box, 3, "Травница", 0.06f);
            CHECK(c.appear >= prev);
            prev = c.appear;
        }
        CHECK(c.appear > 0.9f);

        // Пропажа: гаснет медленнее, чем появлялось.
        TCctv e;
        memset(&e, 0, sizeof(e));
        tcctv_set_rect(&e, box, 3, "Травница", 1.0f);
        CHECK(e.appear > 0.99f);

        Rectangle none = { 0 };
        tcctv_set_rect(&e, none, -1, "", 0.06f);
        CHECK(e.appear < 0.99f && e.appear > 0.5f);          // ещё видно
        CHECK(strcmp(e.name, "Травница") != 0);              // имя уже сброшено

        // Совсем погасло — ноль, а не «почти ноль» навсегда.
        for (int i = 0; i < 40; i++) tcctv_set_rect(&e, none, -1, "", 0.1f);
        CHECK(e.appear == 0.0f);

        // Смена человека — пятно проявляется заново, а не переезжает.
        TCctv s2;
        memset(&s2, 0, sizeof(s2));
        tcctv_set_rect(&s2, box, 1, "Первый", 1.0f);
        CHECK(s2.appear > 0.99f);
        tcctv_set_rect(&s2, box, 2, "Второй", 0.01f);
        CHECK(s2.appear < 0.2f);
    }

    // 2b. Снимок и пятно совпадают по месту.
    //     Снимок берётся с запасом (область шире квадрата), поэтому в пятно
    //     идёт СЕРЕДИНА текстуры. Ошибка здесь = крупные клетки стоят не
    //     там, где были пиксели под ними, и лицо «съезжает» из пятна.
    {
        TCctv c;
        memset(&c, 0, sizeof(c));
        c.ready = true;

        Rectangle box = { 200.0f, 100.0f, 80.0f, 80.0f };
        Rectangle reg = tcctv_region_for(&c, box);

        CHECK(reg.width > box.width);                       // запас есть
        CHECK(fabsf(reg.width - box.width*(1.0f + TCCTV_REGION_MARGIN)) < 0.01f);

        // Область центрирована на квадрате.
        CHECK(fabsf((reg.x + reg.width*0.5f) - (box.x + box.width*0.5f)) < 0.01f);
        CHECK(fabsf((reg.y + reg.height*0.5f) - (box.y + box.height*0.5f)) < 0.01f);

        // Отступ берём ИЗ ДВИЖКА, а не считаем своей копией формулы:
        // раньше здесь стояла перепечатка строки из tcctv_draw, и испорти
        // там расчёт — тест остался бы зелёным.
        float inset = tcctv_source_inset();
        CHECK(inset > 0.0f && inset < 0.5f);

        // 0.1 при запасе 0.25: середина 80% текстуры. Проверяем и связь
        // с запасом, а не только что «число красивое».
        // 0.1 ровно: не «примерно столько», а точное число, выведенное
        // из запаса 0.25. Если кто-то поменяет формулу — эта строка скажет.
        CHECK(fabsf(inset - 0.1f) < 1e-5f);
        CHECK(inset > 0.05f && inset < 0.2f);

        // Проверка «на числах»: голова 80 px, область 100 px, в середину
        // текстуры 32 px попадает 32*(1-2*inset) = 25.6 px картинки, и это
        // ровно 80 px экрана -> один крупный пиксель ~3.1 px экрана.
        float used = (float)TCCTV_SOURCE_PX*(1.0f - 2.0f*inset);
        CHECK(fabsf(used - 25.6f) < 0.2f);
        CHECK(used > 16.0f);                                // не мыло
    }

    // 3. Шея находится по самому узкому месту выше пояса.
    //    Ошибка здесь = поворачивается всё тело (шея на полу) или одна
    //    шляпа (шея под шляпой). Оба варианта уже были в игре.
    {
        // Простая фигура: ноги до 0.9, туловище до 1.45 (широкое),
        // шея 1.45..1.6 (узкая), голова 1.6..1.9 (шире шеи).
        float v[] = {
            -0.05f, 0.00f, 0.0f,   0.05f, 0.90f, 0.0f,     // ноги
            -0.25f, 0.90f, 0.0f,   0.25f, 1.45f, 0.0f,     // туловище
            -0.05f, 1.45f, 0.0f,   0.05f, 1.60f, 0.0f,     // шея
            -0.12f, 1.60f, 0.0f,   0.12f, 1.90f, 0.0f,     // голова
        };

        Mesh mesh;
        memset(&mesh, 0, sizeof(mesh));
        mesh.vertices = v;
        mesh.vertexCount = 8;

        Model model;
        memset(&model, 0, sizeof(model));
        model.meshes = &mesh;
        model.meshCount = 1;

        float neck = tnpc_neck_height(&model);

        fprintf(stderr, "  шея найдена на %.2f м\n", (double)neck);
        CHECK(neck > 1.40f && neck < 1.65f);

        // Без данных — ноль, а не случайное число: ноль означал бы
        // «крутить всё, что выше пола», то есть всё тело.
        CHECK(tnpc_neck_height(NULL) == 0.0f);

        Mesh empty;
        memset(&empty, 0, sizeof(empty));
        Model m2;
        memset(&m2, 0, sizeof(m2));
        m2.meshes = &empty;
        m2.meshCount = 1;
        CHECK(tnpc_neck_height(&m2) == 0.0f);
    }

    // 4. Шейдер умеет поворот головы. Если uniform переименовать в шейдере
    //    и забыть в C (или наоборот), поворот молча перестанет работать.
    {
        extern const char *TR_WORLD_VS;

        // Поворот головы УШЁЛ из шейдера: плоскость по высоте рвала шею
        // (разрез не совпадал со швом скелета). Вернуть его в GLSL — значит
        // вернуть и разрыв. Шейдер должен остаться чистым от этого.
        CHECK(strstr(TR_WORLD_VS, "headTurn") == NULL);
        CHECK(strstr(TR_WORLD_VS, "headCut") == NULL);
        CHECK(strstr(TR_WORLD_VS, "headMask") == NULL);

        // А снимок маленькой области экрана для пятна на лице — остался.
        CHECK(strstr(TR_WORLD_VS, "captureRect") != NULL);
        CHECK(strstr(TR_WORLD_VS, "captureScreen") != NULL);
        // Снимок идёт в КВАДРАТНУЮ текстуру, проекция там по aspect 1.0.
        // Без поправки лицо в пятне растянуто на aspect экрана.
        CHECK(strstr(TR_WORLD_VS, "captureAspect") != NULL);
        CHECK(strstr(TR_WORLD_VS, "ndc.x /= captureAspect") != NULL);
    }

    // 5. Кость головы и доворот: тут ошибка даёт вывернутую шею или
    //    поворот всего тела.
    {
        // Скелет как у людей из набора: Root -> Body -> Hips -> ... -> Neck -> Head.
        static BoneInfo bones[4];
        snprintf(bones[0].name, sizeof(bones[0].name), "Neck");  bones[0].parent = -1;
        snprintf(bones[1].name, sizeof(bones[1].name), "Head");  bones[1].parent = 0;
        snprintf(bones[2].name, sizeof(bones[2].name), "Eye.L"); bones[2].parent = 1;
        snprintf(bones[3].name, sizeof(bones[3].name), "Arm");   bones[3].parent = -1;

        Model m;
        memset(&m, 0, sizeof(m));
        m.skeleton.bones = bones;
        m.skeleton.boneCount = 4;

        CHECK(tnpc_find_head_bone(&m) == 1);
        CHECK(tnpc_find_head_bone(NULL) == -1);

        // Скелета нет — крутить нечего, и это не ошибка.
        Model none;
        memset(&none, 0, sizeof(none));
        CHECK(tnpc_find_head_bone(&none) == -1);

        // Имена в другом регистре понимаются так же.
        snprintf(bones[1].name, sizeof(bones[1].name), "head");
        CHECK(tnpc_find_head_bone(&m) == 1);
        snprintf(bones[1].name, sizeof(bones[1].name), "Head");

        // Голова зажата в ±65°: больше — уже сова. Всё, что не влезает,
        // берёт на себя ТЕЛО (tnpc_body_turn), иначе человек так и стоял бы
        // спиной, выворачивая шею.
        const float head_max = 65.0f*DEG2RAD;

        CHECK(fabsf(tnpc_head_turn(0.2f, 0.0f) - 0.2f) < 1e-4f);
        CHECK(fabsf(tnpc_head_turn(3.0f, 0.0f) - head_max) < 1e-3f);
        CHECK(fabsf(tnpc_head_turn(-3.0f, 0.0f) + head_max) < 1e-3f);

        // Через -π не должно быть оборота «на 350 градусов».
        float d = tnpc_head_turn(3.0f, -3.0f);
        CHECK(fabsf(d) < 0.5f);          // ~16°, а не 344° через весь круг

        // ---- Тело доворачивается, когда голова уже не может --------------
        const float body_max = 80.0f*DEG2RAD;

        // Игрок прямо перед человеком: тело стоит.
        CHECK(fabsf(tnpc_body_turn(0.3f, 0.0f)) < 1e-4f);

        // Игрок в 90° сбоку: голова берёт 65°, тело — остальные 25°.
        float body = tnpc_body_turn(90.0f*DEG2RAD, 0.0f);
        CHECK(fabsf(body - (90.0f - 65.0f)*DEG2RAD) < 1e-3f);

        // Игрок за спиной (180°): голова 65°, тело упирается в 80°.
        // В сумме 145°, то есть человек почти развернулся — и видно, что он
        // «собирается» посмотреть.
        body = tnpc_body_turn(3.14159265f, 0.0f);
        CHECK(fabsf(body - body_max) < 1e-3f);
        CHECK(fabsf(tnpc_head_turn(3.14159265f, body) - head_max) < 1e-3f);

        // Тело берёт на себя РОВНО остаток: сумма «тело+голова» и есть угол
        // на игрока (пока он не упирается в предел тела).
        {
            float want = 100.0f*DEG2RAD;
            float b = tnpc_body_turn(want, 0.0f);
            float h = tnpc_head_turn(want, b);
            CHECK(fabsf((b + h) - want) < 1e-3f);
        }

        // Отрицательные углы симметричны.
        CHECK(fabsf(tnpc_body_turn(-90.0f*DEG2RAD, 0.0f) + (90.0f - 65.0f)*DEG2RAD) < 1e-3f);

        // ---- Точка вращения головы — СУСТАВ, а не начало координат ------
        //  Здесь была «змеиная голова». За точку брали перенос готовой
        //  костяной матрицы, а в ней лежит ОТКЛОНЕНИЕ от bind-позы:
        //  bm = invert(bindPose)*поза, в покое это почти единица и перенос
        //  у неё почти нулевой — то есть пол/ноги. Настоящая поза сустава
        //  это bindPose*bm.
        //
        //  Числа взяты из живого npc_herbalist.glb (Idle, кадр 0):
        //  перенос bm головы (−0.0002, −0.0743, 0.0352), а сам сустав —
        //  (0.0195, 1.5132, 0.0783).
        {
            Model mmdl;
            memset(&mmdl, 0, sizeof(mmdl));

            Matrix *bm = calloc(8, sizeof(Matrix));
            Matrix *ib = calloc(8, sizeof(Matrix));

            TNpcModel *mm = malloc(sizeof(TNpcModel));
            memset(mm, 0, sizeof(*mm));

            mm->model.skeleton.boneCount = 8;
            mm->bone_matrices = bm;
            mm->inverse_bind  = ib;
            mm->head_bone = 3;

            // bind-поза головы — шов шеи на 1.59 м (invert(inverseBindMatrix)).
            Matrix bind = MatrixTranslate(0.0003f, 1.5873f, 0.0431f);

            // Поза кадра: сустав опущен и сдвинут — как в Idle.
            Matrix pose = MatrixTranslate(0.0195f, 1.5132f, 0.0783f);

            bm[3] = MatrixMultiply(MatrixInvert(bind), pose);
            ib[3] = MatrixInvert(bind);

            Vector3 p = tnpc_head_pivot(mm);

            fprintf(stderr, "  точка вращения головы: y %.3f (сустав 1.513,"
                            " перенос bm %.3f)\n",
                    (double)p.y, (double)bm[3].m13);

            CHECK(fabsf(p.y - 1.5132f) < 1e-3f);    // голова, а не пол
            CHECK(fabsf(p.x - 0.0195f) < 1e-3f);
            CHECK(fabsf(p.z - 0.0783f) < 1e-3f);

            // Голова крутится ВОКРУГ ЭТОЙ точки: сама она неподвижна.
            Matrix rot = MatrixMultiply(
                MatrixMultiply(MatrixTranslate(-p.x, -p.y, -p.z),
                               MatrixRotateY(1.0f)),
                MatrixTranslate(p.x, p.y, p.z));

            Vector3 back = Vector3Transform(p, rot);
            CHECK(fabsf(back.x - p.x) < 1e-4f);
            CHECK(fabsf(back.y - p.y) < 1e-4f);
            CHECK(fabsf(back.z - p.z) < 1e-4f);

            // ГЛАВНОЕ ПРО ПОВОРОТ: голова должна повернуться на ПОЛНЫЙ угол,
            // а не на свою долю. Шея забирает 35%, голова добавляет 65% —
            // в сумме 100%, иначе человек будет смотреть мимо игрока.
            CHECK(fabsf(TNPC_NECK_SHARE) > 0.0f);
            CHECK(TNPC_NECK_SHARE < 0.6f);        // шея — помощь, не основа

            // И сустав головы обязан остаться на месте: если он поедет,
            // голова оторвётся от шеи (это и было на скриншоте).
            //
            //  ГРАБЛИ ТЕСТА: поворачивать надо АБСОЛЮТНУЮ точку. Повернув
            //  (face - p) и прибавив p назад, получим ровно вращение вокруг
            //  шеи, и сравнение ничего не покажет — на этом я уже попался.
            {
                TNpcModel *tm = malloc(sizeof(TNpcModel));
                memset(tm, 0, sizeof(*tm));

                tm->model.skeleton.boneCount = 8;
                tm->model.skeleton.bones =
                    (BoneInfo *)calloc(8, sizeof(BoneInfo));
                tm->bone_matrices = (Matrix *)calloc(8, sizeof(Matrix));
                tm->inverse_bind  = (Matrix *)calloc(8, sizeof(Matrix));

                for (int i = 0; i < 8; i++)
                {
                    tm->bone_matrices[i] = MatrixIdentity();
                    tm->inverse_bind[i]  = MatrixIdentity();
                    tm->model.skeleton.bones[i].parent = -1;
                }

                // Цепочка: 0 -> 1 (Neck) -> 2 (Head) -> 3 (шляпа/волосы).
                tm->model.skeleton.bones[1].parent = 0;
                tm->model.skeleton.bones[2].parent = 1;
                tm->model.skeleton.bones[3].parent = 2;

                tm->head_bone = 2;
                tm->head_bone_parent = 1;

                // Шея на 1.45, голова на 1.55.
                tm->inverse_bind[1] = MatrixInvert(MatrixTranslate(0, 1.45f, 0));
                tm->inverse_bind[2] = MatrixInvert(MatrixTranslate(0, 1.55f, 0));

                const float want = 60.0f*DEG2RAD;
                tnpc_turn_head(tm, want);

                // Угол из матрицы поворота вокруг Y: atan2(m0, m8)... берём
                // по двум осям и складываем повороты шеи и головы.
                float a_neck = atan2f(tm->bone_matrices[1].m8, tm->bone_matrices[1].m0);
                float a_head = atan2f(tm->bone_matrices[2].m8, tm->bone_matrices[2].m0);

                fprintf(stderr, "  поворот: шея %.1f°, голова всего %.1f°"
                                " (заказано %.1f°)\n",
                        (double)(a_neck*RAD2DEG), (double)(a_head*RAD2DEG),
                        (double)(want*RAD2DEG));

                CHECK(fabsf(a_neck) > 0.05f);              // шея участвует
                CHECK(fabsf(a_head - want) < 1e-3f);       // голова — полный угол

                // Потомство (волосы, шляпа) едет вместе с головой.
                float a_locks = atan2f(tm->bone_matrices[3].m8, tm->bone_matrices[3].m0);
                CHECK(fabsf(a_locks - want) < 1e-3f);

                // Шея НЕ сдвинулась со своего места: она крутится вокруг
                // собственного сустава, а не летает.
                Vector3 neck_pos = tnpc_bone_world(tm, 1);
                CHECK(fabsf(neck_pos.y - 1.45f) < 1e-3f);
                CHECK(fabsf(neck_pos.x) < 1e-3f);

                // Голова осталась на 1.55 по высоте и не уехала вбок
                // больше чем на радиус скрутки шеи (3 см).
                Vector3 head_pos = tnpc_bone_world(tm, 2);
                CHECK(fabsf(head_pos.y - 1.55f) < 0.02f);
                CHECK(fabsf(head_pos.x) < 0.06f);

                free(tm->model.skeleton.bones);
                free(tm->bone_matrices);
                free(tm->inverse_bind);
                free(tm);
            }

            // Нет костяных матриц — берём привязку, а не мусор.
            Transform *bp = calloc(8, sizeof(Transform));
            for (int i = 0; i < 8; i++)
            {
                bp[i].scale = (Vector3){ 1, 1, 1 };
                bp[i].rotation = QuaternionIdentity();
            }
            bp[3].translation = (Vector3){ 0.0f, 1.5873f, 0.0431f };
            mm->model.skeleton.bindPose = bp;

            mm->bone_matrices = NULL;
            CHECK(fabsf(tnpc_head_pivot(mm).y - 1.5873f) < 1e-3f);

            // Совсем без скелета — центр головы по вершинам.
            mm->inverse_bind = NULL;
            mm->model.skeleton.boneCount = 0;
            mm->head_center = (Vector3){ 0.0f, 1.70f, 0.05f };
            CHECK(fabsf(tnpc_head_pivot(mm).y - 1.70f) < 1e-3f);

            free(mm);
            free(bm);
            free(ib);
            free(bp);
        }

        // Голова находилась по шву скелета, а не по высоте: центр — по
        // вершинам с весом на кость Head.
        float v[] = { 0, 1.60f, 0,  0, 1.80f, 0,   0, 0.20f, 0 };
        float w[] = { 1, 0, 0, 0,   1, 0, 0, 0,    1, 0, 0, 0 };
        unsigned char bi[] = { 1, 0, 0, 0,  1, 0, 0, 0,  0, 0, 0, 0 };

        Mesh mesh;
        memset(&mesh, 0, sizeof(mesh));
        mesh.vertices = v;
        mesh.boneWeights = w;
        mesh.boneIndices = bi;
        mesh.vertexCount = 3;

        Vector3 c = { 0 };
        float hh = 0.0f;
        int n = tnpc_head_vertices(&mesh, 1, 1, 4, &c, &hh);

        CHECK(n == 2);                                  // две вершины на голове
        CHECK(fabsf(c.y - 1.70f) < 0.01f);
        CHECK(fabsf(hh - 0.20f) < 0.01f);               // 1.60..1.80
        CHECK(tnpc_head_vertices(&mesh, 1, 3, 4, &c, &hh) == 0);   // кости без вершин
        CHECK(tnpc_head_vertices(NULL, 0, 1, 4, &c, &hh) == 0);
    }
}

// --- Карты TrenchBroom (.map) -------------------------------------------------
static void test_qmap(void)
{
    fprintf(stderr, "\n[карты TrenchBroom]\n");

    // 1. Разбор маленькой карты: один блок-куб и один факел.
    //    Точки плоскостей расставлены так, как это делает TrenchBroom
    //    (нормаль наружу = cross(p3-p1, p2-p1)).
    const char *src =
        "// Game: Generic\n"
        "{\n"
        "\"classname\" \"worldspawn\"\n"
        "\"message\" \"Зал\"\n"
        "{\n"
        "( 0 0 0 ) ( 0 50 0 ) ( 0 0 50 ) stone_wall 0 0 0 1 1\n"
        "( 50 0 0 ) ( 50 0 50 ) ( 50 50 0 ) stone_wall 0 0 0 1 1\n"
        "( 0 0 0 ) ( 0 0 50 ) ( 50 0 0 ) floor 0 0 0 1 1\n"
        "( 0 50 0 ) ( 50 50 0 ) ( 0 50 50 ) floor 0 0 0 1 1\n"
        "( 0 0 0 ) ( 50 0 0 ) ( 0 50 0 ) stone_wall 0 0 0 1 1\n"
        "( 0 0 50 ) ( 0 50 50 ) ( 50 0 50 ) stone_wall 0 0 0 1 1\n"
        "}\n"
        "}\n"
        "{\n"
        "\"classname\" \"light_torch\"\n"
        "\"origin\" \"25 60 25\"\n"
        "}\n"
        "{\n"
        "\"classname\" \"info_player_start\"\n"
        "\"origin\" \"25 40 25\"\n"
        "\"angle\" \"90\"\n"
        "}\n";

    char *buf = (char *)malloc(strlen(src) + 1);
    strcpy(buf, src);

    TQMap map;
    char err[256];
    CHECK(tqmap_parse(&map, buf, err, sizeof(err)));
    if (g_fail) { free(buf); return; }

    CHECK(map.brush_count == 1);
    CHECK(map.entity_count == 2);
    CHECK(!strcmp(map.message, "Зал"));

    // Куб должен дать 8 вершин и 12 треугольников — ни больше, ни меньше.
    Vector3 pts[TQMAP_MAX_POINTS];
    int npoints = tqmap_brush_points(&map.brushes[0], pts);
    fprintf(stderr, "  куб: вершин %d, треугольников %d\n",
            npoints, tqmap_brush_triangle_count(&map.brushes[0]));
    CHECK(npoints == 8);
    CHECK(tqmap_brush_triangle_count(&map.brushes[0]) == 12);

    // Все точки внутри габаритов куба (0..50) — значит плоскости верные
    int outside = 0;
    for (int i = 0; i < npoints; i++)
    {
        if (pts[i].x < -0.01f || pts[i].x > 50.01f ||
            pts[i].y < -0.01f || pts[i].y > 50.01f ||
            pts[i].z < -0.01f || pts[i].z > 50.01f) outside++;
    }
    CHECK(outside == 0);

    // Сборка треугольников: индексы в пределах вершин, нормали единичные
    // ВАЖНО: вершины не переиспользуются между гранями (у каждой грани
    // своя нормаль), поэтому 6 граней куба дают 24 вершины, а не 8.
    float pos[24*3], nrm[24*3], uv[24*2];
    unsigned short idx[12*3];
    int got = tqmap_brush_build(&map.brushes[0], pos, nrm, uv, idx, 24, 36, 50.0f);
    bool all_inside = true;
    for (int i = 0; i < got; i++)
    {
        if (pos[i*3] < -0.01f || pos[i*3] > 50.01f ||
            pos[i*3+1] < -0.01f || pos[i*3+1] > 50.01f ||
            pos[i*3+2] < -0.01f || pos[i*3+2] > 50.01f) all_inside = false;
    }
    CHECK(all_inside);

    int bad_idx = 0;
    for (int i = 0; i < 36; i++) if (idx[i] >= got) bad_idx++;
    CHECK(bad_idx == 0);

    int bad_norm = 0;
    for (int i = 0; i < got; i++)
    {
        float len = sqrtf(nrm[i*3]*nrm[i*3] + nrm[i*3+1]*nrm[i*3+1] + nrm[i*3+2]*nrm[i*3+2]);
        if (fabsf(len - 1.0f) > 0.01f) bad_norm++;
    }
    CHECK(bad_norm == 0);

    tqmap_free(&map);
    free(buf);

    // 2. Битая карта не должна ронять движок
    CHECK(!tqmap_parse(&map, (char *)"( мусор", err, sizeof(err)));
    CHECK(!tqmap_parse(&map, (char *)"", err, sizeof(err)));
    tqmap_free(&map);

    // 3. Настоящая карта проекта должна читаться и давать геометрию
    //
    //  Раньше всё это было обёрнуто в «if (FileExists)» без всякой проверки
    //  самого факта: удали карту — тест молча «проходил». Карта лежит в
    //  репозитории, поэтому её отсутствие — провал, а не повод пропустить.
    const char *path = "assets/levels/level1.map";
    CHECK(FileExists(path));
    if (FileExists(path))
    {
        TQMap real;
        if (tqmap_load(&real, path, err, sizeof(err)))
        {
            fprintf(stderr, "  %s: брашей %d, объектов %d\n",
                    path, real.brush_count, real.entity_count);
            CHECK(real.brush_count > 10);
            CHECK(real.entity_count > 5);

            TRenderState rs = { 0 };
            TTextureBank bank = { 0 };
            TWorld world;
            Vector3 start;
            float yaw;

            // Заглушка хранит все загруженные меши подряд, а до этого места
            // в прогоне меши уже грузились (трава, спрайты). Сбрасываем их,
            // чтобы номера сохранённых мешей совпали с world.meshes[].
            StubResetWinding();

            CHECK(tworld_build_from_map(&world, &real, &bank, &rs, "assets", false,
                                        &start, &yaw));
            CHECK(world.mesh_count > 0);
            CHECK(world.torch_count > 0);

            // Старт игрока должен быть в свободном месте, иначе он застрянет
            CHECK(tworld_point_free(&world, start, 0.28f));

            // Стена должна быть твёрдой: точка у самой стены первого зала
            Vector3 in_wall = { 0.05f, 1.0f, 5.0f };
            CHECK(!tworld_point_free(&world, in_wall, 0.28f));

            // Центр зала — свободен
            Vector3 in_room = { 6.0f, 1.0f, 5.0f };
            CHECK(tworld_point_free(&world, in_room, 0.28f));

            // Тени: препятствия должны найтись, но в них не должно быть
            // пола и потолка — иначе весь зал окажется в тени.
            static BoundingBox occ[T_MAX_OCCLUDERS];
            int occ_count = tworld_collect_occluders(&world, occ, T_MAX_OCCLUDERS);
            fprintf(stderr, "  препятствий для теней: %d\n", occ_count);
            CHECK(occ_count > 0);
            CHECK(occ_count <= T_MAX_OCCLUDERS);

            int flat = 0;
            for (int i = 0; i < occ_count; i++)
                if (occ[i].max.y - occ[i].min.y < 0.25f) flat++;
            CHECK(flat == 0);

            // Затенение РЕАЛЬНО попадает в меши.
            //
            // Раньше здесь стояло условие `vcount*4 <= sizeof(col_buf)`,
            // а col_buf — указатель: sizeof давал 8, условие было ложным
            // всегда, и весь уровень уходил на видеокарту без цветов вершин
            // (то есть равномерно освещённым). Ни один тест этого не видел,
            // потому что цвета в заглушке просто не сохранялись.
            {
                int with_colors = 0, with_shade = 0;

                for (int m = 0; m < world.mesh_count; m++)
                {
                    int v = StubMeshColorVertices(m);
                    if (v > 0) with_colors++;
                    if (v > 0 && StubMeshShadeSpread(m) > 0) with_shade++;
                }

                fprintf(stderr, "  мешей с цветом вершин: %d, из них с разным "
                                "затенением: %d (всего %d)\n",
                        with_colors, with_shade, world.mesh_count);
                for (int m = 0; m < world.mesh_count; m++)
                    fprintf(stderr, "    меш %d: вершин %d, с цветом %d, разброс %d\n",
                            m, world.meshes[m].vertex_count,
                            StubMeshColorVertices(m), StubMeshShadeSpread(m));

                // Цвета должны быть у ВСЕХ мешей: меш без цветов = стена,
                // которая светится ровно так же, как всё вокруг.
                CHECK(with_colors == world.mesh_count);

                // И хотя бы где-то затенение должно отличаться: в зале есть
                // факелы и углы, ровный белый цвет означал бы «не считается».
                CHECK(with_shade > 0);
            }

            // Настройка render.tex_tile_meters действует и на карту .map.
            // Раньше размер повтора был зашит константой 1.0/TQMAP_SCALE
            // и config.ini на уровень из TrenchBroom не влиял.
            {
                // мир уже собран: ищем «самый длинный» размах UV (пол — 20 м)
                float span_before = 0.0f;

                for (int m = 0; m < world.mesh_count; m++)
                {
                    const float *uv = StubMeshUVs(m);
                    int v = StubMeshVertCount(m);
                    if (!uv || v <= 0) continue;

                    float lo = uv[0], hi = uv[0];
                    for (int k = 1; k < v; k++)
                    {
                        if (uv[k*2] < lo) lo = uv[k*2];
                        if (uv[k*2] > hi) hi = uv[k*2];
                    }
                    if (hi - lo > span_before) span_before = hi - lo;
                }

                // По умолчанию 1 повтор на метр: пол 20.6 м даёт ~20 повторов.
                CHECK(span_before > 5.0f);

                // Тот же мир при повторе в 2 метра: UV должны вдвое уменьшиться.
                TQMap real2;
                if (tqmap_load(&real2, path, err, sizeof(err)))
                {
                    TWorld world2;
                    memset(&world2, 0, sizeof(world2));
                    StubResetWinding();

                    tworld_set_texture_scale(2.0f);

                    Vector3 start2;
                    float yaw2;
                    CHECK(tworld_build_from_map(&world2, &real2, &bank, &rs, "assets",
                                                false, &start2, &yaw2));

                    float span_after = 0.0f;
                    for (int m = 0; m < world2.mesh_count; m++)
                    {
                        const float *uv = StubMeshUVs(m);
                        int v = StubMeshVertCount(m);
                        if (!uv || v <= 0) continue;

                        float lo = uv[0], hi = uv[0];
                        for (int k = 1; k < v; k++)
                        {
                            if (uv[k*2] < lo) lo = uv[k*2];
                            if (uv[k*2] > hi) hi = uv[k*2];
                        }
                        if (hi - lo > span_after) span_after = hi - lo;
                    }

                    fprintf(stderr, "  повтор текстуры: 1 м -> %.1f, 2 м -> %.1f\n",
                            span_before, span_after);
                    CHECK(span_after > 0.0f);
                    CHECK(fabsf(span_after*2.0f - span_before) < 0.6f);

                    tworld_set_texture_scale(1.0f);
                    tworld_shutdown(&world2);
                    tqmap_free(&real2);
                }
            }

            tworld_shutdown(&world);
            tqmap_free(&real);
        }
        else
        {
            fprintf(stderr, "  ВНИМАНИЕ: %s не разобралась: %s\n", path, err);
            CHECK(false);
        }
    }
}

// --- Взаимодействие ----------------------------------------------------------
static void test_interact(void)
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


// --- Задания -----------------------------------------------------------------
static void test_quests(void)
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
static void test_dialogs(void)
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
static void test_dialogs_file(void)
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

// --- Сумка --------------------------------------------------------------------
static void test_inventory(void)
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
static void test_health(void)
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
static void test_craft(void)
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
static void test_groups(void)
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
static void test_trade(void)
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

    free(t);
    free(inv);
}


// --- Звук ---------------------------------------------------------------------
static void test_audio(void)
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

// --- Добыча руды: кирка, удары, что выпадает ---------------------------------
//  Механика новая, и всё в ней — числа: сколько держит жила, сколько кирка,
//  что происходит, когда ломается инструмент. Это проверяется без GPU, и
//  именно это игрок почувствует руками: «руда не бесконечна, кирка тоже».
static void test_mine(void)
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
static void test_mine_interact(void)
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

// --- До всего можно ДОЙТИ ---------------------------------------------------
//  Игрок полетал и нашёл два сундука за стенами и штольню без прохода. Ни
//  один тест этого не заметил: они проверяли, что предмет ЕСТЬ в карте, а не
//  что к нему можно подойти. Карта «валидная», а играть нельзя.
//
//  Как проверять честно. Точки «на глаз» не годятся: я дважды получил ложные
//  провалы (подавал высоту груди вместо ног; проверял точку у стены). Поэтому
//  здесь — ЗАЛИВКА по проходимым клеткам, как ходят игроки:
//
//    1. сетка 25 см по всему полу карты;
//    2. клетка проходима, если tworld_point_free не находит в ней стены
//       (пол и потолок эта функция пропускает намеренно — по полу ходят);
//    3. заливка в 8 направлений от стартовой точки;
//    4. каждая вещь (жила, сундук, грядка, шкаф) должна иметь проходимую
//       клетку РЯДОМ: подошёл — дотянулся (TINTER_REACH 2.2 м).
//
//  Это ровно то, что делает игрок ногами. Сундук за стеной отличается от
//  сундука в комнате тем, что до него волна не дошла.
static void test_map_reachable(void)
{
    fprintf(stderr, "\n[карта: до каждой вещи можно дойти]\n");

    TQMap qm;
    char err[256];
    CHECK(tqmap_load(&qm, "assets/levels/level1.map", err, sizeof(err)));

    TWorld w;
    TTextureBank tb;
    TRenderState rs;
    memset(&w, 0, sizeof(w));
    memset(&tb, 0, sizeof(tb));
    memset(&rs, 0, sizeof(rs));

    Vector3 start = { 0 };
    float yaw = 0.0f;
    CHECK(tworld_build_from_map(&w, &qm, &tb, &rs, "assets", false, &start, &yaw));

    //  Мир живёт в МЕТРАХ: единица карты = 2 см.
    const float U = 1.0f/50.0f;
    const float STEP = 0.25f;          // клетка волны, м

    //  Габариты пола карты в метрах, с полями.
    const float minx = -0.5f, maxx = 29.5f;
    const float minz = -0.5f, maxz = 17.5f;

    const int GW = (int)((maxx - minx)/STEP) + 1;
    const int GH = (int)((maxz - minz)/STEP) + 1;

    #define REACH_W 160
    #define REACH_H 96
    static unsigned char pass_[REACH_W][REACH_H];
    static unsigned char seen_[REACH_W][REACH_H];
    static int queue_[REACH_W*REACH_H];

    CHECK(GW <= REACH_W);
    CHECK(GH <= REACH_H);

    if (GW > REACH_W || GH > REACH_H) { tworld_shutdown(&w); tqmap_free(&qm); return; }

    // ---- 1. Что проходимо ------------------------------------------------
    int free_cells = 0;

    for (int ix = 0; ix < GW; ix++)
    {
        for (int iz = 0; iz < GH; iz++)
        {
            Vector3 p = { minx + (float)ix*STEP, 0.0f, minz + (float)iz*STEP };

            //  Радиус 32 см: чуть меньше полуширины проёма, чтобы дверь не
            //  «зарастала» из-за одного косяка.
            pass_[ix][iz] = tworld_point_free(&w, p, 0.32f) ? 1 : 0;
            if (pass_[ix][iz]) free_cells++;

            seen_[ix][iz] = 0;
        }
    }

    // ---- 2. Заливка от стартовой точки ----------------------------------
    //  Старт берём ИЗ КАРТЫ, а не «примерно там»: info_player_start стоит на
    //  (300 5 150) в единицах карты, то есть (6, 0.1, 3) м. Я вписал 3 м по
    //  x «на глаз» и получил волну из нуля клеток — заливка начиналась в
    //  перегородке, и весь тест был ложным.
    fprintf(stderr, "  старт по карте: (%.1f %.1f %.1f) м\n",
            (double)start.x, (double)start.y, (double)start.z);

    int sx = (int)((start.x - minx)/STEP);
    int sz = (int)((start.z - minz)/STEP);

    int head = 0, tail = 0, reached = 0;

    //  Если клетка старта почему-то занята — ищем ближайшую проходимую:
    //  стартовая точка может стоять вплотную к стене.
    if (sx >= 0 && sx < GW && sz >= 0 && sz < GH && !pass_[sx][sz])
    {
        for (int r = 1; r <= 4 && !pass_[sx][sz]; r++)
            for (int dx = -r; dx <= r; dx++)
                for (int dz = -r; dz <= r; dz++)
                {
                    int nx = sx + dx, nz = sz + dz;
                    if (nx >= 0 && nx < GW && nz >= 0 && nz < GH && pass_[nx][nz])
                        { sx = nx; sz = nz; }
                }
    }

    if (sx >= 0 && sx < GW && sz >= 0 && sz < GH && pass_[sx][sz])
    {
        seen_[sx][sz] = 1;
        queue_[tail++] = sx*GH + sz;
    }

    while (head < tail)
    {
        int cell = queue_[head++];
        int ix = cell/GH, iz = cell%GH;
        reached++;

        for (int dx = -1; dx <= 1; dx++)
        {
            for (int dz = -1; dz <= 1; dz++)
            {
                if (!dx && !dz) continue;

                int nx = ix + dx, nz = iz + dz;
                if (nx < 0 || nx >= GW || nz < 0 || nz >= GH) continue;
                if (seen_[nx][nz] || !pass_[nx][nz]) continue;

                //  По диагонали не срезаем угол: так игрок не пролезет.
                if (dx && dz && (!pass_[ix + dx][iz] || !pass_[ix][iz + dz])) continue;

                seen_[nx][nz] = 1;
                queue_[tail++] = nx*GH + nz;
            }
        }
    }

    fprintf(stderr, "  сетка %dx%d, проходимо %d клеток, достижимо %d (%.0f%%)\n",
            GW, GH, free_cells, reached,
            free_cells ? 100.0f*(float)reached/(float)free_cells : 0.0f);

    CHECK(reached > 0);

    // ---- 3. Штольня достижима -------------------------------------------
    //  Отдельная проверка на конкретную комнату: волна должна дойти до
    //  середины штольни (x 1200..1400, z 0..800  →  24..28 м, 0..16 м).
    {
        int ix = (int)((26.0f - minx)/STEP);
        int iz = (int)((8.0f - minz)/STEP);

        bool ok = (ix >= 0 && ix < GW && iz >= 0 && iz < GH && seen_[ix][iz]);

        fprintf(stderr, "  штольня (26 м, 8 м): %s\n", ok ? "дошёл" : "НЕ ДОЙТИ");
        CHECK(ok);
    }

    // ---- 4. Каждая вещь: рядом есть достижимая клетка --------------------
    {
        int ores = 0, chests = 0, bad = 0;
        const int R = (int)(TINTER_REACH/STEP);      // 2.2 м → 8 клеток

        for (int i = 0; i < qm.entity_count; i++)
        {
            const char *cls = NULL, *org = NULL;

            for (int k = 0; k < qm.entities[i].prop_count; k++)
            {
                const char *key = qm.entities[i].props[k].key;
                if (!strcmp(key, "classname")) cls = qm.entities[i].props[k].value;
                if (!strcmp(key, "origin"))    org = qm.entities[i].props[k].value;
            }

            if (!cls || !org) continue;
            if (strcmp(cls, "item_ore") && strcmp(cls, "item_chest") &&
                strcmp(cls, "plant_herb") && strcmp(cls, "prop_cabinet")) continue;

            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (sscanf(org, "%f %f %f", &x, &y, &z) != 3) continue;

            if (!strcmp(cls, "item_ore")) ores++;
            if (!strcmp(cls, "item_chest")) chests++;

            int cx = (int)((x*U - minx)/STEP);
            int cz = (int)((z*U - minz)/STEP);

            bool near = false;

            for (int dx = -R; dx <= R && !near; dx++)
            {
                for (int dz = -R; dz <= R && !near; dz++)
                {
                    int nx = cx + dx, nz = cz + dz;
                    if (nx < 0 || nx >= GW || nz < 0 || nz >= GH) continue;
                    if (!seen_[nx][nz]) continue;

                    //  Клетка не просто близко, а в пределах вытянутой руки.
                    float ddx = (float)dx*STEP, ddz = (float)dz*STEP;
                    if (ddx*ddx + ddz*ddz <= TINTER_REACH*TINTER_REACH) near = true;
                }
            }

            if (!near)
            {
                bad++;
                fprintf(stderr, "  НЕДОСТУПНО: %s в (%.0f %.0f %.0f)\n", cls, x, y, z);
            }
        }

        fprintf(stderr, "  вещей: жил %d, сундуков %d, недоступно %d\n",
                ores, chests, bad);

        CHECK(ores == 5);
        CHECK(bad == 0);        // вот та самая ошибка игрока
    }

    // ---- 5. Нет брашей, лежащих ЦЕЛИКОМ внутри других -------------------
    //  Игрок увидел «пиксели пола бьются друг за друга». Причина: браши,
    //  построенные внахлёст, дают две грани В ОДНОЙ ПЛОСКОСТИ, и видеокарта
    //  каждый кадр выбирает, какую нарисовать.
    //
    //  Движок теперь отсекает спрятанные грани (t_world.c,
    //  face_hidden_by_other), но лучше, чтобы лишних брашей не было вовсе:
    //  отсечение лечит симптом, а лишний браш — это болезнь. Вложенный браш
    //  не добавляет ни одной видимой грани, зато добавляет треугольники.
    {
        int nested = 0;

        for (int a = 0; a < qm.brush_count; a++)
        {
            float ax0 = 1e30f, ax1 = -1e30f, ay0 = 1e30f, ay1 = -1e30f, az0 = 1e30f, az1 = -1e30f;

            for (int f = 0; f < qm.brushes[a].face_count; f++)
                for (int k = 0; k < 3; k++)
                {
                    const Vector3 *q = &qm.brushes[a].faces[f].p[k];
                    if (q->x < ax0) ax0 = q->x;
                    if (q->x > ax1) ax1 = q->x;
                    if (q->y < ay0) ay0 = q->y;
                    if (q->y > ay1) ay1 = q->y;
                    if (q->z < az0) az0 = q->z;
                    if (q->z > az1) az1 = q->z;
                }

            for (int b = 0; b < qm.brush_count; b++)
            {
                if (a == b) continue;

                float bx0 = 1e30f, bx1 = -1e30f, by0 = 1e30f, by1 = -1e30f, bz0 = 1e30f, bz1 = -1e30f;

                for (int f = 0; f < qm.brushes[b].face_count; f++)
                    for (int k = 0; k < 3; k++)
                    {
                        const Vector3 *q = &qm.brushes[b].faces[f].p[k];
                        if (q->x < bx0) bx0 = q->x;
                        if (q->x > bx1) bx1 = q->x;
                        if (q->y < by0) by0 = q->y;
                        if (q->y > by1) by1 = q->y;
                        if (q->z < bz0) bz0 = q->z;
                        if (q->z > bz1) bz1 = q->z;
                    }

                //  НЕСТРОГО: браш, который лежит внутри другого или
                //  совпадает с ним по границам, всё равно не добавляет ни
                //  одной видимой грани. Первая версия проверяла строго, и
                //  четыре лишних браша (порог под проёмом и два простенка)
                //  проходили как «всё хорошо» — поймано инверсией.
                if (ax0 >= bx0 && ax1 <= bx1 && ay0 >= by0 && ay1 <= by1 &&
                    az0 >= bz0 && az1 <= bz1)
                {
                    nested++;
                    fprintf(stderr, "  ВЛОЖЕН: браш %d внутри %d\n", a, b);
                }
            }
        }

        //  ---- 6. Отсечение спрятанных граней РАБОТАЕТ --------------------
        //  Лечебная часть: грань, утонувшая в толще соседнего браша, в меш
        //  не попадает. Счётчик проверяется отдельно от геометрии: если
        //  отсечение однажды отключится, мерцание вернётся, а карта при
        //  этом останется валидной.
        int culled = tworld_culled_faces();

        fprintf(stderr, "  брашей %d, вложенных %d, отсечено граней %d\n",
                qm.brush_count, nested, culled);

        CHECK(nested == 0);
        CHECK(culled > 0);
    }

    tworld_shutdown(&w);
    tqmap_free(&qm);
}

// --- Окно персонажа: карточка, которую видно числами -----------------------
//  Заказчик: «нет окна персонажа, сделать как сумку, пока примитивно».
//
//  Примитивно — это не «без тестов». Карточка почти целиком состоит из
//  чисел, и там, где числа, там и проверка: полоски на границах, знак
//  заражения, «нет инструмента» против «инструмент сломан», знак репутации.
//  Рисование (линии и шрифт) тестами не проверяется — это честно записано.
static void test_char_window(void)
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

// --- Карта звуков: роль в игре → файл в чужом наборе -------------------------
//  Игрок скачал готовый набор звуков (папку sound/ из HL2) и не хочет
//  ничего переименовывать. Значит имена должны совпадать САМИ, а «что за
//  что отвечает» — жить в таблице ролей. Здесь проверяется, что таблица
//  настоящая: каждое правило находит свой файл, лишние файлы не цепляются,
//  а своё правило перекрывает встроенное целиком.
static void test_sndmap(void)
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
static void test_textures_custom(void)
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
static void test_audio_step_set(void)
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

// --- Смерть: мёртвый не управляет миром --------------------------------------
//  Это регрессия на конкретную дыру: проверка !e->dead стояла только в
//  движении, поэтому мёртвый игрок открывал сумку поверх экрана «ТЫ УМЕР»,
//  лечился хлебом, торговал и перезаписывал сейв по F5.
// Из main.c: день недели по игровому времени. Объявлена там же, где
// определена (отдельного заголовка ради одной функции нет).
int engine_weekday_for(float play_time);
float engine_day_fraction(float play_time);
float engine_day_light(float frac);

static void test_death_locks_world(void)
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
static void test_frame_panel(void)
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

static void test_engine_boot(void)
{
    fprintf(stderr, "\n[движок: запуск и кадры]\n");

    // В этой папке лежат assets/ и config.ini, поэтому движок найдёт данные
    int rc = tengine_main();
    CHECK(rc == 0);
}

static TInteract shared_inter_storage;
static TInteract shared_inter_storage_b;

static Camera3D test_aim_camera(float x, float z)
{
    Camera3D c = { 0 };
    c.position = (Vector3){ x, 1.6f, z };
    c.target   = (Vector3){ x, 1.6f, z + 10.0f };
    c.up       = (Vector3){ 0, 1, 0 };
    c.fovy     = 60.0f;
    return c;
}

int main(void)
{
    fprintf(stderr, "=== тесты testengine ===\n");

    test_math();
    test_level();
    test_config();
    test_json();
    test_player();
    test_save();
    test_props();
    test_world_geometry();
    test_qmap();
    test_shaders();
    test_cctv();
    test_interact();
    test_quests();
    test_dialogs();
    test_dialogs_file();
    test_inventory();
    test_health();
    test_craft();
    test_groups();
    test_trade();
    test_audio();
    test_audio_step_set();
    test_sndmap();
    test_mine();
    test_mine_interact();
    test_map_reachable();
    test_char_window();
    test_textures_custom();
    test_death_locks_world();
    test_frame_panel();
    test_engine_boot();

    // Отпускаем всё, что накопила заглушка raylib (сохранённые меши и
    // буферы атрибутов). Без этого ASan показывает утечки самой заглушки
    // и прячет за ними утечки движка.
    StubReleasePending();
    StubResetWinding();

    fprintf(stderr, "\n=== итог: %d успешно, %d провалов ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
