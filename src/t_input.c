// =============================================================================
//  t_input.c — ввод игрока: клавиши, мышь, свободная камера, снимок
// =============================================================================
//  Вынесено из main.c: handle_input вырос до ~390 строк и тянул за собой
//  интерфейсные помощники (звуки сумки, разговор с торговцем, снимок).
//  Игровой цикл (engine_frame) зовёт engine_handle_input() и
//  engine_update_freecam(), а не держит ввод у себя.
//
//  Правило: здесь только перевод ввода в действия. Мир, HUD и звук
//  вызываются через их модули; собственного состояния у файла нет.
// =============================================================================
#include "t_engine.h"
#include "t_log.h"
#include "t_hud.h"

// Курсор нужно отпускать/захватывать ровно один раз — когда меняется режим.
// Раньше это делалось каждый кадр, и в raylib каждый вызов DisableCursor()
// сбрасывал накопленное смещение мыши. Из-за этого пропадал обзор мышью:
// смещение обнулялось раньше, чем его успевали прочитать. Теперь запоминаем
// последнее состояние и трогаем курсор только при реальной смене.
void engine_update_cursor_mode(TEngine *e)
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
const char *npc_first_step(const TEngine *e, const char *dialog_id)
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

void engine_handle_input(TEngine *e)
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

            // ---- Мышь ----------------------------------------------------
            //  Курсор в разговоре уже свободен, но раньше ничего не делал:
            //  ответы выбирались только цифрами. Наведение подсвечивает
            //  строку, клик выбирает её. Геометрия та же, что у отрисовки
            //  (tdialog_hit -> tdialog_layout), иначе клик уходил бы мимо.
            {
                Vector2 mouse = GetMousePosition();
                int hover = tdialog_hit(&e->dialog, &e->quests,
                                        GetScreenWidth(), GetScreenHeight(), mouse);

                if (hover >= 0) e->dialog.selected = hover + 1;

                if (hover >= 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
                {
                    tdialog_choose(&e->dialog, hover + 1, &e->quests,
                                   &e->interact, msg, sizeof(msg));
                    if (msg[0])
                    {
                        thud_message(&e->hud, "%s", msg);
                        taudio_play(&e->audio, TSND_PICKUP, 0.9f);
                    }

                    if (e->dialog.want_trade) open_trade_for_talker(e);
                }
                else if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)
                         && e->dialog.open && e->dialog.bank
                         && e->dialog.page >= 0
                         && e->dialog.page < e->dialog.bank->page_count)
                {
                    // Крестик закрывает разговор так же, как окно сумки и
                    // магазина. Считаем геометрию только на отпускании:
                    // нажатие по строке уже обработано выше.
                    TDialogLayout L;
                    tdialog_layout(GetScreenWidth(), GetScreenHeight(),
                                   e->dialog.bank->pages[e->dialog.page].text,
                                   tdialog_visible_choices(&e->dialog, &e->quests),
                                   &L);

                    if (CheckCollisionPointRec(mouse, L.win.close))
                        tdialog_close(&e->dialog);
                }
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

void engine_update_freecam(TEngine *e, float dt)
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

