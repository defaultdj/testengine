// =============================================================================
//  main.c — точка входа и игровой цикл
// =============================================================================
//  Порядок работы:
//    1. найти папку с данными (config.ini, assets/)
//    2. прочитать конфиг, открыть окно, загрузить шейдер/текстуры
//    3. собрать уровень: assets/levels/level1.map (TrenchBroom) или .txt
//    4. крутить цикл: ввод -> обновление -> отрисовка -> HUD
// =============================================================================
#include "t_common.h"
#include "t_config.h"
#include "t_log.h"
#include "t_math.h"
#include "t_render.h"
#include "t_textures.h"
#include "t_level.h"
#include "t_world.h"
#include "t_player.h"
#include "t_asset.h"
#include "t_hud.h"
#include "t_save.h"
#include "t_death.h"
#include "t_uistate.h"
#include "t_props.h"
#include "t_qmap.h"
#include "t_interact.h"
#include "t_herb.h"
#include "t_eye.h"
#include "t_demo.h"
#include "t_cctv.h"
#include "t_npc.h"
#include "t_dialog.h"
#include "t_inventory.h"
#include "t_char.h"
#include "t_health.h"
#include "t_trade.h"
#include "t_audio.h"
#include "t_sndmap.h"

#include <unistd.h>
#include <time.h>      // time() — зерно прилавка на партию

// Прототип, чтобы тесты могли объявить его сами, а компилятор не ругался
int tengine_main(void);

// --- Данные движка в одном месте --------------------------------------------
typedef struct TEngine {
    TConfig     cfg;
    TRenderState render;
    TTextureBank textures;
    TLevel      level;
    TWorld      world;
    TPlayer     player;
    TAssetSet   assets;
    TSpriteBank sprites;          // спрайты травы ("кресты")
    TNpcSet     npcs;             // модели людей: травница, торговец
    TCctv       cctv;             // квадрат с пикселями поверх лица
    TInteract   interact;
    TQuests     quests;
    TDialogBank dialogs;
    TDialogState dialog;
    TTrade      trade;
    TAudio      audio;
    THud        hud;

    bool        paused;
    bool        freelook;

    // Отладка глазами (то, что нужно художнику и тестировщику):
    //   eye_open  — панель «что сейчас видно» (F9 по умолчанию был занят
    //               загрузкой сейва, поэтому она на F10);
    //   time_scale — множитель игрового времени (1, 2, 4): ждать «растение
    //               выросло за 25 секунд» руками — потерянный день;
    //   shots_dir — куда сохранять снимки экрана, если папки нет — создаём.
    bool        eye_open;
    float       time_scale;
    char        shots_dir[1024];

    //   frame_no — сквозной номер кадра. Нужен только для имени снимка:
    //   он не повторяется, поэтому F12 никогда не затирает прошлый файл.
    int         frame_no;

    // Автопрогон (make demo): камера стоит там, куда её поставили, а не
    // там, куда её сдвинула мышь. В игре всегда false.
    bool        camera_hold;

    // Здоровье, раны и гной. Боя пока нет, поэтому урон берётся только
    // из предметов (мухомор, белладонна) — механику уже можно проверить.
    THealth     health;

    // Окно персонажа: карточка в стиле сумки. Отдельная структура, потому
    // что данные для неё собираются из трёх мест (здоровье, кирка, репутация).
    TChar       charwin;
    int         ignore_mouse_frames;   // сколько кадров не читать мышь (после захвата)
    Camera3D    freecam;
    bool        dead;             // смерть окончательная: ходить и открывать
                                  // сумку нельзя, остаётся только перезапуск
    float       play_time;
    int         weekday;          // день недели в игре: 1 = Пн … 7 = Вс
    int         weekday_seen;     // какой день уже обработали (привоз)
    int         grew_quiet;       // сколько дней подряд не звучал рост травы
                                  // (чтобы шорох не повторялся каждую минуту)
    float       day_shift;        // отладка: на сколько дней уже сдвинули время
    float       day_fraction;     // 0 — утро, 1 — конец дня (для освещения)
    bool        debug_clock;      // F6: показывать время суток

    char        root_dir[1024];     // где лежат config.ini и assets/
    char        level_path[1200];
    char        save_path[1200];

    // true — уровень построен из карты TrenchBroom (.map).
    // Тогда столкновения считаются по брашам, а не по сетке клеток.
    bool        from_qmap;

    // Люди как препятствия: сквозь человека не проходят. Радиус записи и
    // радиус касания. Второй меньше — иначе к NPC нельзя подойти близко
    // настолько, чтобы прицел попал в него и загорелась подсказка.
    float       npc_block_radius;
    float       npc_touch_radius;
} TEngine;

// Сыграть роль из карты звуков (t_sndmap.h), а если файлов нет — встроенный.
//
// Зачем обёртка: у каждой роли есть запасной синтезированный звук, и без
// неё в каждом месте пришлось бы писать «if (!taudio_play_role(...))
// taudio_play(a, tsnd_fallback(...))» — четырнадцать раз, с риском забыть.
//
// Возвращает true, если сыграл хоть что-то (роль или запасной).
static bool play_role(TAudio *a, const char *role, float pitch, float volume)
{
    if (taudio_play_role(a, role, pitch, volume, TAUDIO_FOREIGN_PACK)) return true;

    int fb = tsnd_fallback(tsnd_index(role));
    if (fb < 0) return false;

    taudio_play(a, (TSoundId)fb, pitch);
    return true;
}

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

// Радиус человека. 0.38 — это плечи с запасом: не задевать его плечом,
// но и не вставать в полуметре.
#define NPC_BLOCK_RADIUS 0.38f

// Обёртка для карт из TrenchBroom: столкновения по брашам, а не по сетке.
//
// Сюда же входят люди. Раньше они проверялись ПОСЛЕ шага, откатом
// позиции — и это давало рывки: шаг сделан, откатан, сделан, откатан.
// Теперь человек — такое же препятствие, как стена, и физика сама
// скользит вдоль него.

typedef struct { const TWorld *world; const TInteract *interact; } TCollideCtx;

static bool collide_world(const void *ctx, Vector3 pos, float radius)
{
    const TCollideCtx *c = (const TCollideCtx *)ctx;

    if (!tworld_point_free(c->world, pos, radius)) return false;

    for (int i = 0; i < c->interact->object_count; i++)
    {
        const TInterObject *o = &c->interact->objects[i];
        if (o->kind != THING_NPC) continue;

        // Человек — вертикальный цилиндр ростом 1.8: если игрок на балконе
        // над головой, он не должен упираться в невидимую трубу.
        if (pos.y > o->position.y + 1.9f) continue;
        if (pos.y + 1.8f < o->position.y) continue;

        float dx = pos.x - o->position.x;
        float dz = pos.z - o->position.z;
        float r  = radius + NPC_BLOCK_RADIUS;

        if (dx*dx + dz*dz < r*r) return false;
    }

    return true;
}

// --- Инициализация -----------------------------------------------------------

// Прогресс загрузки 0..1 и подпись шага.
//
//  Шаги идут не по «количеству», а по ЦЕНЕ на реальном диске: окно быстрое,
//  текстуры (PNG + мипмапы) дорогие, модели glTF — самые дорогие. Числа
//  выбраны по замерам на ноутбуке; на старом винчестере порядок тот же, но
//  всё растянуто.
//
//  ВАЖНО: экран загрузки сам ничего не ускоряет. Он отвечает на вопрос
//  «игра думает или повисла» и показывает, на каком шаге она стоит.
// День недели по игровому времени: 1 = понедельник … 7 = воскресенье.
//  Вынесено в функцию, чтобы автотест проверял ЕЁ, а не свою копию этой
//  формулы: раньше тест считал день недели сам и никакого кода не касался.
// Длина игрового дня в секундах (8 минут). Одна константа на всю игру:
// раньше 480.0f было написано в двух местах, и день недели считался дважды
// разными строками.
#define ENGINE_DAY_LEN 480.0f

// Объявление и определение в одном месте: main() ниже по файлу, тест
// линкуется с этим же кодом, а отдельный заголовок ради одной функции
// заводить не хочется.
int   engine_weekday_for(float play_time);
float engine_day_fraction(float play_time);

int engine_weekday_for(float play_time)
{
    if (play_time < 0.0f) play_time = 0.0f;

    return 1 + ((int)(play_time / ENGINE_DAY_LEN) % 7);
}

//  Насколько светло в этот момент дня (множитель к общей засветке).
//
//  Не «день/ночь» переключателем, а кривая: утро (0.0) — 0.92, разгар дня
//  (0.45) — 1.05 (чуть ярче, чем утром), вечер (0.85) — 0.55, к концу дня
//  (1.0) — 0.30. Ночь как отдельная фаза появится вместе с поверхностью;
//  сейчас важно, что за восьмиминутный день видно, как он кончается.
//
//  Держим функцию отдельной и без побочных эффектов: её проверяет тест,
//  а не «на глаз» по скриншоту (GPU у нас нет).
float engine_day_light(float frac);
float engine_day_light(float frac)
{
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;

    //  Две прямые: от утра к полудню свет набирается, от полудня к концу
    //  дня садится. Ломаная, а не синус: синус даёт «дрожание» у краёв,
    //  а нам нужен ровный вечер, который заканчивается темнотой.
    if (frac < 0.45f)
    {
        float u = frac/0.45f;
        return 0.92f + 0.13f*u;
    }

    float u = (frac - 0.45f)/0.55f;          // 0 — полдень, 1 — конец дня
    return 1.05f - 0.75f*u;
}

//  Сколько прошло ОТ НАЧАЛА текущего дня: 0 — утро, 1 — конец дня.
//
//  Нужно для смены суток: освещение плавно идёт от «дня» к «ночи», и по
//  нему видно, что день кончается. Раньше время суток существовало только
//  в отладочной строке — игра всегда выглядела одинаково.
float engine_day_fraction(float play_time)
{
    if (play_time < 0.0f) play_time = 0.0f;

    float f = fmodf(play_time, ENGINE_DAY_LEN)/ENGINE_DAY_LEN;

    if (f < 0.0f) f += 1.0f;

    return f;
}

// ---- Смерть игрока ---------------------------------------------------------
//  Вынесено из кадра отдельной функцией, чтобы автотест дёргал НАСТОЯЩИЙ
//  код смерти, а не его перепечатку в тесте: раньше тест сам закрывал
//  сумку и проверял, что она закрылась.
//
//  Внутри: флаг, закрытие окон (сумка рисовалась поверх «ТЫ УМЕР», а
//  прилавок и разговор оставляли живые обработчики), сброс прицела, звук
//  и пометка сохранения мёртвым.
static void engine_kill_player(TEngine *e)
{
    if (!e || e->dead) return;

    e->dead = true;

    // Закрываем всё, что было открыто (см. t_death.c — оттуда же это
    // проверяет автотест, а не своей копией строк).
    tdeath_close_windows(&e->interact.bag, &e->dialog, &e->trade, &e->interact);

    taudio_stop_named_loop(&e->audio);
    play_role(&e->audio, "snd_hurt", 0.7f, 1.0f);
    TLOG_INFO("игрок умер: здоровье %.1f", e->health.hp);

    // Помечаем сохранение мёртвым — иначе смерть обходилась бы
    // перезапуском: в файле лежал бы прижизненный снимок с dead = false,
    // и игра загрузила бы игрока живым на месте F5.
    //
    //  Сохранение НЕ стираем и позицию в нём не трогаем: если игрок
    //  захочет, он сможет разобрать файл руками. Новый сейв не создаём —
    //  если F5 ни разу не жали, помечать нечего.
    tsave_mark_dead(e->save_path);
}

static void load_step(const char *what, float progress)
{
    thud_loading_step(what, progress);
}

static bool engine_init(TEngine *e)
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

static void engine_shutdown(TEngine *e)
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

// --- Обработка ввода ---------------------------------------------------------

// Курсор нужно отпускать/захватывать ровно один раз — когда меняется режим.
// Раньше это делалось каждый кадр, и в raylib каждый вызов DisableCursor()
// сбрасывал накопленное смещение мыши. Из-за этого пропадал обзор мышью:
// смещение обнулялось раньше, чем его успевали прочитать. Теперь запоминаем
// последнее состояние и трогаем курсор только при реальной смене.
static void update_cursor_mode(TEngine *e)
{
    bool want_free = e->paused || e->dialog.open || e->interact.bag.open
                  || e->trade.open;   // курсор виден
    static bool have_state = false;
    static bool was_free = false;

    if (have_state && was_free == want_free) return;

    if (want_free) EnableCursor();
    else           DisableCursor();

    have_state = true;
    was_free = want_free;

    // При захвате курсора система может отдать большой «скачок» смещения.
    // Пропускаем один кадр обзора, иначе камера резко дёргается.
    e->ignore_mouse_frames = 2;
}

// Звуки интерфейса. Сумка их только «просит» (tinv_take_sound), а играет
// здесь: так модуль интерфейса не зависит от аудиосистемы.
static void play_bag_sounds(TEngine *e)
{
    int what = tinv_take_sound(&e->interact.bag);
    if (!what) return;

    float pitch = (float)e->interact.bag.sound_pitch_pct/100.0f;
    if (pitch < 0.5f) pitch = 0.5f;
    if (pitch > 2.0f) pitch = 2.0f;

    switch ((TInvSound)what)
    {
        case TINV_SND_OPEN:
            // Скрип крышки: тяжёлый стук + мягкий щелчок. Как открывают
            // старую сумку на ремне, а не «дзынь» из современной игры.
            play_role(&e->audio, "snd_bag_open", pitch*0.85f, 0.34f);
            play_role(&e->audio, "snd_ui_click", pitch*1.25f, 0.22f);
            break;

        case TINV_SND_CLOSE:
            play_role(&e->audio, "snd_bag_close", pitch*0.9f, 0.30f);
            break;

        case TINV_SND_PICK:
            play_role(&e->audio, "snd_pickup", pitch, 0.45f);
            break;

        case TINV_SND_DROP:
            // Падение вещи на пол: глухой стук. Высота зависит от количества.
            play_role(&e->audio, "snd_drop", pitch, 0.40f);
            break;

        case TINV_SND_TICK:
            play_role(&e->audio, "snd_ui_click", pitch, 0.14f);
            break;

        case TINV_SND_CLICK:
            play_role(&e->audio, "snd_ui_click", pitch, 0.30f);
            break;

        default: break;
    }
}

// Какой шаг разговора открыть: зависит от состояния задания этого NPC.
// Вынесено отдельно, потому что и E, и Q открывают один и тот же разговор,
// и раньше расчёт был скопирован — а копии всегда расходятся.
static const char *npc_first_step(const TEngine *e, const char *dialog_id)
{
    const TQuest *quest = tquests_find_const(&e->quests, dialog_id);

    if (quest)
    {
        if (quest->state == TQUEST_DONE)        return "сдал";
        else if (quest->state == TQUEST_READY)  return "собрал";
        else if (quest->state == TQUEST_ACTIVE) return "взял";
    }

    return "начать";
}

// Найти человека по id его разговора: «торговец» -> объект на карте.
// Нужно, когда разговор уже закрыт и прицел пуст.
static const TInterObject *npc_find_by_talk(const TEngine *e, const char *talk_id)
{
    if (!talk_id || !talk_id[0]) return NULL;

    for (int i = 0; i < e->interact.object_count; i++)
    {
        const TInterObject *o = &e->interact.objects[i];
        if (o->kind == THING_NPC && !strcmp(o->dialog, talk_id)) return o;
    }

    return NULL;
}

// Открыть прилавок того, с кем только что говорили.
//
// Две копии этого кода (ответ цифрой и досмотр по E) — уже повод для
// расхождения: в одной правку забудут, в другой нет. Поэтому одна функция.
static void open_trade_for_talker(TEngine *e)
{
    e->dialog.want_trade = false;

    const TInterObject *who = npc_find_by_talk(e, e->dialog.owner);

    snprintf(e->trade.title, sizeof(e->trade.title), "%s",
             (who && who->name[0]) ? who->name : "Торговец");
    ttrade_open(&e->trade);
}

// Сколько людей в мире (не ролей — именно людей на карте).
static int npc_count(const TEngine *e)
{
    int n = 0;
    for (int i = 0; i < e->interact.object_count; i++)
        if (e->interact.objects[i].kind == THING_NPC) n++;
    return n;
}

// Снимок экрана в shots/. Нужен художнику и тестировщику: «вот так это
// выглядит» без пересказа словами и без скриншотера поверх игры.
//
// Имя — по времени игры, чтобы два снимка подряд не затирали друг друга.
// TakeScreenshot вызовется в конце кадра (raylib пишет буфер после
// EndDrawing), поэтому кадр попадёт ровно тот, который мы видим сейчас.
static void debug_screenshot(TEngine *e)
{
    // Папки может не быть: DirectoryExists/MakeDirectory есть в raylib,
    // но в тестовой заглушке мы их не зовём — снимок там всё равно
    // некому смотреть.
    if (!DirectoryExists(e->shots_dir))
        MakeDirectory(e->shots_dir);

    // Имя — по номеру кадра, а не по игровому времени.
    // Раньше в имени было время в сотых долях секунды, и два снимка,
    // сделанных в одну и ту же сотую (пауза, ускорение x4, просто быстрое
    // нажатие), писались в ОДИН файл: второй молча затирал первый. Для
    // того, кто сравнивает «до/после», это потеря работы.
    char path[1300];
    snprintf(path, sizeof(path), "%s/shot_%03d_%06d.png",
             e->shots_dir, e->weekday, e->frame_no);

    TakeScreenshot(path);

    thud_message(&e->hud, "снимок: %s", path);
    thud_log(&e->hud, "снимок экрана: %s", path);
}

static void handle_input(TEngine *e)
{
    // Esc — пауза, НО только когда на экране нет окон: в разговоре, сумке и
    // у прилавка Esc значит «закрыть». Раньше он срабатывал дважды за кадр:
    // закрывал разговор и тут же ставил игру на паузу, и игрок после беседы
    // оказывался в «ПАУЗЕ», не понимая, откуда она взялась.
    //
    // Курсором здесь не управляем: это делает update_cursor_mode(), иначе
    // он отпускался бы дважды за кадр.
    const bool ui_open = e->dialog.open || e->interact.bag.open || e->trade.open;

    if (IsKeyPressed(KEY_ESCAPE) && !ui_open)
        e->paused = !e->paused;

    if (IsKeyPressed(KEY_F1)) e->hud.show_help = !e->hud.show_help;
    if (IsKeyPressed(KEY_F2))
    {
        e->freelook = !e->freelook;
        thud_message(&e->hud, e->freelook ? "свободная камера" : "от первого лица");
    }
    if (IsKeyPressed(KEY_F3)) e->paused = false;
    if (IsKeyPressed(KEY_F4)) e->hud.show_stats = !e->hud.show_stats;

    // ---- Отладка: время суток ---------------------------------------------
    //  F6 — перевести игру на следующий день (проверить, как растёт трава,
    //  как идёт свет, что делает торговец). F7 — назад на день, чтобы
    //  сравнить два состояния подряд.
    //
    //  Почему сдвиг, а не «записать в день»: день считается из play_time,
    //  и подмена одного числа оставила бы в игре ДВА источника времени.
    //  Сдвиг — это «перевести часы», и всё, что зависит от дня (трава,
    //  привоз, свет), переезжает вместе с ним, без отдельной правки.
    if (IsKeyPressed(KEY_F6))
    {
        e->day_shift += 1.0f;
        e->play_time = 0.0f;             // день начнётся с начала, а не с конца
        thud_message(&e->hud, "день %d", engine_weekday_for(e->play_time + e->day_shift*ENGINE_DAY_LEN));
    }
    else if (IsKeyPressed(KEY_F7))
    {
        e->day_shift -= 1.0f;
        e->play_time = 0.0f;
        thud_message(&e->hud, "день %d", engine_weekday_for(e->play_time + e->day_shift*ENGINE_DAY_LEN));
    }
    // ---- Отладка глазами ---------------------------------------------------
    //  F10 — панель «что видно», F12 — снимок экрана в shots/.
    //
    //  Оба обязаны работать ВСЕГДА, в том числе при открытой сумке, у
    //  прилавка и в разговоре: смотреть надо и на интерфейс. ГРАБЛИ:
    //  раньше они стояли в конце handle_input, после безусловных return
    //  модальных окон, и при открытой сумке не срабатывали никогда.
    if (IsKeyPressed(KEY_F10))
    {
        e->eye_open = !e->eye_open;

        if (!e->eye_open) teye_init();
    }

    if (IsKeyPressed(KEY_F12))
        debug_screenshot(e);

    // ---- Мёртвому — только смотреть ----------------------------------------
    //  После смерти не работает ничего, что меняет мир: ни сумка, ни
    //  разговор, ни прицел, ни сохранение. Раньше проверка !e->dead стояла
    //  только в движении, и мёртвый игрок открывал сумку поверх экрана
    //  «ТЫ УМЕР», лечился хлебом, торговал и перезаписывал сейв.
    if (e->dead)
    {
        // Прицел заморожен на том, на что смотрели в момент смерти —
        // убираем подсказку и сам объект, иначе E/Q работали бы по нему.
        e->interact.focused = -1;
        e->interact.prompt[0] = '\0';
        return;
    }

    // ---- Торговля -------------------------------------------------------------
    if (e->trade.open)
    {
        ttrade_input(&e->trade, &e->interact.bag);
        return;
    }

    // ---- Окно персонажа ------------------------------------------------------
    //  Карточка не мешает игре: её можно открыть и закрыть, камера при этом
    //  крутится как обычно. Это справочник, а не пауза.
    if (e->charwin.open)
    {
        tchar_input(&e->charwin, NULL);
        return;
    }

    if (IsKeyPressed(KEY_C) && !e->freelook && !e->paused && !e->interact.bag.open)
        tchar_toggle(&e->charwin);

    // ---- Сумка ---------------------------------------------------------------
    //  I (или Tab) открывает экран с сеткой. Пока сумка открыта, камера не
    //  крутится, а стрелки/WASD листают клетки.
    if (e->interact.bag.open)
    {
        if (!tinv_input(&e->interact.bag, &e->health))
            e->interact.bag.message[0] = '\0';

        play_bag_sounds(e);
        return;
    }

    if ((IsKeyPressed(KEY_I) || IsKeyPressed(KEY_TAB)) && !e->freelook && !e->paused)
    {
        tinv_open(&e->interact.bag);
        play_bag_sounds(e);      // звук открытия — сразу, не ждём кадра ввода
    }

    // ---- Разговор -----------------------------------------------------------
    //  Пока идёт беседа, игра «на паузе» для передвижения: цифры 1..4
    //  выбирают ответ, E/Enter — дальше, Esc — выйти.
    if (e->dialog.open)
    {
        char msg[192];

        // Мышью в разговоре не крутим — курсор не должен «улетать».
        if (IsKeyPressed(KEY_ESCAPE))
        {
            tdialog_close(&e->dialog);
        }
        else
        {
            for (int n = 1; n <= 4; n++)
            {
                if (IsKeyPressed(KEY_ZERO + n))
                {
                    tdialog_choose(&e->dialog, n, &e->quests, &e->interact,
                                   msg, sizeof(msg));
                    if (msg[0])
                    {
                        thud_message(&e->hud, "%s", msg);
                        taudio_play(&e->audio, TSND_PICKUP, 0.9f);
                    }

                    // Ответ мог попросить прилавок («действие торговать»):
                    // тогда разговор закрылся сам, а товар открываем здесь —
                    // диалог про торговлю ничего не знает.
                    if (e->dialog.want_trade) open_trade_for_talker(e);
                    break;
                }
            }

            if (IsKeyPressed(KEY_E) || IsKeyPressed(KEY_ENTER))
            {
                tdialog_advance(&e->dialog, &e->quests, &e->interact, msg, sizeof(msg));
                if (msg[0]) thud_message(&e->hud, "%s", msg);

                // Тот же прилавок, но если реплику досмотрели по E, а не
                // выбрали ответ цифрой. Без этого «покажи полки» по Enter
                // закрывал разговор и ничего не открывал.
                if (e->dialog.want_trade) open_trade_for_talker(e);
            }
        }
        return;   // остальные клавиши в разговоре не работают
    }

    // ---- E: разговор (и только через разговор — прилавок) -----------------
    //  Торговец больше НЕ открывает полки прямо по E. Сначала человек
    //  здоровается, потом сам предлагает товар: шаг «торговать» в его
    //  диалоге ставит флаг want_trade, и уже он открывает прилавок
    // ---- Удержание E ------------------------------------------------------
    //  E теперь не «нажатие», а «нажал и держишь»: действие набирается.
    //  Решение «сколько держать» — в t_interact (по типу объекта), здесь
    //  только две роли: сказать ему, держат ли клавишу, и выполнить
    //  действие ровно один раз, когда зарядка дошла до конца.
    //
    //  Почему флаг, а не прямой вызов из tinter_update: взаимодействие не
    //  должно знать про сумку, задания и сообщения — это дело main.c.
    {
        bool can_hold = !e->freelook && !e->paused && !e->dialog.open &&
                        !e->trade.open && !e->interact.bag.open && !e->dead;

        e->interact.hold_pressed = can_hold && IsKeyDown(KEY_E);

        // ---- Звук натяжения ---------------------------------------------
        //  Пока держишь E на траве, слышно, как она идёт из земли: три
        //  коротких «хруста», по одному на каждую треть набора. Это не
        //  украшение — звук говорит «идёт», не заставляя смотреть на
        //  полоску под рамкой.
        //
        //  Шаг привязан к НАБРАННОЙ зарядке, а не к секундам: у травы
        //  (0.55 с) и шкафа (1.10 с) треск идёт с одинаковой частотой
        //  «на треть», иначе на шкафу он был бы вдвое реже.
        if (e->interact.hold_index >= 0 && e->interact.hold > 0.0f)
        {
            int step = (int)(e->interact.hold*3.0f);      // 0,1,2
            if (step > 2) step = 2;

            if (step > e->interact.hold_creaks)
            {
                e->interact.hold_creaks = step;

                //  Тон ползёт вверх: чем ближе к срыву, тем выше и звонче.
                //  Так на слух понятно, что осталось немного, — без шкалы.
                float rise = 1.0f + 0.10f*(float)step;

                const TInterObject *ho = &e->interact.objects[e->interact.hold_index];

                if (ho->kind == THING_PLANT)
                {
                    play_role(&e->audio, "snd_pluck_pull", 1.6f*rise, 0.14f);
                }
                else
                {
                    //  Ящик/шкаф: глухой скрип дерева, а не «трава».
                    play_role(&e->audio, "snd_hold_wood", 0.72f*rise, 0.13f);
                }
            }
        }
        else
        {
            e->interact.hold_creaks = 0;
        }

        // Время набора зависит от того, на что смотрим. Считаем ДО
        // tinter_update (в main.c он выше), поэтому ставим прямо здесь:
        // на следующем кадре зарядка уже пойдёт с правильной скоростью.
        const TInterObject *aim0 = tinter_focused(&e->interact);

        if (aim0 && aim0->kind != THING_NPC)
            e->interact.hold_time = tinter_hold_time(aim0->kind, aim0->used);
        else
            e->interact.hold_time = 0.0f;
    }

    if (e->interact.hold_full && !e->freelook && !e->paused && !e->dead)
    {
        e->interact.hold_full = false;
        e->interact.hold = 0.0f;      // зарядка израсходована

        const TInterObject *aim = tinter_focused(&e->interact);

        if (aim && aim->kind != THING_NPC)
        {
            TThingKind kind = aim ? aim->kind : THING_KIND_COUNT;
            bool had_money = (e->interact.bag.money > 0);

            char msg[192];
            bool plucked_before = (e->interact.pluck_count > 0);

            if (tinter_use(&e->interact, msg, sizeof(msg)) && msg[0])
            {
                tinter_set_frame_message(&e->interact, msg);
                if (kind == THING_NOTE || kind == THING_DOOR)
                    thud_message(&e->hud, "%s", msg);

                if (kind == THING_CHEST && e->interact.bag.money > had_money)
                    taudio_play(&e->audio, TSND_COIN, 0.8f);

                //  Срыв травы: своё «чвяк» из пака, а если файла нет —
                //  встроенный «взял предмет». Имя с папкой («physics/…»),
                //  потому что пак кладёт звуки с путём внутри папки.
                //
                //  Проверяем именно РОСТ счётчика срывов, а не вид объекта:
                //  трава могла не сорваться («ещё не выросло»), и звук
                //  срыва на отказе звучал бы как успех.
                if (kind == THING_PLANT && e->interact.pluck_count > plucked_before)
                {
                    play_role(&e->audio, "snd_pluck", 1.15f, 0.55f);
                }

                //  Удар киркой. Проверяем РЕЗУЛЬТАТ удара, а не вид объекта:
                //  по выработанной жиле удара не было, и стук по ней звучал
                //  бы как успех — та же ловушка, что со срывом травы.
                //
                //  Высота зависит от исхода: целая жила — звонкий удар,
                //  сломавшаяся кирка — глухой обрыв (1.55). Это не «успех»,
                //  и звук обязан звучать соответствующе).
                if (kind == THING_ORE)
                {
                    int hit = e->interact.last_mine_hit;

                    if (hit == (int)TMINE_HIT_ORE)
                        play_role(&e->audio, "snd_mine", 1.0f, 0.60f);
                    else if (hit == (int)TMINE_HIT_VEIN_EMPTY)
                        play_role(&e->audio, "snd_mine", 0.86f, 0.75f);
                    else if (hit == (int)TMINE_HIT_PICK_BROKE)
                        play_role(&e->audio, "snd_mine", 1.55f, 0.70f);
                }
            }
            else if (msg[0])
            {
                tinter_set_frame_message(&e->interact, msg);
            }
        }
    }

    if (IsKeyPressed(KEY_E) && !e->freelook && !e->paused)
    {
        const TInterObject *aim = tinter_focused(&e->interact);

        if (aim && aim->kind == THING_NPC && aim->dialog[0])
        {
            const char *first = npc_first_step(e, aim->dialog);

            // Открываем разговор ИМЕННО этого человека: у торговца и
            // травницы шаги называются одинаково («начать»), и без
            // хозяина они подменяли друг друга.
            if (!tdialog_open_for(&e->dialog, &e->dialogs, aim->dialog,
                                  aim->name, first))
                thud_message(&e->hud, "%s молчит", aim->name);
        }
        else if (aim && tinter_hold_time(aim->kind, aim->used) <= 0.0f)
        {
            // Мгновенные действия (пустой сундук, записка, дверь, отказ)
            // остаются по нажатию: заставлять держать клавишу ради «пусто»
            // — издевательство. Долгие — только через удержание выше.
            //
            // Запоминаем, что было в прицеле: по виду объекта выбираем звук
            TThingKind kind = aim ? aim->kind : THING_KIND_COUNT;
            bool had_money = (e->interact.bag.money > 0);

            char msg[192];
            if (tinter_use(&e->interact, msg, sizeof(msg)) && msg[0])
            {
                // Раньше сообщение всплывало по центру экрана. Теперь оно
                // живёт под 2D-рамкой объекта: взял полынь — читаешь это
                // там же, где смотрел. По центру остались только системные
                // сообщения (сохранение, пауза).
                tinter_set_frame_message(&e->interact, msg);
                if (kind == THING_NOTE || kind == THING_DOOR)
                    thud_message(&e->hud, "%s", msg);

                if (kind == THING_CHEST)
                {
                    play_role(&e->audio, "snd_chest", 1.0f, 0.8f);
                }
                else if (kind == THING_PLANT)
                {
                    play_role(&e->audio, "snd_pickup", 1.15f, 0.7f);
                }
                else if (kind == THING_NOTE)
                {
                    play_role(&e->audio, "snd_ui_click", 1.0f, 0.7f);
                }
                else
                {
                    play_role(&e->audio, "snd_bag_close", 1.0f, 0.5f);
                }

                // Если прибавилось монет — звеним отдельно
                if (e->interact.bag.money > had_money)
                {
                    play_role(&e->audio, "snd_coin", 1.0f, 0.85f);
                }
            }
            else
            {
                play_role(&e->audio, "snd_deny", 1.0f, 0.5f);
            }
        }
    }

    if (IsKeyPressed(KEY_F5))
    {
        TSaveData d = { 0 };
        d.position = e->player.position;
        d.yaw = e->player.yaw;
        d.pitch = e->player.pitch;
        d.play_time_sec = (int)e->play_time;
        d.dead = false;
        snprintf(d.level_name, sizeof(d.level_name), "%s", e->level.name);

        if (tsave_write(e->save_path, &d))
        {
            thud_message(&e->hud, "сохранено в %s", e->save_path);
            thud_log(&e->hud, "сохранение: (%.1f, %.1f)", d.position.x, d.position.z);
        }
        else thud_message(&e->hud, "не удалось сохранить");
    }
    if (IsKeyPressed(KEY_F11)) ToggleFullscreen();

    // ---- Время: 1x, 2x, 4x ------------------------------------------------
    //  Нужно для проверки медленных вещей: трава отрастает 25 с, гной идёт
    //  минутами. Ускорение умножает dt, поэтому «через 25 секунд» наступает
    //  за 6 при x4. Цикл ускоряется только игровое время, а не отрисовка.
    if (IsKeyPressed(KEY_KP_ADD) || IsKeyPressed(KEY_EQUAL))
    {
        e->time_scale = (e->time_scale < 1.5f) ? 2.0f : ((e->time_scale < 3.0f) ? 4.0f : 1.0f);
        thud_message(&e->hud, "время x%.0f", e->time_scale);
    }
    if (IsKeyPressed(KEY_KP_SUBTRACT) || IsKeyPressed(KEY_MINUS))
    {
        e->time_scale = 1.0f;
        thud_message(&e->hud, "время x1");
    }
}

static void update_freecam(TEngine *e, float dt)
{
    // Первые кадры после захвата курсора смещение может быть мусорным —
    // тогда читаем его, но не применяем.
    Vector2 md = GetMouseDelta();
    if (e->ignore_mouse_frames > 0)
    {
        e->ignore_mouse_frames--;
        md.x = 0.0f;
        md.y = 0.0f;
    }

    float sens = e->cfg.mouse_sensitivity;

    // Изменяем target относительно position — так проще, чем хранить углы
    Vector3 dir = Vector3Subtract(e->freecam.target, e->freecam.position);
    Vector3 up = (Vector3){ 0, 1, 0 };

    Matrix yaw_m = MatrixRotate(up, -md.x*sens);
    Vector3 right_v = Vector3Normalize(Vector3CrossProduct(Vector3Normalize(dir), up));
    Matrix pitch_m = MatrixRotate(right_v, -md.y*sens);

    dir = Vector3Transform(Vector3Transform(dir, yaw_m), pitch_m);
    e->freecam.target = Vector3Add(e->freecam.position, dir);

    float speed = 8.0f*(IsKeyDown(KEY_LEFT_SHIFT) ? 3.0f : 1.0f);
    Vector3 move = { 0 };

    Vector3 forward = Vector3Normalize(dir);
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, up));

    if (IsKeyDown(KEY_W)) move = Vector3Add(move, forward);
    if (IsKeyDown(KEY_S)) move = Vector3Subtract(move, forward);
    if (IsKeyDown(KEY_D)) move = Vector3Add(move, right);
    if (IsKeyDown(KEY_A)) move = Vector3Subtract(move, right);
    if (IsKeyDown(KEY_SPACE)) move.y += 1.0f;
    if (IsKeyDown(KEY_LEFT_CONTROL)) move.y -= 1.0f;

    if (Vector3Length(move) > 0.001f)
    {
        move = Vector3Scale(Vector3Normalize(move), speed*dt);
        e->freecam.position = Vector3Add(e->freecam.position, move);
        e->freecam.target = Vector3Add(e->freecam.target, move);
    }

    // Не даём улететь далеко от уровня. Иначе камера оказывается за
    // пределами геометрии, туман съедает всё, и на экране остаётся лишь
    // сетка (DrawGrid) — выглядит как "мир пропал".
    BoundingBox b = e->world.bounds;
    const float margin = 6.0f;

    e->freecam.position.x = tm_clampf(e->freecam.position.x, b.min.x - margin, b.max.x + margin);
    e->freecam.position.z = tm_clampf(e->freecam.position.z, b.min.z - margin, b.max.z + margin);
    e->freecam.position.y = tm_clampf(e->freecam.position.y, b.min.y - 1.0f, b.max.y + margin);

    // Держим target рядом с position: направление взгляда уже учтено выше
    Vector3 d = Vector3Subtract(e->freecam.target, e->freecam.position);
    float len = Vector3Length(d);
    if (len > 0.001f && len > 10.0f)
    {
        d = Vector3Scale(d, 10.0f/len);
        e->freecam.target = Vector3Add(e->freecam.position, d);
    }
}

// -----------------------------------------------------------------------------
//  Данные для карточки персонажа
// -----------------------------------------------------------------------------
//  Единственное место, где три источника сходятся в одно: здоровье
//  (t_health), инструмент (t_interact::pick плюс то, что лежит в мешке) и
//  репутация. Карточка их только печатает.
//
//  Почему не «просто передать e»: у карточки не должно быть доступа к
//  движку. Иначе через месяц она начнёт читать что-нибудь ещё, и проверить
//  её без окна станет нельзя.
static void build_char_info(TEngine *e, TCharInfo *ci)
{
    if (!e || !ci) return;

    memset(ci, 0, sizeof(*ci));

    //  Фамилия и сословие — из словаря мира («Город-Ткань»): игрок Швец,
    //  каста неприкасаемых. Пока это константы, потом придут из пролога.
    snprintf(ci->name, sizeof(ci->name), "ШВЕЦ");
    snprintf(ci->rank, sizeof(ci->rank), "каста неприкасаемых");

    ci->health     = (int)(e->health.hp + 0.5f);
    ci->health_max = (int)(e->health.hp_max + 0.5f);
    ci->wounds     = e->health.wounds;

    //  Заражение пока считаем из гноя: грязь в ранах — это и есть то, что
    //  игрок видит как «загнивает». Позже появится отдельный счётчик.
    float dirt = thealth_dirt_total(&e->health);
    ci->infection = (e->health.wounds > 0)
                  ? dirt/(float)e->health.wounds : 0.0f;
    ci->pus = dirt;

    //  Инструмент: кирка одна на игрока (TPick), но показываем её только
    //  если она есть в мешке. Иначе карточка обещала бы инструмент,
    //  которого нет: прочность живёт в pick и переживает выброс вещи.
    int picks = tinter_count(&e->interact, "кирка");

    if (picks > 0)
    {
        snprintf(ci->tool, sizeof(ci->tool), "кирка");
        ci->tool_hp     = e->interact.pick.hp;
        ci->tool_hp_max = TMINE_PICK_HP;
    }

    ci->reputation = (int)(e->health.reputation + 0.5f);
    snprintf(ci->reputation_word, sizeof(ci->reputation_word), "%s",
             tinter_mood_word(e->health.reputation));

    //  Навыки: пока два честных счётчика — сколько ударов киркой и сколько
    //  раз сорвал траву. Уровень растёт по порогам, и это единственная
    //  «прокачка» в игре, которая действительно работает.
    {
        TCharSkill *sk = &ci->skills[ci->skill_count++];
        snprintf(sk->name, sizeof(sk->name), "ДОБЫЧА");
        sk->counter = e->interact.mine_count;
        sk->level = 1 + sk->counter/20;

        TCharSkill *sk2 = &ci->skills[ci->skill_count++];
        snprintf(sk2->name, sizeof(sk2->name), "ТРАВНИК");
        sk2->counter = e->interact.pluck_count;
        sk2->level = 1 + sk2->counter/10;
    }
}


static void engine_frame(TEngine *e)
{
    e->frame_no++;

    float dt = GetFrameTime();
    if (dt > 0.1f) dt = 0.1f;    // защита от "скачка" при перетаскивании окна

    // Игровое время можно ускорить (F10-панель живёт отдельно, а время —
    // клавишами +/-): трава отрастает за 25 с, гной идёт минутами, и ждать
    // это с блокнотом в руках — верный способ не проверить вообще ничего.
    if (!e->paused && !e->dialog.open && !e->interact.bag.open && !e->trade.open)
    {
        if (e->time_scale > 1.01f) dt *= e->time_scale;
    }

    update_cursor_mode(e);
    handle_input(e);
    thud_update(&e->hud, dt);

    // Жёлтые надписи у окна сумки живут своей жизнью: покачиваются и тают,
    // даже когда игрок ничего не нажимает. Без этого они висели бы вечно.
    tinv_toasts_update(&e->interact.bag, dt);

    // Сверяем сумку с заданиями: как только травы хватает, задание само
    // становится «готово к сдаче». Это дешёвая операция, можно каждый кадр.
    if (!e->paused) tquests_refresh(&e->quests, &e->interact);

    // Раны: гной растёт, здоровье утекает или восстанавливается.
    //  У мёртвого не обновляем: иначе раны «заживают» на трупе и счётчики
    //  в отладке продолжают жить своей жизнью.
    if (!e->paused && !e->dead) thealth_update(&e->health, dt);

    // ---- Смерть ----------------------------------------------------------
    //  Смерть окончательная: ни возрождения у убежища, ни отката к сейву
    //  автоматически. Сохранение пишется по F5 и читается ТОЛЬКО при
    //  запуске (отдельной клавиши загрузки нет), поэтому честный выход —
    //  перезапустить игру. Так каждое решение с бинтом весомо.
    if (!e->dead && e->health.hp <= 0.0f)
        engine_kill_player(e);

    // Репутация растёт за сданные задания. Считаем не «когда сдали», а
    // «сколько сдано всего» — так не важно, откуда пришло событие
    // (диалог, консоль, будущая торговля).
    {
        int done = 0;
        for (int i = 0; i < e->quests.count; i++)
            if (e->quests.list[i].state == TQUEST_DONE) done++;

        static int done_seen = 0;
        if (done > done_seen)
        {
            thealth_reputation(&e->health, 8.0f*(float)(done - done_seen));
            thud_message(&e->hud, "тебе доверяют чуть больше");
            done_seen = done;
        }
    }

    // Строка задания на экране
    {
        const TQuest *tracked = tquests_tracked(&e->quests);
        if (tracked)
        {
            int have = tquests_have(tracked, &e->interact);
            if (have > tracked->need) have = tracked->need;

            if (tracked->state == TQUEST_READY)
                snprintf(e->interact.quest_line, sizeof(e->interact.quest_line),
                         "%s — готово, вернись к травнице", tracked->title);
            else
                snprintf(e->interact.quest_line, sizeof(e->interact.quest_line),
                         "%s (%d/%d)", tracked->title, have, tracked->need);
        }
        else e->interact.quest_line[0] = '\0';
    }

    // Мёртвый не ходит и не оборачивается: раньше после смерти игрок
    // продолжал бегать по уровню под затемнением и мог открыть сумку —
    // экран «ТЫ УМЕР» был декорацией.
    if (!e->paused && !e->dialog.open && !e->interact.bag.open && !e->trade.open
        && !e->dead)
    {
        if (e->freelook)
        {
            update_freecam(e, dt);
        }
        else
        {
            if (e->camera_hold) { /* камеру держим: это автопрогон */ }
            else if (e->ignore_mouse_frames > 0) e->ignore_mouse_frames--;
            else
            {
                Vector2 md = GetMouseDelta();
                tplayer_look(&e->player, md.x, md.y, e->cfg.mouse_sensitivity, false);
            }
        }

        Vector2 move = { 0 };
        if (IsKeyDown(KEY_W)) move.y += 1.0f;
        if (IsKeyDown(KEY_S)) move.y -= 1.0f;
        if (IsKeyDown(KEY_D)) move.x += 1.0f;
        if (IsKeyDown(KEY_A)) move.x -= 1.0f;

        // Прицел: что под ним — решается каждый кадр (объекты могли
        // «вырасти» заново). В свободной камере взаимодействие выключено.
        Camera3D aim_cam = e->freelook ? e->freecam : tplayer_camera(&e->player, e->cfg.fov);
        if (e->freelook)
        {
            e->interact.focused = -1;
            e->interact.prompt[0] = '\0';
        }
        else
        {
            //  Кто перед нами и как он к нам относится. Репутацию знает
            //  t_health, а панель у рамки — t_interact; связывает их main.c,
            //  чтобы ни один из двух модулей не узнал о существовании
            //  другого. Строка нужна только для человека в прицеле.
            {
                const TInterObject *aim_npc = tinter_focused(&e->interact);

                if (aim_npc && aim_npc->kind == THING_NPC)
                {
                    tinter_set_npc_mood(&e->interact,
                                        tinter_mood_word(e->health.reputation));

                    //  Одна строка того, что человек скажет ПЕРВЫМ. Не
                    //  «что-то про траву», а настоящая первая фраза из
                    //  файла диалогов — та самая, которую он произнесёт,
                    //  если нажать E. Панель обещает, разговор выполняет.
                    //
                    //  Шаг выбирает npc_first_step (задание взято / собрано /
                    //  сдано), поэтому строка меняется по ходу дела — как
                    //  и должно быть у живого человека.
                    char greet[48];

                    if (tdialog_greeting(&e->dialogs, aim_npc->dialog,
                                         npc_first_step(e, aim_npc->dialog),
                                         greet, sizeof(greet)))
                        tinter_set_npc_line(&e->interact, greet);
                    else
                        tinter_set_npc_line(&e->interact, "");
                }
                else
                {
                    tinter_set_npc_mood(&e->interact, "");
                    tinter_set_npc_line(&e->interact, "");
                }
            }

            tinter_update(&e->interact, aim_cam, dt);
        }

        // Тихий «затвор камеры» в момент, когда прицел впервые цепляет
        // объект. В Deus Ex наведение всегда отзывалось звуком — без него
        // рамка появляется «молча» и её легко не заметить.
        if (!e->freelook && e->interact.focused >= 0 &&
            e->interact.frame_sound_lock == 0)
        {
            e->interact.frame_sound_lock = 1;

            // Щелчок + очень тихий второй слой: вместе похоже на затвор.
            play_role(&e->audio, "snd_ui_click", 1.45f, 0.32f);
            play_role(&e->audio, "snd_bag_close", 2.0f, 0.12f);
        }

        if (!e->freelook)
        {
            if (e->from_qmap)
            {
                TCollideCtx ctx = { &e->world, &e->interact };

                tplayer_update_with(&e->player, collide_world, &ctx, move,
                                    IsKeyDown(KEY_LEFT_SHIFT), dt);
            }
            else
                tplayer_update(&e->player, &e->level, move, IsKeyDown(KEY_LEFT_SHIFT), dt);
        }

        if (e->player.step_due)
        {
            // Шаги: выбор варианта — в taudio_step. Здесь раньше жил свой
            // счётчик «из трёх файлов», и он не видел ни четвёртый вариант,
            // ни свои файлы в custom/, — то есть перекрыть шаг было нельзя.
            taudio_step(&e->audio, e->player.bob_amount);
        }

        // Капля где-то в темноте — изредка, чтобы тишина была «живой»
        {
            static float drip_timer = 6.0f;
            drip_timer -= dt;
            if (drip_timer <= 0.0f)
            {
                play_role(&e->audio, "snd_drip", 0.35f, 0.07f);
                drip_timer = 14.0f + (float)(rand() % 18);
            }
        }

        // Сердце стучит, когда плохо: чем меньше здоровья, тем чаще.
        // Частота — по здоровью, а не по таймеру кадра.
        {
            float frac = thealth_fraction(&e->health);
            static float beat_timer = 1.0f;
            if (frac < 0.45f)
            {
                beat_timer -= dt;
                if (beat_timer <= 0.0f)
                {
                    float pitch = 1.15f - 0.45f * frac;   // 0.95 .. 1.1
                    play_role(&e->audio, "snd_heartbeat", pitch, 0.30f + 0.25f*(1.0f-frac));
                    beat_timer = 0.45f + 2.0f * frac;      // 0.45 .. 1.35 с
                }
            }
            else
            {
                beat_timer = 1.0f;
            }
        }

        // Мир постанывает в темноте — редко, «где-то там».
        {
            static float groan_timer = 70.0f;
            groan_timer -= dt;
            if (groan_timer <= 0.0f)
            {
                // Два разных стона, оба тихие и низкие: должно быть неясно,
                // слышал ты это или показалось.
                play_role(&e->audio, (rand() % 2) ? "snd_groan_a" : "snd_groan_b",
                          0.72f, 0.16f);
                groan_timer = 90.0f + (float)(rand() % 90);
            }
        }

        taudio_update(&e->audio);

        // ---- Дни недели ------------------------------------------------------
        // Один игровой день — 8 минут. Настоящая смена суток появится вместе
        // с поверхностью (там небо и солнце), а сейчас день нужен для привоза
        // у торговца и для будущих событий «по средам».
        {
            float t = e->play_time + e->day_shift*ENGINE_DAY_LEN;

            e->weekday      = engine_weekday_for(t);
            e->day_fraction = engine_day_fraction(t);

            if (e->weekday != e->weekday_seen)
            {
                e->weekday_seen = e->weekday;

                //  День привоза — привоз; любой другой день — «скупка»:
                //  полки понемногу беднеют сами. Раньше товар стоял
                //  нетронутым до среды, и прилавок был складом.
                if (ttrade_restock_if(&e->trade, e->weekday))
                {
                    thud_message(&e->hud, e->trade.emptied_total > 0
                                 ? "у торговца привоз (полки разобрали)"
                                 : "у торговца привоз");
                }
                else
                {
                    ttrade_decay_day(&e->trade, e->weekday);
                }
            }

            //  Грядкам нужен тот же день, что и торговцу: «выросло заново»
            //  решается сравнением дней, а не таймером на 25 секунд.
            //  Время внутри дня — для земли, которая остаётся после срыва.
            {
                float day_len = ENGINE_DAY_LEN;
                float in_day = fmodf(e->play_time + e->day_shift*day_len, day_len);
                if (in_day < 0.0f) in_day += day_len;

                //  Звук роста: трава выросла заново — значит, пока мы не
                //  смотрели, что-то изменилось. Тихий шорох в первый день
                //  после смены, и не чаще раза в день: иначе он превращается
                //  в будильник, который слышно с другого конца двора.
                int before_used = 0;
                for (int i = 0; i < e->interact.object_count; i++)
                {
                    const TInterObject *o = &e->interact.objects[i];
                    if (o->kind == THING_PLANT && o->used) before_used++;
                }

                tinter_set_day(&e->interact, e->weekday, in_day);

                int after_used = 0;
                for (int i = 0; i < e->interact.object_count; i++)
                {
                    const TInterObject *o = &e->interact.objects[i];
                    if (o->kind == THING_PLANT && o->used) after_used++;
                }

                if (after_used < before_used)
                {
                    //  Рост слышно, только если рядом с игроком — шорох из
                    //  другого зала был бы подсказкой из ниоткуда.
                    bool near = false;

                    for (int i = 0; i < e->interact.object_count; i++)
                    {
                        const TInterObject *o = &e->interact.objects[i];
                        if (o->kind != THING_PLANT || o->used) continue;

                        if (Vector3Distance(o->position, e->player.position) < 9.0f)
                        { near = true; break; }
                    }

                    if (near && e->grew_quiet <= 0)
                    {
                        play_role(&e->audio, "snd_grow", 0.55f, 0.16f);

                        e->grew_quiet = 1;      // не чаще раза в день
                    }
                }

                if (e->weekday != e->weekday_seen) e->grew_quiet = 0;
            }
        }

        tworld_update(&e->world, dt);
        tasset_update(&e->assets, dt);
        e->play_time += dt;
    }

    Camera3D cam = e->freelook ? e->freecam : tplayer_camera(&e->player, e->cfg.fov);

    // ---- Подъезд камеры к собеседнику ---------------------------------------
    //  Во время разговора камера не телепортируется и управление не отбирает:
    //  она ВКЛАДЫВАЕТСЯ к лицу собеседника и так же плавно возвращается.
    //
    //  Расстояние берётся от лица, а не от центра человека: важно лицо,
    //  а не силуэт. Камера встаёт на линии «собеседник -> игрок», поэтому
    //  не пролезает сквозь стену и остаётся на стороне игрока.
    {
        static float zoom = 0.0f;      // 0..1, плавно

        float want = 0.0f;

        if (e->dialog.open && !e->freelook && !e->dead)
        {
            const TInterObject *who = NULL;

            for (int i = 0; i < e->interact.object_count; i++)
                if (e->interact.objects[i].kind == THING_NPC &&
                    !strcmp(e->interact.objects[i].dialog, e->dialog.owner))
                { who = &e->interact.objects[i]; break; }

            if (who)
            {
                want = 1.0f;

                Vector3 face = who->position;
                face.y += 1.62f;                 // уровень глаз

                Vector3 away = { cam.position.x - face.x, 0.0f, cam.position.z - face.z };
                float len = sqrtf(away.x*away.x + away.z*away.z);

                if (len < 0.001f) { away.x = 0.0f; away.z = 1.0f; len = 1.0f; }
                away.x /= len;
                away.z /= len;

                Vector3 near_pos = { face.x + away.x*1.55f, face.y + 0.05f, face.z + away.z*1.55f };
                Vector3 near_tgt = { face.x, face.y - 0.08f, face.z };

                float k = zoom*zoom*(3.0f - 2.0f*zoom);      // плавный вход

                cam.position.x += (near_pos.x - cam.position.x)*k;
                cam.position.y += (near_pos.y - cam.position.y)*k;
                cam.position.z += (near_pos.z - cam.position.z)*k;

                Vector3 tgt = cam.target;
                cam.target.x += (near_tgt.x - tgt.x)*k;
                cam.target.y += (near_tgt.y - tgt.y)*k;
                cam.target.z += (near_tgt.z - tgt.z)*k;

                cam.fovy = e->cfg.fov*(1.0f - 0.18f*k);      // чуть «портретнее»
            }
        }

        // Входим чуть медленнее, чем выходим: резкий отъезд читается как рывок.
        float speed = (want > zoom) ? 3.0f : 2.2f;
        float step  = GetFrameTime()*speed;
        if (step > 1.0f) step = 1.0f;

        zoom += (want - zoom)*step;

        if (zoom < 0.001f) zoom = 0.0f;
    }

    // Свет: берём ближайшие факелы
    TRLight lights[TR_MAX_LIGHTS];
    int light_count = tworld_collect_lights(&e->world, cam, lights, TR_MAX_LIGHTS);

    // Тени уже посчитаны при сборке мира и лежат в цвете вершин (см. t_world.c).
    // В шейдер ничего передавать не надо — это и вернуло FPS.

    Color fog_color = {
        (unsigned char)e->cfg.fog_color[0],
        (unsigned char)e->cfg.fog_color[1],
        (unsigned char)e->cfg.fog_color[2],
        255
    };

    // ---- Смена суток ------------------------------------------------------
    //  Свет идёт по кривой дня: утро — обычный, середина дня — чуть ярче,
    //  к концу дня садится «вечер», к началу следующего — самая темень.
    //  Один множитель на всю сцену: игрок понимает, что день кончается,
    //  не читая часов.
    float day_light = engine_day_light(e->day_fraction);
    float ambient = e->cfg.ambient*day_light;

    //  Туман тоже темнеет вместе со светом — иначе «ночью» видно далеко
    //  и светло, и смена суток не читается совсем.
    {
        float k = 0.45f + 0.55f*day_light;

        fog_color.r = (unsigned char)(fog_color.r*k);
        fog_color.g = (unsigned char)(fog_color.g*k);
        fog_color.b = (unsigned char)(fog_color.b*k);
    }

    ClearBackground(fog_color);

    trend_begin_frame(&e->render, cam, fog_color,
                      e->cfg.fog_enabled ? e->cfg.fog_start : 100000.0f,
                      e->cfg.fog_enabled ? e->cfg.fog_end   : 100001.0f,
                      ambient, e->cfg.specular, e->cfg.gamma,
                      lights, light_count);

    // --- Отрисовка ------------------------------------------------------------
    BeginDrawing();

    // Новый номер кадра для поз людей: этот кадр может нарисовать человека
    // дважды (снимок для пятна и экран) — поза должна быть одна.
    tnpc_frame_next();

    // ---- Куда наводимся и чьё лицо закрывать --------------------------------
    //  Считаем ДО отрисовки: размер квадрата зависит от камеры этого кадра,
    //  а рисуем мы его уже поверх всего.
    Rectangle cctv_box = { 0 };
    int cctv_target = -1;
    const char *cctv_name = "";

    if (!e->freelook && !e->dead && !e->interact.bag.open && !e->trade.open)
    {
        const TInterObject *who = tinter_focused(&e->interact);

        if (who && who->kind == THING_NPC)
        {
            const TNpcModel *role = tnpc_role_model(&e->npcs, who->npc_role);

            if (role && role->loaded)
            {
                // Голова в мире: центр головы на модели, переведённый в мир.
                Vector3 head_local = role->head_center;
                Matrix mat = tnpc_model_matrix(role, who->position, who->yaw);

                Vector3 head_world = Vector3Transform(head_local, mat);
                float head_size = role->head_height*role->scale;

                cctv_box = tcctv_box_for(head_world, head_size, cam,
                                         GetScreenWidth(), GetScreenHeight());

                cctv_target = e->interact.focused;
                cctv_name = who->title;
            }
        }
    }

    tcctv_set_rect(&e->cctv, cctv_box, cctv_target, cctv_name, GetFrameTime());

    // Люди: ОДИН раз за кадр обновляем скелет и доворот головы, потом
    // рисуем их сколько нужно (снимок для пятна + экран). Раньше обновление
    // жило внутри отрисовки, поэтому второй проход видел другой угол,
    // сбрасывал кэш позы и считал скелет с вершинами заново.
    tinter_people_update(&e->interact, &e->npcs, e->player.position, GetFrameTime());

    // ---- Снимок кусочка вокруг головы --------------------------------------
    //  Рисуем В ТОТ ЖЕ кадр, но сначала в маленькую текстуру: там мир
    //  рисуется сам по себе, без UI. Снимать «уже нарисованное» нельзя —
    //  render-texture читает только то, что в него нарисовали.
    bool captured = tcctv_capture_begin(&e->cctv);

    // Мир рисуется ДВАЖДЫ, но только когда в кадре есть лицо, которое надо
    // закрыть:
    //   1) в 32x32-текстуру — из этого снимка собирается пятно;
    //   2) на экран — как обычно.
    //
    //  Кадры без цели не платят ничего. Кадр с целью платит 32x32 — это
    //  меньше, чем один спрайт травы.
    if (captured)
    {
        // Снимок — это НЕ уменьшенный кадр, а маленькое окошко: в 32x32
        // рисуется только область вокруг головы. Поэтому прямоугольник
        // окна передаётся шейдеру как uniform.
        Rectangle region = tcctv_region_for(&e->cctv, e->cctv.box);

        // Шейдер считает пиксели СНИЗУ, а GetWorldToScreen — СВЕРХУ.
        // Без этого переворота в снимок попадало то, что над головой, а не
        // сама голова: пятно закрывало пустой участок стены.
        region.y = (float)GetScreenHeight() - (region.y + region.height);

        trend_set_capture(&e->render, true,
                          region, (float)GetScreenWidth(), (float)GetScreenHeight());

        // Пустая текстура 32x32: без очистки в ней остаётся прошлый кадр, и
        // по краям пятна ползёт «призрак» предыдущего человека.
        ClearBackground(fog_color);

        BeginMode3D(cam);

        // ВАЖНО: рисуем ТО ЖЕ САМОЕ, что и на экране. Раньше здесь был
        // только мир, а люди — отдельным проходом (tinter_draw_people), и в
        // снимок попадала стена вместо лица. Отсюда и «пикселей не видно»:
        // пятно честно показывало камень.
        //
        //  Люди рисуются с тем же dt, что и на экране, поэтому поза у них
        //  та же: доворот головы посчитан чуть раньше (в tinter_update) и
        //  лежит в кэше позы.
        //  Траву в снимок НЕ рисуем: у неё свой шейдер, о снимке она не
        //  знает и легла бы в квадрат по обычной проекции — мусорными
        //  пятнами поверх лица. Для пятна важен человек, а не трава.
        tworld_draw(&e->world);
        tinter_draw(&e->interact, e->player.position);
        tinter_draw_people(&e->interact, &e->npcs, e->player.position, 0.0f, cam);
        tasset_draw(&e->assets);

        EndMode3D();

        trend_set_capture(&e->render, false, (Rectangle){ 0 }, 0.0f, 0.0f);

        tcctv_capture_end(&e->cctv);
    }

    BeginMode3D(cam);

    tworld_draw(&e->world);

    // Трава — свой проход: свой шейдер (альфа != тень), отключённая запись
    // глубины и discard прозрачных пикселей. Рисуем ПОСЛЕ мира, иначе трава
    // за стеной проступит сквозь неё.
    therb_draw(&e->interact, e->play_time);

    tinter_draw(&e->interact, e->player.position);

    // Люди. Отдельный проход: человек — это Model, ему нужен поворот лицом
    // к игроку. dt нужен для плавного доворота, а не мгновенного щелчка.
    tinter_draw_people(&e->interact, &e->npcs, e->player.position, GetFrameTime(), cam);

    tasset_draw(&e->assets);

    if (e->freelook) DrawGrid(40, 1.0f);

    // Факелы (билборды) — ВНУТРИ 3D-режима, иначе их координаты трактуются
    // как экранные пиксели и по кадру едут гигантские полосы.
    tworld_draw_torches(&e->world, cam, &e->textures);

    EndMode3D();

    // ---- Квадрат с пикселями поверх лица -----------------------------------
    //  Рисуется ПОВЕРХ мира и ПОД интерфейсом: рамка, подпись и меню должны
    //  быть видны, а лицо — закрыто. Пока идёт разговор, пятно не нужно:
    //  игрок и так знает, с кем говорит, и лицо в кадре крупным планом.
    if (!e->dialog.open)
        tcctv_draw(&e->cctv);

    if (e->dead)
    {
        // Медленно темнеет и остаётся. Никаких «нажмите чтобы продолжить»:
        // выход — закрыть окно и запустить заново (сохранение читается при
        // старте, если оно есть).
        static float fade = 0.0f;
        fade += GetFrameTime()*0.45f;
        if (fade > 1.0f) fade = 1.0f;

        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                      (Color){ 6, 4, 5, (unsigned char)(235*fade) });

        if (fade > 0.55f)
        {
            float a = (fade - 0.55f)/0.45f;

            const char *big = "ТЫ УМЕР";
            Vector2 m = MeasureTextEx(thud_font(), big, 46.0f, 2.0f);
            thud_draw_text(big, (Vector2){ (GetScreenWidth() - m.x)*0.5f, GetScreenHeight()*0.38f },
                           46.0f, Fade((Color){ 168, 52, 44, 255 }, a));

            const char *small = "смерть окончательная — запусти игру заново, Esc — пауза";
            Vector2 m2 = MeasureTextEx(thud_font(), small, 18.0f, 1.0f);
            thud_draw_text(small, (Vector2){ (GetScreenWidth() - m2.x)*0.5f, GetScreenHeight()*0.38f + 62.0f },
                           18.0f, Fade((Color){ 200, 188, 156, 255 }, a));
        }
    }

    // Прицел и подсказка "[E] открыть сундук". Рисуем только от первого
    // лица: в свободной камере взаимодействия нет.
    if (!e->freelook && !e->dialog.open && !e->dead)
    {
        tinter_draw_hud(&e->interact);
        // 2D-рамка вокруг того, на что смотрим, и подпись под ней.
        // Только от первого лица: в свободной камере взаимодействия нет.
        if (!e->interact.bag.open && !e->trade.open && !e->paused)
            tinter_draw_focus_frame(&e->interact, cam);

        // Летящие в сумку предметы и слайдеры «трава +1».
        tinter_draw_pickup_fx(&e->interact, cam);

        // Комья земли из-под сорванной травы — после мира, экранными
        // прямоугольниками: на 2-3 пикселях 3D-меш стоил бы дороже, чем даёт.
        therb_draw_pluck_dust(&e->interact, cam);

        // Земля на месте вырванных кустов: еле-еле и гаснет за пару минут.
        therb_draw_pluck_scars(&e->interact, cam);
        tinter_draw_sliders(&e->interact);
    }

    // Разговор перекрывает всё: пока он открыт, обычная подсказка не нужна.
    if (e->dialog.open)
        tdialog_draw(&e->dialog, &e->quests, tquests_tracked(&e->quests));

    if (e->trade.open)
        ttrade_draw(&e->trade, &e->interact.bag);

    // Сумка рисуется последней: она затемняет игру и лежит поверх всего.
    if (e->interact.bag.open)
        tinv_draw(&e->interact.bag);

    //  Карточка персонажа — тоже поверх: она открывается ПОВЕРХ сумки и
    //  нарочно не гасит её, чтобы можно было смотреть в оба окна сразу
    //  (так игрок и сравнивает: «кирка сломана — что в мешке»).
    if (e->charwin.open)
    {
        TCharInfo ci;
        build_char_info(e, &ci);
        tchar_draw(&e->charwin, &ci);
    }

    // Полоска здоровья: показывается как событие — при уроне, лечении,
    // начале гноя или заживления, потом тает.
    thealth_draw_bar(&e->health);

    //  Числового счётчика здоровья в правом нижнем углу больше НЕТ.
    //
    //  Он дублировал полоску здоровья (thealth_draw_bar выше): там же и HP,
    //  и репутация, и раны — а крупное «34/100» поверх мира только мешало
    //  смотреть. Вырезано по просьбе игрока; полоска осталась и показывает
    //  то же самое, но без цифры на весь экран.

    // --- HUD ------------------------------------------------------------------
    static char stats[1024];
    int cx, cy;
    tlevel_world_to_cell(e->player.position, &cx, &cy);

    snprintf(stats, sizeof(stats),
             "%d FPS   %.1f ms %s\n"
             "клетка %d,%d   позиция %.2f, %.2f\n"
             "yaw %.0f°  pitch %.0f°\n"
             "меши мира: %d   факелов: %d   света: %d   людей: %d/%d\n"
             "здоровье %.0f / %.0f  ран %d  гной %.2f  репутация %.0f\n"
             "время %.0f с   день %d %.0f%%  (свет %.2f)",
             GetFPS(), GetFrameTime()*1000.0f,
             e->freelook ? "  [СВОБОДНАЯ КАМЕРА — F2 чтобы вернуться]" : "",
             cx, cy, e->player.position.x, e->player.position.z,
             e->player.yaw*RAD2DEG, e->player.pitch*RAD2DEG,
             e->world.mesh_count, e->world.torch_count, light_count,
             tnpc_loaded_count(&e->npcs), npc_count(e),
             e->health.hp, e->health.hp_max, e->health.wounds,
             thealth_dirt_total(&e->health), e->health.reputation,
             e->play_time,
             e->weekday, (double)(e->day_fraction*100.0f),
             (double)engine_day_light(e->day_fraction));

    thud_draw(&e->hud, stats, e->paused);

    // ---- Панель «что видно» (F10) ------------------------------------------
    //  Снимок делается здесь же: к этому моменту прицел, пятно и рамка уже
    //  посчитаны для этого кадра, а рисовать панель можно сразу.
    if (e->eye_open)
    {
        static TEyeFrame eye;

        teye_capture(&eye, &e->interact, &e->cctv, &e->npcs, cam, light_count);
        teye_draw(&eye);
    }

    // Масштаб времени — маленькая плашка, чтобы не забыть, что он включён
    // и «почему всё так быстро».
    if (e->time_scale > 1.01f)
    {
        char scale_txt[32];
        snprintf(scale_txt, sizeof(scale_txt), "время x%.0f", e->time_scale);

        thud_draw_text(scale_txt, (Vector2){ 12.0f, (float)GetScreenHeight() - 26.0f },
                       16.0f, (Color){ 226, 200, 140, 220 });
    }

    EndDrawing();
}

// Тело программы. Отдельная функция (а не main) нужна, чтобы автотесты
// могли запустить весь движок в одном процессе с заглушкой raylib.
int tengine_main(void)
{
    // Логи кладём в корень репозитория (там же, где config.ini и assets/)
    char log_path[600];
    if (DirectoryExists("assets/levels")) snprintf(log_path, sizeof(log_path), "logs/engine.log");
    else snprintf(log_path, sizeof(log_path), "../logs/engine.log");
    tlog_open_file(log_path);
    tlog_set_level(TLOG_INFO);

    TEngine e;
    if (!engine_init(&e))
    {
        TLOG_ERROR("движок не смог запуститься");
        engine_shutdown(&e);
        tlog_close();
        return 1;
    }

    // Фон. Раньше здесь заводился «робогул» на всю игру — он раздражал
    // уже через минуту. Теперь фона нет вообще: тишина плюс редкие шаги,
    // капли и стоны звучат куда страшнее, а уши не устают.
    // Файл ambient/hum_room остаётся на месте — вернуть гул можно одной
    // строкой, если понадобится озвучить конкретную комнату.

    // Попытка сделать ожидание короче САМА ПО СЕБЕ, а не только понятнее.
    //
    //  Окно уже на экране, но первый кадр мира ещё не нарисован. Если
    //  здесь сразу запустить цикл, старый винчестер будет искать на диске
    //  то, что понадобится первому кадру, прямо посреди отрисовки — и
    //  игрок увидит рывок. Поэтому один-два «пустых» кадра заранее
    //  вытягивают на диск шрифт, атлас и текстуры, а на экране в это время
    //  висит полоска загрузки с последним шагом.
    load_step("ready", 1.0f);
    load_step("ready", 1.0f);

    while (!WindowShouldClose())
    {
        engine_frame(&e);
    }

    engine_shutdown(&e);
    TLOG_INFO("выход, время в игре %.1f с", e.play_time);
    tlog_close();
    return 0;
}

// Настоящая точка входа. Тесты линкуются с -DTENGINE_NO_MAIN и вызывают
// tengine_main() напрямую.
#ifndef TENGINE_NO_MAIN
int main(void)
{
    return tengine_main();
}
#endif

// =============================================================================
//  Мостик для автопрогона (make demo) — см. src/t_demo.h
// =============================================================================
//  Собирается ТОЛЬКО в demo-сборке: в игре и в тестах этих функций нет.
//  Здесь же, в main.c, потому что только он знает TEngine и порядок кадра.
#if defined(TENGINE_DEMO)

struct TDemo {
    TEngine e;
};

TDemo *tdemo_create(void)
{
    TDemo *d = (TDemo *)calloc(1, sizeof(TDemo));
    if (!d) return NULL;

    char log_path[600];
    if (DirectoryExists("assets/levels")) snprintf(log_path, sizeof(log_path), "logs/demo.log");
    else snprintf(log_path, sizeof(log_path), "../logs/demo.log");

    tlog_open_file(log_path);
    tlog_set_level(TLOG_INFO);

    if (!engine_init(&d->e))
    {
        TLOG_ERROR("demo: движок не смог запуститься");
        tlog_close();
        free(d);
        return NULL;
    }

    return d;
}

void tdemo_destroy(TDemo *d)
{
    if (!d) return;

    engine_shutdown(&d->e);
    tlog_close();
    free(d);
}

void tdemo_place(TDemo *d, Vector3 feet, float yaw, float pitch)
{
    if (!d) return;

    d->e.player.position = feet;
    d->e.player.yaw   = yaw;
    d->e.player.pitch = pitch;

    // Мышь не участвует: камера уже стоит там, где надо. Флаг, а не
    // «съесть миллион кадров», иначе счётчик переполнится на длинном
    // прогоне.
    d->e.camera_hold = true;
    d->e.ignore_mouse_frames = 0;
}

void tdemo_frame(TDemo *d)
{
    if (d) engine_frame(&d->e);
}

void tdemo_press_e(TDemo *d)
{
    if (!d) return;

    char msg[256] = { 0 };
    bool ok = false, deny = false;

    tinter_press(&d->e.interact);
    tinter_use_ex(&d->e.interact, msg, sizeof(msg), &ok, &deny);

    if (msg[0]) thud_message(&d->e.hud, "%s", msg);
}

const TInterObject *tdemo_find(TDemo *d, const char *what)
{
    if (!d || !what || !what[0]) return NULL;

    for (int i = 0; i < d->e.interact.object_count; i++)
    {
        const TInterObject *o = &d->e.interact.objects[i];

        if (tstr_ieq(o->title, what) || tstr_ieq(o->name, what)) return o;
        if (tstr_ieq(tinter_kind_name(o->kind), what)) return o;
    }

    return NULL;
}

bool tdemo_aim_at(TDemo *d, const char *what, float dist)
{
    if (!d) return false;

    const TInterObject *o = tdemo_find(d, what);
    if (!o) return false;

    // Встаём на Z-: так камера смотрит на объект в сторону +Z (yaw = 180°),
    // и в кадр попадают стены за объектом, а не пустая половина зала.
    Vector3 feet = o->position;
    feet.z -= dist;
    feet.y = 0.0f;

    float yaw = 180.0f*DEG2RAD;

    // Наклон: смотрим в центр габарита, иначе низкие объекты (грядка,
    // сундук) остаются под нижним краем экрана.
    float eye = 1.62f;
    float target_y = o->position.y + o->size.y*0.5f;
    float pitch = atan2f(target_y - eye, dist);

    tdemo_place(d, feet, yaw, pitch);
    return true;
}

const TInterObject *tdemo_focused(TDemo *d)
{
    return d ? tinter_focused(&d->e.interact) : NULL;
}

bool tdemo_cctv_visible(TDemo *d)
{
    if (!d) return false;
    const TCctv *c = &d->e.cctv;
    return c->ready && c->appear >= 0.01f && c->box.width >= 1.0f;
}

bool tdemo_frame_visible(TDemo *d)
{
    return d && d->e.interact.frame_index >= 0 && d->e.interact.frame_spring > 0.01f;
}

float tdemo_frame_spring(TDemo *d)
{
    return d ? d->e.interact.frame_spring : 0.0f;
}

int tdemo_npc_loaded(TDemo *d)
{
    return d ? tnpc_loaded_count(&d->e.npcs) : 0;
}

int tdemo_object_count(TDemo *d)
{
    return d ? d->e.interact.object_count : 0;
}

void tdemo_screenshot(TDemo *d, const char *path)
{
    T_UNUSED(d);
    if (path && path[0]) TakeScreenshot(path);
}

// Отличаем настоящую сборку от прогона с заглушкой. Признак TENGINE_STUB_GL
// объявляет уже сам tests/stubs/raylib.h — второй макрос заводить незачем.
bool tdemo_can_screenshot(void)
{
#if defined(TENGINE_STUB_GL)
    return false;
#else
    return true;
#endif
}

#endif // TENGINE_DEMO
