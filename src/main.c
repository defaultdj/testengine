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

#include "t_engine.h"


// Сыграть роль из карты звуков (t_sndmap.h), а если файлов нет — встроенный.
//
// Зачем обёртка: у каждой роли есть запасной синтезированный звук, и без
// неё в каждом месте пришлось бы писать «if (!taudio_play_role(...))
// taudio_play(a, tsnd_fallback(...))» — четырнадцать раз, с риском забыть.
//
// Возвращает true, если сыграл хоть что-то (роль или запасной).
bool play_role(TAudio *a, const char *role, float pitch, float volume)
{
    if (taudio_play_role(a, role, pitch, volume, TAUDIO_FOREIGN_PACK)) return true;

    int fb = tsnd_fallback(tsnd_index(role));
    if (fb < 0) return false;

    taudio_play(a, (TSoundId)fb, pitch);
    return true;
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

// --- Время суток -------------------------------------------------------------

// День недели по игровому времени: 1 = понедельник … 7 = воскресенье.
//  Вынесено в функцию, чтобы автотест проверял ЕЁ, а не свою копию этой
//  формулы: раньше тест считал день недели сам и никакого кода не касался.
//  Длина дня (ENGINE_DAY_LEN) объявлена в t_engine.h: её видит и ввод.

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

// Сколько людей в мире (не ролей — именно людей на карте).
static int npc_count(const TEngine *e)
{
    int n = 0;
    for (int i = 0; i < e->interact.object_count; i++)
        if (e->interact.objects[i].kind == THING_NPC) n++;
    return n;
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


void engine_frame(TEngine *e)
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

    engine_update_cursor_mode(e);
    engine_handle_input(e);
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
            engine_update_freecam(e, dt);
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
    thud_loading_step("ready", 1.0f);
    thud_loading_step("ready", 1.0f);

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


