// =============================================================================
//  t_dialog.c — разбор файла диалогов и выполнение ответов
// =============================================================================
//  Файл диалогов — обычный текст, который можно править в блокноте.
//  Правила простые:
//
//    # строчка с решёткой — комментарий, её никто не читает
//
//    говорящий травница Травница      -- «травница» в файле, «Травница» на экране
//
//    шаг начать                       -- начинается новая реплика
//    текст Ну что, принёс траву?
//    дальше проверить                 -- куда идти, если ответов нет
//    ответ 1 Вот, держи               -- варианты ответа игрока
//    действие сдать травница
//
//  Никаких кавычек и запятых ставить не надо: всё до конца строки — текст.
//  Если нужен текст с запятой — тоже можно, запятая ничего не ломает.
// =============================================================================
#include "t_dialog.h"
#include "t_hud.h"
#include "t_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

// -----------------------------------------------------------------------------
//  Мелкие помощники разбора
// -----------------------------------------------------------------------------
static char *skip_ws(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static void rtrim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r' || s[n-1] == ' ' || s[n-1] == '\t'))
        s[--n] = '\0';
}

// Прочитать одно слово из строки (до пробела). Возвращает указатель на
// остаток строки после слова.
static char *take_word(char *s, char *out, size_t outcap)
{
    s = skip_ws(s);
    size_t n = 0;
    while (*s && *s != ' ' && *s != '\t')
    {
        if (n + 1 < outcap) out[n++] = *s;
        s++;
    }
    out[n] = '\0';
    return skip_ws(s);
}

static TDialogActionKind action_from_word(const char *w)
{
    if (!strcmp(w, "начать"))   return TDLG_ACT_START;
    if (!strcmp(w, "сдать"))    return TDLG_ACT_TURN_IN;
    if (!strcmp(w, "переход"))  return TDLG_ACT_GOTO;
    if (!strcmp(w, "выход"))    return TDLG_ACT_EXIT;
    if (!strcmp(w, "торговать")) return TDLG_ACT_TRADE;
    return TDLG_ACT_NONE;
}

// -----------------------------------------------------------------------------
//  Чтение файла
// -----------------------------------------------------------------------------
void tdialog_init(TDialogState *st)
{
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->page = -1;
    st->selected = -1;
}

static const char *npc_display(const TDialogBank *bank, const char *id)
{
    if (!bank || !id) return "";
    for (int i = 0; i < bank->npc_count; i++)
        if (!strcmp(bank->npc_id[i], id)) return bank->npc_name[i];
    return id;
}

bool tdialog_load(TDialogBank *bank, const char *path, char *err, int errcap)
{
    if (err && errcap > 0) err[0] = '\0';
    if (!bank) return false;

    memset(bank, 0, sizeof(*bank));

    FILE *f = fopen(path, "rb");
    if (!f)
    {
        if (err) snprintf(err, errcap, "нет файла диалогов %s", path);
        return false;
    }

    char line[1024];
    int line_no = 0;

    TDialogPage *page = NULL;
    TDialogChoice *last_choice = NULL;

    // Чей разговор читаем сейчас. Все шаги после строки «говорящий X»
    // принадлежат X — так «шаг начать» у торговца не подменяет травницу.
    char cur_owner[TDLG_ID_MAX] = "";

    // Условие, которое применится к следующему «ответ» или «шаг»
    bool pending_cond = false;
    TDialogActionKind pending_kind = TDLG_ACT_NONE;
    char pending_arg[TDLG_ID_MAX] = "";
    int  pending_value = 0;

    while (fgets(line, sizeof(line), f))
    {
        line_no++;
        rtrim(line);

        char *s = skip_ws(line);
        if (*s == '\0' || *s == '#') continue;

        char word[64];
        char *rest = take_word(s, word, sizeof(word));

        // ---- говорящий ------------------------------------------------------
        if (!strcmp(word, "говорящий"))
        {
            char id[TDLG_ID_MAX];
            rest = take_word(rest, id, sizeof(id));

            snprintf(cur_owner, sizeof(cur_owner), "%s", id);

            if (bank->npc_count < TDLG_MAX_NPCS)
            {
                snprintf(bank->npc_id[bank->npc_count], TDLG_ID_MAX, "%s", id);
                snprintf(bank->npc_name[bank->npc_count], 48, "%s", rest);
                bank->npc_count++;
            }
            continue;
        }

        // ---- новое условие ---------------------------------------------------
        if (!strcmp(word, "нужно"))
        {
            char kind_w[32], arg[TDLG_ID_MAX] = "";
            rest = take_word(rest, kind_w, sizeof(kind_w));
            rest = take_word(rest, arg, sizeof(arg));

            pending_cond = true;
            pending_kind = action_from_word(kind_w);
            snprintf(pending_arg, sizeof(pending_arg), "%s", arg);
            pending_value = atoi(rest);
            continue;
        }

        // ---- новый шаг --------------------------------------------------------
        if (!strcmp(word, "шаг"))
        {
            char id[TDLG_ID_MAX];
            take_word(rest, id, sizeof(id));

            if (bank->page_count >= TDLG_MAX_PAGES)
            {
                if (err) snprintf(err, errcap, "слишком много шагов (строка %d)", line_no);
                fclose(f);
                return false;
            }

            page = &bank->pages[bank->page_count++];
            memset(page, 0, sizeof(*page));
            snprintf(page->owner,   sizeof(page->owner),   "%s", cur_owner);
            snprintf(page->page_id, sizeof(page->page_id), "%s", id);
            snprintf(page->speaker, sizeof(page->speaker), "%s", id);
            last_choice = NULL;

            if (pending_cond)
            {
                // Условие на шаг: если не выполнено, шаг всё равно читается,
                // но «до него» добраться можно только через такой же ответ.
                pending_cond = false;
            }
            continue;
        }

        if (!page)
        {
            TLOG_WARN("файл диалогов: строка %d до первого «шаг»", line_no);
            continue;
        }

        // ---- текст реплики ----------------------------------------------------
        if (!strcmp(word, "текст") || !strcmp(word, "реплика"))
        {
            snprintf(page->text, sizeof(page->text), "%s", rest);
            continue;
        }

        // ---- куда идти без выбора ---------------------------------------------
        if (!strcmp(word, "дальше"))
        {
            char id[TDLG_ID_MAX];
            take_word(rest, id, sizeof(id));
            snprintf(page->next, sizeof(page->next), "%s", id);
            continue;
        }

        // ---- вариант ответа ----------------------------------------------------
        if (!strcmp(word, "ответ"))
        {
            char num[8];
            rest = take_word(rest, num, sizeof(num));

            if (page->choice_count >= TDLG_MAX_CHOICES)
            {
                TLOG_WARN("строка %d: больше %d ответов не бывает", line_no, TDLG_MAX_CHOICES);
                continue;
            }

            TDialogChoice *ch = &page->choices[page->choice_count++];
            memset(ch, 0, sizeof(*ch));
            snprintf(ch->text, sizeof(ch->text), "%s", rest);

            if (pending_cond)
            {
                ch->has_cond = true;
                ch->cond_action = pending_kind;
                snprintf(ch->cond_arg, sizeof(ch->cond_arg), "%s", pending_arg);
                ch->cond_value = pending_value;
                pending_cond = false;
            }

            last_choice = ch;
            continue;
        }

        // ---- действие ответа ----------------------------------------------------
        if (!strcmp(word, "действие"))
        {
            char kind_w[32], arg[TDLG_ID_MAX] = "";
            rest = take_word(rest, kind_w, sizeof(kind_w));
            rest = take_word(rest, arg, sizeof(arg));

            TDialogActionKind kind = action_from_word(kind_w);
            if (kind == TDLG_ACT_NONE)
            {
                TLOG_WARN("строка %d: неизвестное действие «%s»", line_no, kind_w);
                continue;
            }

            TDialogActionKind *kinds;
            char (*args)[TDLG_ID_MAX];
            int *action_count;

            if (last_choice)
            {
                kinds = last_choice->actions;
                args  = last_choice->action_args;
                action_count = &last_choice->action_count;
            }
            else
            {
                // «действие» без ответа — то, что случится при нажатии E на реплике
                kinds = page->actions;
                args  = page->action_args;
                action_count = &page->action_count;
            }

            if (*action_count >= TDLG_MAX_ACTIONS)
            {
                TLOG_WARN("строка %d: больше %d действий на ответ не бывает",
                          line_no, TDLG_MAX_ACTIONS);
                continue;
            }

            kinds[*action_count] = kind;
            snprintf(args[*action_count], TDLG_ID_MAX, "%s", arg);
            (*action_count)++;
            continue;
        }

        TLOG_WARN("файл диалогов: строка %d непонятна: «%s»", line_no, word);
    }

    fclose(f);

    if (bank->page_count == 0)
    {
        if (err) snprintf(err, errcap, "в файле диалогов нет ни одного «шаг»");
        return false;
    }

    TLOG_INFO("диалоги: шагов %d, говорящих %d (%s)", bank->page_count, bank->npc_count, path);
    return true;
}

// -----------------------------------------------------------------------------
//  Условия показа ответов
// -----------------------------------------------------------------------------
static bool cond_ok(const TDialogChoice *ch, const TQuests *quests)
{
    if (!ch->has_cond) return true;
    if (!quests) return true;

    switch (ch->cond_action)
    {
        case TDLG_ACT_START:     // «нужно начать <id>»: задание уже взято?
        case TDLG_ACT_TURN_IN:
        {
            const TQuest *quest = tquests_find((TQuests *)quests, ch->cond_arg);
            if (!quest) return false;

            // «нужно сдать <id>» — ответ виден только когда вещей уже хватает.
            if (ch->cond_action == TDLG_ACT_TURN_IN)
                return quest->state == TQUEST_READY;

            // «нужно начать <id>» — ответ виден, пока задание не сдано.
            return quest->state == TQUEST_ACTIVE || quest->state == TQUEST_READY;
        }

        case TDLG_ACT_GOTO:      // «нужно переход <id>» — просто всегда
            return true;

        default:
            return true;
    }
}

// Найти шаг по id. owner — чей разговор ("" — искать у всех).
//
// Ищем СНАЧАЛА у своего говорящего. Раньше шаги были глобальными, и
// «начать» торговца находилось вместо «начать» травницы при разговоре с
// травницей — потому что торговец объявлен в файле ниже.
static const TDialogPage *find_page_owned(const TDialogBank *bank, const char *owner,
                                          const char *id)
{
    if (!bank || !id || !id[0]) return NULL;

    if (owner && owner[0])
    {
        for (int i = 0; i < bank->page_count; i++)
            if (!strcmp(bank->pages[i].page_id, id) && !strcmp(bank->pages[i].owner, owner))
                return &bank->pages[i];

        // Откат только на «бесхозные» шаги из старых файлов, где строки
        // «говорящий» ещё не было. Шаг ЧУЖОГО говорящего не подходит:
        // иначе торговец ответит репликой травницы.
        for (int i = 0; i < bank->page_count; i++)
            if (!strcmp(bank->pages[i].page_id, id) && !bank->pages[i].owner[0])
                return &bank->pages[i];

        return NULL;
    }

    for (int i = 0; i < bank->page_count; i++)
        if (!strcmp(bank->pages[i].page_id, id)) return &bank->pages[i];

    return NULL;
}

static const TDialogPage *find_page(const TDialogBank *bank, const char *id)
{
    return find_page_owned(bank, "", id);
}

// -----------------------------------------------------------------------------
//  Открыть / закрыть
// -----------------------------------------------------------------------------
bool tdialog_open(TDialogState *st, const TDialogBank *bank,
                  const char *npc_name, const char *first_page)
{
    if (!st || !bank) return false;

    const TDialogPage *page = find_page(bank, first_page);
    if (!page)
    {
        TLOG_WARN("в диалогах нет шага «%s»", first_page ? first_page : "");
        return false;
    }

    memset(st, 0, sizeof(*st));
    st->open = true;
    st->bank = bank;
    st->page = (int)(page - bank->pages);
    st->selected = -1;
    snprintf(st->npc_name, sizeof(st->npc_name), "%s", npc_name ? npc_name : "");

    TLOG_INFO("разговор: %s, шаг «%s»", st->npc_name, first_page);
    return true;
}

bool tdialog_open_for(TDialogState *st, const TDialogBank *bank,
                      const char *owner, const char *npc_name, const char *first_page)
{
    if (!st || !bank) return false;

    const TDialogPage *page = find_page_owned(bank, owner, first_page);

    if (!page)
    {
        TLOG_WARN("в диалогах нет шага «%s» у «%s»", first_page ? first_page : "",
                  owner ? owner : "");
        return false;
    }

    memset(st, 0, sizeof(*st));
    st->open = true;
    st->bank = bank;
    st->page = (int)(page - bank->pages);
    st->selected = -1;
    snprintf(st->owner, sizeof(st->owner), "%s", page->owner);
    snprintf(st->npc_name, sizeof(st->npc_name), "%s", npc_name ? npc_name : "");

    TLOG_INFO("разговор: %s, шаг «%s»", st->npc_name, first_page);
    return true;
}

const char *tdialog_greeting(const TDialogBank *bank, const char *owner,
                             const char *first_page, char *out, int out_cap)
{
    if (out && out_cap > 0) out[0] = '\0';
    if (!bank || !out || out_cap <= 0) return NULL;

    const TDialogPage *page = find_page_owned(bank, owner, first_page);
    if (!page || !page->text[0]) return NULL;

    //  Обрезаем по ГРАНИЦЕ буквы. Кириллица в UTF-8 — два байта, и
    //  «обрезать по длине» значит разрезать букву пополам: на экране это
    //  чужой символ, а не половина буквы. Правило общее — tstr_utf8_copy.
    tstr_utf8_copy(out, out_cap, page->text);

    return out;
}

void tdialog_close(TDialogState *st)
{
    if (!st) return;
    st->open = false;
    st->page = -1;
    st->selected = -1;
}

// -----------------------------------------------------------------------------
//  Выполнение действий
// -----------------------------------------------------------------------------
static void apply_action(TDialogState *st, const TDialogActionKind kind, const char *arg,
                         TQuests *quests, TInteract *bag, char *msg, int msgcap)
{
    switch (kind)
    {
        case TDLG_ACT_START:
            if (tquests_start(quests, arg))
            {
                const TQuest *q = tquests_find(quests, arg);
                if (msg && q) snprintf(msg, msgcap, "новое задание: %s", q->title);
            }
            break;

        case TDLG_ACT_TURN_IN:
            if (tquests_turn_in(quests, arg, bag))
            {
                const TQuest *q = tquests_find(quests, arg);
                if (msg && q && q->reward[0])
                    snprintf(msg, msgcap, "получено: %s ×%d", q->reward, q->reward_count);
                else if (msg) snprintf(msg, msgcap, "задание сдано");
            }
            else
            {
                if (msg) snprintf(msg, msgcap, "не хватает вещей");
            }
            break;

        case TDLG_ACT_GOTO:
        {
            const TDialogPage *page = find_page_owned(st->bank, st->owner, arg);
            if (page) st->page = (int)(page - st->bank->pages);
            else TLOG_WARN("нет шага «%s» для перехода", arg);
            st->selected = -1;
            break;
        }

        case TDLG_ACT_TRADE:
            // Диалог не знает про прилавок и не должен: его дело — реплики.
            // Ставим флаг, разговор закрываем, прилавок откроет вызывающий.
            st->want_trade = true;
            tdialog_close(st);
            break;

        case TDLG_ACT_EXIT:
            tdialog_close(st);
            break;

        default:
            break;
    }
}

bool tdialog_choose(TDialogState *st, int number,
                    TQuests *quests, TInteract *bag, char *msg, int msgcap)
{
    if (!st || !st->open) return false;
    if (msg && msgcap > 0) msg[0] = '\0';

    if (number == 0)
    {
        st->selected = -1;
        return true;
    }

    const TDialogPage *page = &st->bank->pages[st->page];
    if (number < 1 || number > page->choice_count) return true;

    const TDialogChoice *ch = &page->choices[number - 1];

    // Ответ с невыполненным условием не должен срабатывать. Но номера в
    // списке идут «подряд, без дырок» — поэтому подсчёт видимых ответов
    // живёт в tdialog_draw. Здесь проще: ищем номер среди видимых.
    int visible_index = 0;
    const TDialogChoice *pick = NULL;
    for (int i = 0; i < page->choice_count; i++)
    {
        if (!cond_ok(&page->choices[i], quests)) continue;
        visible_index++;
        if (visible_index == number) { pick = &page->choices[i]; break; }
    }

    T_UNUSED(ch);
    if (!pick) return true;

    st->selected = -1;

    for (int i = 0; i < pick->action_count; i++)
    {
        apply_action(st, pick->actions[i], pick->action_args[i], quests, bag, msg, msgcap);
        if (!st->open) break;
    }
    return st->open;
}

bool tdialog_advance(TDialogState *st, TQuests *quests, TInteract *bag,
                     char *msg, int msgcap)
{
    if (!st || !st->open) return false;
    if (msg && msgcap > 0) msg[0] = '\0';

    const TDialogPage *page = &st->bank->pages[st->page];

    // Есть видимые ответы — значит игрок должен выбрать, а не жать E.
    int visible = 0;
    for (int i = 0; i < page->choice_count; i++)
        if (cond_ok(&page->choices[i], quests)) visible++;

    if (visible > 0)
    {
        if (st->selected < 0) st->selected = 0;
        return true;
    }

    // Ответов нет. Сначала «действие» на самой реплике (сдать/начать),
    // потом «дальше» — куда перейти.
    for (int i = 0; i < page->action_count; i++)
    {
        apply_action(st, page->actions[i], page->action_args[i], quests, bag, msg, msgcap);
        if (!st->open) return false;

        // Если действие уже увело на другую реплику — дальше не идём.
        if (page->actions[i] == TDLG_ACT_GOTO) return true;
    }

    if (page->next[0])
    {
        apply_action(st, TDLG_ACT_GOTO, page->next, quests, bag, msg, msgcap);
        return st->open;
    }

    tdialog_close(st);
    return false;
}

int tdialog_visible_choices(const TDialogState *st, const TQuests *quests)
{
    if (!st || !st->open || !st->bank) return 0;
    if (st->page < 0 || st->page >= st->bank->page_count) return 0;

    const TDialogPage *page = &st->bank->pages[st->page];
    int n = 0;
    for (int i = 0; i < page->choice_count; i++)
        if (cond_ok(&page->choices[i], quests)) n++;
    return n;
}

const char *tdialog_npc_display(const TDialogBank *bank, const char *id)
{
    return npc_display(bank, id);
}

// -----------------------------------------------------------------------------
//  Экран разговора
// -----------------------------------------------------------------------------
//  Окно в том же стиле, что сумка, HUD и магазин: фаска, заголовок с именем
//  говорящего, утопленное поле под реплику. Высота считается по настоящему
//  переносу текста, а не по «сколько символов влезет»: русские буквы разной
//  ширины, и старый расчёт обрезал длинные реплики.
#define TDLG_PAD        18.0f
#define TDLG_TEXT_SIZE  20.0f
#define TDLG_TEXT_GAP    8.0f
#define TDLG_CHOICE_H   28.0f
#define TDLG_MAX_LINES   8

void tdialog_layout(int sw, int sh, const char *text, int visible_choices,
                    TDialogLayout *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));

    float win_w = (sw < 780) ? (float)sw - 40.0f : 780.0f;
    if (win_w < 320.0f) win_w = 320.0f;

    float inner_w = win_w - TDLG_PAD*2.0f;
    TUiTextFit fit = tui_measure_wrapped(text, TDLG_TEXT_SIZE, TDLG_TEXT_GAP, inner_w);

    int lines = fit.lines;
    if (lines < 1) lines = 1;
    if (lines > TDLG_MAX_LINES) lines = TDLG_MAX_LINES;

    float text_h = (float)lines*TDLG_TEXT_SIZE + (float)(lines - 1)*TDLG_TEXT_GAP;

    // Без ответов всё равно нужна строка «E — дальше».
    int rows = (visible_choices > 0) ? visible_choices : 1;
    if (rows > TDLG_MAX_CHOICES) rows = TDLG_MAX_CHOICES;

    // 26 — заголовок и нижняя фаска, 10+10 — отступы тела, 26 — подсказка,
    // 8 — нижнее поле.
    float win_h = 84.0f + text_h + (float)rows*TDLG_CHOICE_H;

    float x = ((float)sw - win_w)*0.5f;
    if (x < 8.0f) x = 8.0f;

    float y = (float)sh - win_h - 44.0f;
    if (y < 24.0f) y = 24.0f;

    out->win = tui_window_layout((Rectangle){ x, y, win_w, win_h }, true);

    out->text = (Rectangle){
        out->win.body.x + TDLG_PAD,
        out->win.body.y + 10.0f,
        out->win.body.width - TDLG_PAD*2.0f,
        text_h
    };

    out->choice_count = (visible_choices > 0) ? visible_choices : 0;

    float cy = out->text.y + out->text.height + 10.0f;
    for (int i = 0; i < out->choice_count && i < TDLG_MAX_CHOICES; i++)
    {
        out->choices[i] = (Rectangle){ out->text.x, cy,
                                       out->text.width, TDLG_CHOICE_H - 2.0f };
        cy += TDLG_CHOICE_H;
    }
}

int tdialog_choice_at(const TDialogLayout *L, Vector2 mouse)
{
    if (!L) return -1;

    for (int i = 0; i < L->choice_count && i < TDLG_MAX_CHOICES; i++)
        if (CheckCollisionPointRec(mouse, L->choices[i])) return i;

    return -1;
}

int tdialog_hit(const TDialogState *st, const TQuests *quests,
                int sw, int sh, Vector2 mouse)
{
    if (!st || !st->open || !st->bank) return -1;
    if (st->page < 0 || st->page >= st->bank->page_count) return -1;

    int visible = tdialog_visible_choices(st, quests);
    if (visible <= 0) return -1;

    TDialogLayout L;
    tdialog_layout(sw, sh, st->bank->pages[st->page].text, visible, &L);
    return tdialog_choice_at(&L, mouse);
}

void tdialog_draw(const TDialogState *st, const TQuests *quests, const TQuest *tracked)
{
    if (!st || !st->open || !st->bank) return;
    if (st->page < 0 || st->page >= st->bank->page_count) return;
    if (!thud_font_ready()) return;

    const TUiTheme *theme = tui_theme();
    const TDialogPage *page = &st->bank->pages[st->page];

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    const int visible = tdialog_visible_choices(st, quests);

    TDialogLayout L;
    tdialog_layout(sw, sh, page->text, visible, &L);

    // --- Кто говорит: имя в заголовке окна --------------------------------
    const char *who = st->npc_name[0] ? st->npc_name
                                      : tdialog_npc_display(st->bank, page->speaker);

    TUiWindow w = tui_window(L.win.frame, who, true);
    tui_close_hover(w);

    // --- Утопленное поле под реплику и ответы ------------------------------
    Rectangle field = { w.body.x + 6.0f, w.body.y + 6.0f,
                        w.body.width - 12.0f, w.body.height - 12.0f };
    tui_sunken(field);

    // --- Что говорит: перенос по словам ------------------------------------
    tui_text_wrapped(page->text, (Vector2){ L.text.x, L.text.y },
                     TDLG_TEXT_SIZE, TDLG_TEXT_GAP, L.text.width,
                     theme->text, TDLG_MAX_LINES);

    // --- Ответы ---------------------------------------------------------------
    if (visible == 0)
    {
        tui_text("E — дальше",
                 (Vector2){ L.text.x + 8.0f, L.text.y + L.text.height + 12.0f },
                 TDLG_TEXT_SIZE, (Color){ 160, 150, 128, 255 });
    }
    else
    {
        int number = 0;
        for (int i = 0; i < page->choice_count && number < visible; i++)
        {
            const TDialogChoice *ch = &page->choices[i];
            if (!cond_ok(ch, quests)) continue;

            number++;

            char line[300];
            snprintf(line, sizeof(line), "%d. %s", number, ch->text);

            Rectangle r = L.choices[number - 1];
            bool selected = (st->selected == number);

            if (selected)
            {
                DrawRectangleRec(r, theme->title);
                tui_text(line, (Vector2){ r.x + 8.0f, r.y + 3.0f },
                         TDLG_TEXT_SIZE, (Color){ 245, 224, 150, 255 });
            }
            else
            {
                tui_text(line, (Vector2){ r.x + 8.0f, r.y + 3.0f },
                         TDLG_TEXT_SIZE, theme->text);
            }
        }
    }

    // --- Подсказка по клавишам ------------------------------------------------
    const char *hint = (visible > 0) ? "1-4 — ответ, Esc — уйти" : "Esc — уйти";
    float hw = tui_text_width(hint, 16.0f);
    tui_text(hint,
             (Vector2){ w.body.x + w.body.width - hw - TDLG_PAD,
                        w.body.y + w.body.height - 24.0f },
             16.0f, (Color){ 150, 142, 122, 255 });

    // --- Текущее задание над окном --------------------------------------------
    if (tracked && w.frame.y >= 34.0f)
    {
        float tw = tui_text_width(tracked->title, 17.0f);
        Rectangle q = { w.frame.x + (w.frame.width - tw)*0.5f - 12.0f,
                        w.frame.y - 32.0f, tw + 24.0f, 24.0f };
        tui_raised(q);
        tui_text_center(tracked->title, q, 17.0f, theme->accent);
    }
}
