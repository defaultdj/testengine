// =============================================================================
//  t_boot.c — загрузка и остановка движка: конфиг, окно, мир, звук
// =============================================================================
//  Вынесено из main.c: engine_init — это ~620 строк последовательных шагов
//  загрузки, и держать их рядом с игровым циклом было дорого: правка кадра
//  требовала прокрутки через всю загрузку.
//
//  Порядок шагов важен: окно -> рендер -> текстуры -> уровень -> звук ->
//  интерфейс. Каждый шаг отмечается tlog_mark, чтобы «долго грузится» было
//  числом, а не гаданием. Ошибка на шаге не валит игру молча: пишем
//  TLOG_ERROR и решаем, можно ли продолжать (без карты — запасная комната).
// =============================================================================
#include "t_engine.h"
#include "t_log.h"

#include <time.h>      // time() — зерно прилавка на партию

// Ищем папку с данными: рядом с бинарником (в build/), и на уровень выше
// (в корне репозитория). Это спасает от "запустил из другой папки".
static void find_root(TEngine *e)
{
    const char *candidates[] = {
        ".",            // запуск из корня репозитория
        "..",           // запуск из build/
        "../..",
    };

    for (int i = 0; i < T_ARRAY_COUNT(candidates); i++)
    {
        // Признак корня — папка с уровнями: там лежит либо карта из
        // TrenchBroom (.map), либо старая карта из символов (.txt).
        char probe[512];
        snprintf(probe, sizeof(probe), "%s/assets/levels", candidates[i]);
        if (DirectoryExists(probe))
        {
            snprintf(e->root_dir, sizeof(e->root_dir), "%s", candidates[i]);
            return;
        }
    }

    snprintf(e->root_dir, sizeof(e->root_dir), ".");
}

// Читает файл целиком в malloc-строку. NULL, если не вышло.
static char *read_text_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size < 0 || size > 4*1024*1024) { fclose(f); return NULL; }

    char *buf = (char *)malloc((size_t)size + 1);
    if (!buf) { fclose(f); return NULL; }

    size_t got = fread(buf, 1, (size_t)size, f);
    buf[got] = '\0';
    fclose(f);
    return buf;
}

// Если карты нет — рисуем простую комнату, чтобы движок не падал
static void make_fallback_level(TLevel *lvl)
{
    static char text[4096];
    int n = 0;

    const int w = 16, h = 16;
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            bool border = (x == 0 || y == 0 || x == w - 1 || y == h - 1);
            char c = border ? '#' : '.';
            if (x == 8 && y == 12) c = 'S';
            if (!border && ((x + y) % 9 == 0)) c = 'T';
            text[n++] = c;
        }
        text[n++] = '\n';
    }
    text[n] = '\0';

    char err[256];
    tlevel_parse(lvl, text, 8, 8, err, sizeof(err));
}

// Прогресс загрузки 0..1 и подпись шага.
//
//  Шаги идут не по «количеству», а по ЦЕНЕ на реальном диске: окно быстрое,
//  текстуры (PNG + мипмапы) дорогие, модели glTF — самые дорогие. Числа
//  выбраны по замерам на ноутбуке; на старом винчестере порядок тот же, но
//  всё растянуто.
//
//  ВАЖНО: экран загрузки сам ничего не ускоряет. Он отвечает на вопрос
//  «игра думает или повисла» и показывает, на каком шаге она стоит.

static void load_step(const char *what, float progress)
{
    thud_loading_step(what, progress);
}

bool engine_init(TEngine *e)
{
    memset(e, 0, sizeof(*e));

    // Замер: с этого места считаем каждый шаг загрузки. Без чисел разговор
    // «долго грузится» — это гадание: виноват может быть и синтез звука, и
    // декодирование PNG, и чтение моделей.
    double t_step = tlog_ms_since_start();

    find_root(e);
    t_step = tlog_mark("конфиг и корень", t_step);

    // Конфиг
    char cfg_path[1100];
    snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", e->root_dir);
    if (tconfig_load(&e->cfg, cfg_path))
        TLOG_INFO("конфиг: %s (ключей из файла: %d)", cfg_path, e->cfg.keys_loaded);
    else
        TLOG_INFO("конфиг не найден (%s), работаю на значениях по умолчанию", cfg_path);

    // Окно
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
    InitWindow(e->cfg.window_width, e->cfg.window_height, "testengine — подземелье");
    SetExitKey(KEY_NULL);          // Esc не должен молча закрывать игру
    SetWindowMinSize(640, 400);

    if (e->cfg.fullscreen) ToggleFullscreen();
    if (e->cfg.vsync) SetTargetFPS(GetMonitorRefreshRate(0));

    t_step = tlog_mark("окно и OpenGL", t_step);

    TLOG_INFO("окно %dx%d, raylib %s", GetScreenWidth(), GetScreenHeight(), "6.2");

    // Экран загрузки. Дальше идут самые долгие шаги (текстуры, модели, звук),
    // и без него окно остаётся чёрным на всё это время.
    thud_loading_begin("testengine");
    load_step("renderer", 0.08f);

    // Шейдер мира
    trend_init(&e->render);

    // Квадрат с пикселями: один маленький снимок 32x32, из которого и
    // собирается пятно (см. t_cctv.h).
    tcctv_init(&e->cctv);

    // Текстуры (файлы + процедурные)
    char assets_dir[1100];
    snprintf(assets_dir, sizeof(assets_dir), "%s/assets", e->root_dir);
    ttex_init(&e->textures, assets_dir, e->cfg.textures_hidef);
    t_step = tlog_mark("текстуры (PNG + мипмапы)", t_step);
    load_step("textures", 0.28f);

    // Спрайт травы: assets/textures/sprite_herb_1.png, а если файла нет —
    // нарисуем пучок сами. Дальше трава в мире рисуется двумя плоскостями
    // крест-накрест (см. herb_draw_one в t_interact.c).
    {
        // Шесть пучков: полынь, крапива, белладонна и остальные травы
        // выглядят по-разному. Своя картинка кладётся в
        // assets/textures/sprite_herb_N.png — больше ничего менять не надо.
        static const char *herb_names[] = {
            "sprite_herb_1", "sprite_herb_2", "sprite_herb_3",
            "sprite_herb_4", "sprite_herb_5", "sprite_herb_6"
        };

        Texture2D herb = { 0 };
        int loaded = 0;

        for (int i = 0; i < 6; i++)
        {
            char file[1200];
            snprintf(file, sizeof(file), "%s/textures/%s.png", assets_dir, herb_names[i]);

            // Если файла нет — не рисуем «свою» траву, у нас уже есть шесть
            // готовых заглушек. Лишние процедурные тайлы только мешают.
            if (!FileExists(file)) continue;

            Texture2D t = tsprite_get(&e->sprites, herb_names[i], assets_dir);
            if (t.id > 0) { if (loaded == 0) herb = t; loaded++; }
        }

        if (loaded == 0)
        {
            // Файлов нет вообще — одна процедурная трава, чтобы грядки не пустовали
            herb = tsprite_get(&e->sprites, "sprite_herb_1", assets_dir);
            loaded = 1;
        }

        // ВАЖНО: тайл берём ПО ИМЕНИ, а не по текстуре.
        // Все спрайты живут в одном атласе, поэтому у них ОДИН id текстуры,
        // и поиск по id всегда возвращал тайл 0 — вся трава и все иконки
        // становились одной картинкой.
        int first_herb_seg = -1;
        for (int i = 0; i < 6; i++)
        {
            int seg = tsprite_segment_by_name(&e->sprites, herb_names[i]);
            if (seg >= 0) { first_herb_seg = seg; break; }
        }

        if (first_herb_seg < 0)
            first_herb_seg = tsprite_segment_by_name(&e->sprites, "sprite_herb_1");

        if (first_herb_seg < 0) first_herb_seg = 0;

        // Какой тайл какой траве. Загружены ВСЕ шесть, поэтому таблица идёт
        // подряд: sprite_herb_1 -> полынь, 2 -> крапива, 3 -> белладонна,
        // 4 -> трава, 5 -> мухомор, 6 -> запас (шестого вида нет, поэтому
        // тайл не используется: полынь находится по первому совпадению).
        // Список читает и `make assets` — он печатает его как есть, так что
        // расхождение с комментарием больше не спрячется.
        // Раньше вид выбирался хешем по названию, и три травы из пяти
        // получали один и тот же тайл — «трава снова непонятно какая».
        static const char *herb_item_names[] = {
            "полынь", "крапива", "белладонна", "трава", "мухомор", "полынь"
        };

        therb_set_names(herb_item_names, 6);
        therb_set_texture(herb, first_herb_seg);
        therb_set_variants(loaded);
        therb_set_lighting(e->cfg.ambient);

        // Монета: свой тайл в том же атласе.
        //
        // ВАЖНО: раньше монета вообще не грузилась в атлас — её тайл
        // искали по имени, а имени в атласе не было (вернётся -1), и слот
        // денег оставался с иконкой травы. Теперь спрайт загружаем.
        {
            char coin_file[1200];
            snprintf(coin_file, sizeof(coin_file),
                     "%s/textures/sprite_coin_1.png", assets_dir);

            if (FileExists(coin_file))
                tsprite_get(&e->sprites, "sprite_coin_1", assets_dir);
        }

        int coin_seg = tsprite_segment_by_name(&e->sprites, "sprite_coin_1");

        therb_set_item_sprites(e->sprites.atlas, first_herb_seg, coin_seg);

        // ---- Иконки предметов -------------------------------------------------
        //  У КАЖДОГО предмета своя картинка: бинт, хлеб, железо и трава не
        //  должны выглядеть одинаковым пучком. Грузим по таблице предметов:
        //  имя файла — item_<латиницей>.png. Нет файла — остаётся общий тайл.
        thud_reset_item_sprites();
        thud_set_item_atlas(e->sprites.atlas);
        thud_set_item_fallback(first_herb_seg, coin_seg);

        int icons = 0;

        for (int i = 0; i < tinv_def_count(); i++)
        {
            const TItemDef *def = tinv_def_at(i);
            if (!def) continue;

            char slug[64];
            if (!tinv_file_slug(def->name, slug, sizeof(slug))) continue;

            char file[160];
            snprintf(file, sizeof(file), "item_%s", slug);

            // Файл обязателен: без него получится процедурный «пучок травы»,
            // то есть снова одинаковые иконки. Лучше честно пропустить.
            char path[1400];
            snprintf(path, sizeof(path), "%s/textures/%s.png", assets_dir, file);
            if (!FileExists(path)) continue;

            int seg = -1;
            Texture2D tex = tsprite_get_named(&e->sprites, file, assets_dir, &seg);
            if (tex.id <= 0 || seg < 0) continue;

            thud_set_item_sprite(def->name, seg);
            icons++;
        }

        TLOG_INFO("иконок предметов: %d из %d", icons, tinv_def_count());
    }

    t_step = tlog_mark("спрайты и атлас", t_step);
    load_step("sprites", 0.40f);

    // ---- Люди ------------------------------------------------------------
    //  Модели загружаются по РОЛЯМ, а не по каждому человеку: две травницы
    //  в разных концах зала — одна модель. Если файлов нет, tnpc_init не
    //  падает, а рисует фигурки из кубиков.
    //  Шейдер передаём сразу: без него люди рисуются встроенным шейдером
    //  raylib, а в нём нет ни тумана, ни факелов, ни пикселизации лица.
    tnpc_init(&e->npcs, assets_dir, &e->render.world_shader);

    // Рамка вокруг человека считается по голове — модели ролей нужны ей.
    tinter_set_npc_set(&e->npcs);

    t_step = tlog_mark("модели людей (glTF)", t_step);
    load_step("models", 0.62f);

    // ---- Уровень --------------------------------------------------------
    //  Два формата:
    //    assets/levels/level1.map  — карта TrenchBroom (Quake .map), основной
    //    assets/levels/level1.txt  — старая карта из символов (запасной)
    //  Порядок именно такой: если рядом лежит карта из редактора,
    //  используется она.
    char qmap_path[1200];
    snprintf(qmap_path, sizeof(qmap_path), "%s/levels/level1.map", assets_dir);

    Vector3 start_pos = { 0.0f, 0.1f, 0.0f };
    float   start_yaw = 0.0f;
    bool    world_built = false;

    TQMap qmap;
    memset(&qmap, 0, sizeof(qmap));

    char qerr[256];
    if (FileExists(qmap_path) && tqmap_load(&qmap, qmap_path, qerr, sizeof(qerr)))
    {
        snprintf(e->level_path, sizeof(e->level_path), "%s", qmap_path);

        // tworld_build_from_map ждёт плотность текстуры в метрах на повтор
        tworld_set_texture_scale(e->cfg.tex_tile_meters);

        if (tworld_build_from_map(&e->world, &qmap, &e->textures, &e->render,
                                  assets_dir, e->cfg.textures_hidef,
                                  &start_pos, &start_yaw))
        {
            e->from_qmap = true;
            world_built = true;
            TLOG_INFO("уровень из TrenchBroom: %s", qmap_path);
        }
        else
        {
            TLOG_ERROR("карта '%s' не построилась — беру запасную", qmap_path);
        }

        // Саму карту больше не держим: геометрия уже на видеокарте
        tqmap_free(&qmap);
    }
    else if (FileExists(qmap_path))
    {
        TLOG_ERROR("карта '%s' не разобралась: %s", qmap_path, qerr);
    }

    if (!world_built)
    {
        // --- Старый формат: карта из символов -----------------------------
        snprintf(e->level_path, sizeof(e->level_path), "%s/levels/level1.txt", assets_dir);

        char *map_text = read_text_file(e->level_path);
        if (map_text)
        {
            char err[256];
            if (!tlevel_parse(&e->level, map_text, -1, -1, err, sizeof(err)))
            {
                TLOG_ERROR("ошибка в карте '%s': %s — беру встроенную комнату", e->level_path, err);
                make_fallback_level(&e->level);
            }
            free(map_text);
        }
        else
        {
            TLOG_WARN("карта '%s' не найдена, строю встроенную комнату", e->level_path);
            make_fallback_level(&e->level);
        }

        tworld_set_texture_scale(e->cfg.tex_tile_meters);
        if (!tworld_build(&e->world, &e->level, &e->textures, &e->render))
        {
            TLOG_ERROR("не удалось построить мир");
            return false;
        }

        start_pos = e->level.start_position;
        start_yaw = e->level.start_yaw;
    }

    // Старт игрока — из карты (info_player_start) или из старого формата
    e->level.start_position = start_pos;
    e->level.start_yaw = start_yaw;

    //  Геометрия — взаимодействию. Нужна для «за укрытием»: луч от глаз
    //  проверяет, есть ли между игроком и предметом стена, поэтому стена
    //  между нами — это стена, а не декорация.
    //
    //  ВАЖНО, какие два источника и почему оба:
    //    * e->level (сетка клеток) заполняется ТОЛЬКО для карт из символов.
    //      В игре с assets/levels/level1.map она нулевая — и tlevel_cell
    //      на любую точку отвечает WALL;
    //    * e->world (браши) — единственный источник стен для .map, и по
    //      нему же считается столкновение игрока (tworld_point_free).
    //
    //  Первая версия передавала только e->level. Итог: луч считал стеной всё
    //  вокруг, рамка появлялась лишь когда игрок почти упирался в предмет
    //  (проверено на 30 см: видимость 0.00). Поэтому мир передаётся всегда,
    //  а t_interact сам решает, по какому источнику считать.
    tinter_set_level(&e->level);
    tinter_set_world(&e->world);

    // Игрок
    tplayer_init(&e->player, e->level.start_position, e->level.start_yaw);
    tplayer_set_eye_height(&e->player, e->cfg.eye_height);
    e->player.walk_speed = e->cfg.move_speed;
    e->player.run_multiplier = e->cfg.run_multiplier;
    e->player.radius = e->cfg.player_radius;
    e->player.head_bob_amplitude = e->cfg.head_bob;

    // Сохранение
    snprintf(e->save_path, sizeof(e->save_path), "%s/saves/quicksave.json", e->root_dir);

    // Куда складывать снимки экрана: <корень>/shots. Путь абсолютный —
    // TakeScreenshot пишет от текущего каталога, а игра может быть запущена
    // откуда угодно (см. find_root).
    //  Явная проверка длины вместо «snprintf обрежет»: gcc предупреждает
    //  -Wformat-truncation, потому что корень до 1024 символов плюс "/shots"
    //  уже не влезает. Молча обрезанный путь хуже: снимки уедут в чужую
    //  папку с похожим именем.
    if (snprintf(e->shots_dir, sizeof(e->shots_dir), "%s/shots", e->root_dir)
            >= (int)sizeof(e->shots_dir))
    {
        TLOG_WARN("путь к снимкам слишком длинный — пишу в текущий каталог");
        snprintf(e->shots_dir, sizeof(e->shots_dir), "shots");
    }
    e->eye_open    = false;
    e->time_scale  = 1.0f;
    e->camera_hold = false;
    TSaveData save;
    // Память о положении окон интерфейса. Лежит рядом с сохранением игры,
    // но это отдельная мелочь: если файла нет — окна встанут по центру.
    tuistate_init(tuistate());

    char ui_path[1200];
    snprintf(ui_path, sizeof(ui_path), "%s/saves/ui.json", e->root_dir);
    tuistate_load(tuistate(), ui_path);

    if (tsave_read(e->save_path, &save) && !e->cfg.debug_camera_start)
    {
        // Сейв, записанный мёртвым, не загружаем как живой: иначе игрок
        // «оживал» бы на месте смерти, и смерть переставала что-либо
        // значить. Сам файл не трогаем — пусть решает игрок.
        if (save.dead)
        {
            TLOG_WARN("сохранение сделано в момент смерти — начинаю уровень заново");
        }
        else
        {
        // Стартуем с сохранения, но не в стене
        bool free_at_save = e->from_qmap
            ? tworld_point_free(&e->world, save.position, e->player.radius)
            : tplayer_position_free(&e->level, save.position, e->player.radius);

        if (free_at_save)
        {
            tplayer_teleport(&e->player, save.position, save.yaw);
            e->player.pitch = save.pitch;

            // Время тоже возвращаем: оно лежит в сейве и от него зависит
            // день недели, то есть привоз у торговца. Раньше play_time_sec
            // писался в файл, но при загрузке никуда не попадал — и после
            // каждого запуска «среда» отодвигалась на 16 минут вперёд.
            if (save.play_time_sec > 0)
            {
                e->play_time = (float)save.play_time_sec;

                e->weekday      = engine_weekday_for(e->play_time);
                e->weekday_seen = e->weekday;
            }

            TLOG_INFO("продолжаю с сохранённой позиции (время %.0f с, день %d)",
                      (double)e->play_time, e->weekday);
        }
        }
    }

    // ---- Объекты взаимодействия -------------------------------------------
    //  Источник — сама карта: объекты classname "item_chest", "plant_herb",
    //  "prop_cabinet", "item_note". Так их можно расставить мышкой в
    //  TrenchBroom и увидеть в игре без правки кода.
    tinter_init(&e->interact);
    tchar_init(&e->charwin);   // карточка персонажа: закрыта, окно по центру

    // Путь для запоминания положения окон — ПОСЛЕ tinter_init: тот делает
    // memset всей структуры, и выставленный раньше путь обнулялся, поэтому
    // окна не запоминали своё место между запусками (tinv сохранял пустую
    // строку, а tuistate_save с пустым путём просто ничего не пишет).
    snprintf(e->interact.bag.ui_state_path, sizeof(e->interact.bag.ui_state_path),
             "%s", ui_path);

    if (e->from_qmap)
    {
        TQMap things;
        char terr[256];
        if (tqmap_load(&things, qmap_path, terr, sizeof(terr)))
        {
            int added = 0;

            for (int i = 0; i < things.entity_count; i++)
            {
                const TQEntity *ent = &things.entities[i];

                const char *cls = NULL;
                const char *item = NULL;
                const char *count_s = NULL;
                const char *angle_s = NULL;
                for (int k = 0; k < ent->prop_count; k++)
                {
                    if (!strcmp(ent->props[k].key, "classname")) cls = ent->props[k].value;
                    if (!strcmp(ent->props[k].key, "item"))      item = ent->props[k].value;
                    if (!strcmp(ent->props[k].key, "count"))     count_s = ent->props[k].value;
                    if (!strcmp(ent->props[k].key, "angle"))     angle_s = ent->props[k].value;
                }
                if (!cls) continue;

                TThingKind kind;
                const char *default_item = NULL;

                if (!strcmp(cls, "item_chest"))          { kind = THING_CHEST;   default_item = "монеты"; }
                else if (!strcmp(cls, "prop_cabinet"))   { kind = THING_CABINET; default_item = "бинт"; }
                else if (!strcmp(cls, "plant_herb"))     { kind = THING_PLANT;   default_item = "трава"; }
                else if (!strcmp(cls, "prop_door"))      { kind = THING_DOOR; }
                else if (!strcmp(cls, "item_note"))      { kind = THING_NOTE; }
                else if (!strcmp(cls, "item_ore"))       { kind = THING_ORE;     default_item = "железо"; }
                else if (!strcmp(cls, "npc_talker"))     { kind = THING_NPC; }
                else continue;

                int count = count_s ? atoi(count_s) : (kind == THING_CHEST ? 5 : 1);

                // У человека «item» — это его имя. Передаём сразу: tinter_add
                // пишет его в name/title, а дописать имя потом значило бы
                // показать на 2D-рамке «человек» вместо «Травница».
                const char *npc_name_prop = NULL;
                if (kind == THING_NPC)
                    for (int k = 0; k < ent->prop_count; k++)
                        if (!strcmp(ent->props[k].key, "name")) npc_name_prop = ent->props[k].value;

                int idx = tinter_add(&e->interact, kind,
                                     tworld_point_from_map(ent->origin),
                                     npc_name_prop ? npc_name_prop
                                                   : (item ? item : default_item), count);
                if (idx >= 0 && kind == THING_NPC)
                {
                    // Имя и id разговора берём из свойств объекта:
                    //   "name" "Травница"  "dialog" "травница"
                    const char *nm = "Незнакомец";
                    const char *dg = "травница";
                    const char *sh = "";
                    for (int k = 0; k < ent->prop_count; k++)
                    {
                        if (!strcmp(ent->props[k].key, "name"))   nm = ent->props[k].value;
                        if (!strcmp(ent->props[k].key, "dialog")) dg = ent->props[k].value;
                        if (!strcmp(ent->props[k].key, "shop"))   sh = ent->props[k].value;
                    }
                    // У торговца разговора нет: сразу прилавок.
                    if (sh[0]) snprintf(e->interact.objects[idx].shop,
                                        sizeof(e->interact.objects[idx].shop), "%.47s", sh);
                    // Копируем через «усечённый» вариант: если в карте
                    // напишут слишком длинное имя, оно просто обрежется.
                    snprintf(e->interact.objects[idx].name,
                             sizeof(e->interact.objects[idx].name), "%.47s", nm);
                    snprintf(e->interact.objects[idx].dialog,
                             sizeof(e->interact.objects[idx].dialog), "%.47s", dg);

                    // Какая модель: у лавочника — торговец, у остальных —
                    // травница. Явно задать можно свойством "role".
                    //
                    // Значение — это имя РОЛИ: "herbalist", "merchant".
                    // Имя файла писать не надо, но и оно поймёт:
                    // "npc_merchant" — та же роль (см. role_name_eq).
                    const char *rl = sh[0] ? "merchant" : "herbalist";
                    for (int k = 0; k < ent->prop_count; k++)
                        if (!strcmp(ent->props[k].key, "role")) rl = ent->props[k].value;

                    snprintf(e->interact.objects[idx].npc_role,
                             sizeof(e->interact.objects[idx].npc_role), "%.23s", rl);

                    // Сразу в лог: кто, где и в какой роли. Иначе
                    // «не тот ассет» ищут глазами по карте, вместо того
                    // чтобы прочитать одну строку.
                    TLOG_INFO("человек: '%s' в (%.0f, %.0f), роль '%s'%s",
                              nm, ent->origin.x, ent->origin.z, rl,
                              sh[0] ? ", с прилавком" : "");

                    // Поворот из карты: "angle" в TrenchBroom — это градусы,
                    // 0 смотрит в +X. Переводим в радианы для MatrixRotateY.
                    if (angle_s)
                    {
                        float deg = (float)atof(angle_s);
                        e->interact.objects[idx].yaw = deg * 3.14159265f/180.0f;
                    }
                }
                if (idx >= 0 && kind == THING_NOTE)
                    snprintf(e->interact.objects[idx].text,
                             sizeof(e->interact.objects[idx].text),
                             "Кто-то оставил здесь записку...");

                if (idx >= 0) added++;
            }

            TLOG_INFO("объектов взаимодействия из карты: %d", added);
            tqmap_free(&things);
        }
    }
    else
    {
        // Старая карта из символов: ставим пару объектов рядом со стартом,
        // чтобы механика была видна и там.
        Vector3 sp = e->level.start_position;

        int chest = tinter_add(&e->interact, THING_CHEST,
                               (Vector3){ sp.x + 2.0f, 0.0f, sp.z }, "монеты", 5);
        if (chest >= 0) snprintf(e->interact.objects[chest].name, 48, "сундук");

        tinter_add(&e->interact, THING_PLANT,
                   (Vector3){ sp.x - 2.0f, 0.0f, sp.z + 1.0f }, "трава", 1);

        tinter_add(&e->interact, THING_CABINET,
                   (Vector3){ sp.x, 0.0f, sp.z + 2.5f }, "бинт", 2);

        TLOG_INFO("объектов взаимодействия (встроенный набор): %d", e->interact.object_count);
    }

    t_step = tlog_mark("уровень и объекты", t_step);
    load_step("level", 0.72f);

    // ---- Задания и диалоги -------------------------------------------------
    //  Сами реплики лежат в assets/dialogs/npc.txt и правятся без сборки.
    //  Задание задаётся здесь одной строкой: id, название, что принести,
    //  сколько, что дать в награду.
    thealth_init(&e->health, 100.0f);

    // Звук: все сэмплы синтезируются, внешних файлов нет (см. t_audio.c).
    if (!taudio_init(&e->audio, assets_dir))
        TLOG_WARN("звук недоступен — играем в тишине");

    t_step = tlog_mark("звук (синтез + ogg)", t_step);
    load_step("audio", 0.80f);

    tinv_init_defs();
    tquests_init(&e->quests);
    // Просим «травы» (любые), а не конкретно «траву»: иначе как только на
    // грядках появляются полынь и крапива, задание становится невыполнимым.
    tquests_add(&e->quests, "травница", "Травница просит три пучка травы",
                "травы", 3, "монеты", 15);

    memset(&e->dialogs, 0, sizeof(e->dialogs));
    {
        char dlg_path[1200];
        char err[256];
        snprintf(dlg_path, sizeof(dlg_path), "%s/dialogs/npc.txt", assets_dir);

        if (!tdialog_load(&e->dialogs, dlg_path, err, sizeof(err)))
            TLOG_WARN("диалоги не загрузились: %s", err);
    }
    tdialog_init(&e->dialog);

    // ---- Лавка торговца ------------------------------------------------------
    //  Товар простой и нужный: из этого делаются бинты и настойки.
    //  Пока прилавок один и стоит в зале, но тип NPC в карте уже умеет
    //  говорить, у кого какая лавка (свойство "shop").
    // Название берётся из карты (имя NPC), это только запасное значение:
    // если торговца в карте нет, прилавок всё равно должен работать.
    ttrade_init(&e->trade, "Лавка");
    ttrade_add_stock(&e->trade, "ткань", 6, 4);
    ttrade_add_stock(&e->trade, "спирт", 5, 10);
    ttrade_add_stock(&e->trade, "сосуд", 3, 8);
    ttrade_add_stock(&e->trade, "бинт",  4, 12);
    ttrade_add_stock(&e->trade, "хлеб",  3, 5);
    ttrade_add_stock(&e->trade, "настойка", 1, 40);
    ttrade_add_stock(&e->trade, "железо", 4, 6);
    ttrade_add_stock(&e->trade, "палка",  5, 2);

    // Привоз по средам: товар не бесконечный, но и не тупик.
    // Разобрал всё в среду — ждёшь следующую среду.
    ttrade_set_restock_day(&e->trade, 3);

    //  Зерно прилавка — от времени запуска: в игре ассортимент должен быть
    //  свой на партию, а в тестах остаётся фиксированное (см. ttrade_init).
    ttrade_seed(&e->trade, (uint32_t)time(NULL) ^ 0x5157u);
    e->weekday = 1;
    e->weekday_seen = 1;
    e->day_shift = 0.0f;
    e->day_fraction = 0.0f;

    // Пропы (оружие, статуи) — из assets/level1.props, чтобы не лезть в код.
    // Если файла нет или модели ещё не экспортированы, движок поставит заглушку.
    tasset_init(&e->assets, assets_dir);
    {
        char props_path[1200];
        snprintf(props_path, sizeof(props_path), "%s/level1.props", assets_dir);
        tprops_load(props_path, &e->assets);

        TLOG_INFO("пропов в сцене: %d", e->assets.prop_count);
    }

    // HUD
    t_step = tlog_mark("предметы, задания, диалоги, лавка, пропы", t_step);
    load_step("content", 0.88f);

    thud_init(&e->hud);

    // Конфиг задаёт НАЧАЛЬНОЕ состояние отладки, дальше им управляет F4.
    // Раньше в кадре стояло «thud_draw(..., e->cfg.show_stats ? stats : NULL)»,
    // и при show_stats = false в config.ini панель не включалась никогда:
    // F4 менял флаг, а данные ему всё равно не передавались.
    e->hud.show_stats = e->cfg.show_stats;

    load_step("font and hud", 0.96f);

    tlog_mark("итого", 0.0);

    thud_message(&e->hud, "F1 — управление");
    thud_log(&e->hud, "движок запущен");

    // Свободная камера
    e->freecam.position = (Vector3){ e->player.position.x, e->player.position.y + 2.2f, e->player.position.z };
    e->freecam.target = (Vector3){ e->freecam.position.x, e->freecam.position.y, e->freecam.position.z - 1.0f };
    e->freecam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    e->freecam.fovy = e->cfg.fov;
    e->freecam.projection = CAMERA_PERSPECTIVE;
    e->freelook = e->cfg.debug_camera_start;

    // Последний кадр экрана загрузки: полоска доходит до конца, подпись —
    // «ready». Дальше первый кадр мира рисуется уже в обычном цикле.
    load_step("ready", 1.0f);

    DisableCursor();
    return true;
}

// Остановка — обратный порядок загрузки: сначала звук и окна, потом мир,
// текстуры и само окно. CloseWindow() последним: после него raylib уже
// ничего не выгрузит.
void engine_shutdown(TEngine *e)
{
    EnableCursor();
    taudio_shutdown(&e->audio);
    tnpc_shutdown(&e->npcs);
    tcctv_shutdown(&e->cctv);
    tasset_shutdown(&e->assets);
    thud_shutdown(&e->hud);
    tworld_shutdown(&e->world);
    therb_shutdown();
    tsprite_shutdown(&e->sprites);
    ttex_shutdown(&e->textures);
    trend_shutdown(&e->render);
    CloseWindow();
}
