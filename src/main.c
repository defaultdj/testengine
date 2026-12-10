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
static bool play_role(TAudio *a, const char *role, float pitch, float volume)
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
// Длина игрового дня в секундах (8 минут). Одна константа на всю игру:
// раньше 480.0f было написано в двух местах, и день недели считался дважды
// разными строками.
#define ENGINE_DAY_LEN 480.0f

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

