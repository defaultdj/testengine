// =============================================================================
//  t_trade.c — прилавок: покупка и продажа
// =============================================================================
#include "t_trade.h"
#include "t_hud.h"
#include "t_log.h"

void ttrade_init(TTrade *t, const char *title)
{
    if (!t) return;
    memset(t, 0, sizeof(*t));
    snprintf(t->title, sizeof(t->title), "%s", title ? title : "Торговец");
    t->hover_stock = -1;
    t->hover_sell = -1;
    t->last_day = 0;

    //  Фиксированное зерно: привоз должен быть ПОВТОРЯЕМЫМ, иначе тест на
    //  «к концу недели стало меньше» проверяет удачу, а не код. В игре
    //  зерно всё равно своё на каждую партию — см. ttrade_seed в main.c.
    tm_rng_seed(&t->rng, 0x5157u);
}

void ttrade_seed(TTrade *t, uint32_t seed)
{
    if (!t) return;
    tm_rng_seed(&t->rng, seed);
}

static int stock_find(const TTrade *t, const char *name)
{
    if (!t || !name || !name[0]) return -1;

    for (int i = 0; i < t->stock_count; i++)
        if (!strcmp(t->stock[i].name, name)) return i;

    return -1;
}

bool ttrade_add_stock(TTrade *t, const char *name, int count, int price)
{
    if (!t || !name || !name[0]) return false;

    //  Товар — это инвентарь торговца, а не список строк. Поэтому одинаковые
    //  предметы складываются в одну стопку: иначе после нескольких продаж
    //  «бинт» занимал бы три полки и вытеснял остальной товар.
    int idx = stock_find(t, name);
    if (idx >= 0)
    {
        t->stock[idx].count += (count > 0) ? count : 0;
        if (price > 0) t->stock[idx].price = price;
        return true;
    }

    if (t->stock_count >= TTRADE_STOCK) return false;

    TShopItem *item = &t->stock[t->stock_count];
    memset(item, 0, sizeof(*item));
    snprintf(item->name, sizeof(item->name), "%s", name);
    item->count = (count > 0) ? count : 0;
    item->price = (price > 0) ? price : tinv_buy_price(name);

    // Запоминаем, сколько было изначально: столько же привозят заново.
    t->restock_cap[t->stock_count] = item->count;
    t->restock_total[t->stock_count] = 0;   // привозов ещё не было

    t->stock_count++;
    return true;
}

const TShopItem *ttrade_stock_at(const TTrade *t, int index)
{
    if (!t || index < 0 || index >= t->stock_count) return NULL;
    return &t->stock[index];
}

void ttrade_set_restock_day(TTrade *t, int weekday)
{
    if (!t) return;
    t->restock_day = (weekday >= 1 && weekday <= 7) ? weekday : 0;
}

bool ttrade_restock_if(TTrade *t, int weekday)
{
    if (!t || t->restock_day == 0) return false;
    if (weekday != t->restock_day) return false;

    //  «Всё распродали»: редкий случай, когда до привоза полки пусты
    //  полностью. Не каждый привоз — иначе лавка перестаёт быть надёжной
    //  и игрок просто перестаёт в неё ходить.
    if (tm_rng_int(&t->rng, 1, 100) <= TTRADE_CLEAR_PCT)
    {
        for (int i = 0; i < t->stock_count; i++)
            t->stock[i].count = 0;

        t->emptied_total++;
        TLOG_INFO("привоз в «%s»: всё разобрали, полки пусты", t->title);
        return true;
    }

    int brought = 0;

    for (int i = 0; i < t->stock_count; i++)
    {
        int cap = t->restock_cap[i];
        if (cap <= 0) continue;

        //  ПРИВОЗ РАНДОМИЗИРУЕТСЯ, а не «доводится до изначального».
        //
        //  Сначала было «count += cap» — запас удваивался каждую неделю и
        //  лавка ломилась от излишков. Потом — «довести до cap»: ровно и
        //  предсказуемо, но к третьей неделе игрок знает наизусть, что
        //  лежит справа, и перестаёт заходить смотреть. Теперь количество
        //  каждый раз новое в диапазоне 45..100 % от исходного:
        //  иногда густо, иногда полупусто — как у настоящего торгаша.
        int target = cap/2 + tm_rng_int(&t->rng, 0, cap - cap/2);

        if (target < 1 && cap > 0) target = 1;      // хоть одна штука, если бывает
        if (t->stock[i].count >= target) continue;

        int add = target - t->stock[i].count;

        t->stock[i].count += add;
        t->restock_total[i] += add;
        brought += add;
    }

    // Привоз — это новый день: «скупку» за этот день уже не считаем
    // отдельно, иначе в день привоза товар тут же убывал бы обратно.
    t->last_day = weekday;

    if (brought > 0)
        TLOG_INFO("привоз в «%s»: %d штук", t->title, brought);

    return brought > 0;
}

//  День прошёл без привоза: часть товара «скупили».
//
//  Это НЕ наказание игроку: полки просто живут своей жизнью, и к концу
//  недели они заметно беднее, чем в день привоза. Так визит «просто
//  посмотреть» имеет смысл — ассортимент меняется и без тебя.
bool ttrade_decay_day(TTrade *t, int weekday)
{
    if (!t) return false;

    // Повторный вызов за тот же день ничего не делает: иначе товар убывал
    // бы по разу на каждый кадр, где сменился день.
    if (weekday == t->last_day) return false;

    t->last_day = weekday;

    // День привоза занят привозом — там своя логика.
    if (t->restock_day != 0 && weekday == t->restock_day) return false;

    int gone = 0;

    for (int i = 0; i < t->stock_count; i++)
    {
        TShopItem *item = &t->stock[i];
        if (item->count <= 0) continue;

        //  Сколько «скупят» за день, зависит от размера партии, а не от
        //  броска «да/нет». Первая версия бросала кубик на строку, и при
        //  партии в 40 штук за неделю уходило 0-2: на глаз — не убывает
        //  вовсе, хотя код работает. Теперь уходит 0..(партия/8) в день,
        //  то есть за неделю полки беднеют примерно на треть — это видно.
        int cap = t->restock_cap[i];
        if (cap <= 0) cap = item->count;

        int limit = cap/8;
        if (limit < 1) limit = 1;

        int take = tm_rng_int(&t->rng, 0, limit);
        if (take > item->count) take = item->count;

        item->count -= take;
        gone += take;
    }

    if (gone > 0)
        TLOG_INFO("в «%s» скупили %d штук (день %d)", t->title, gone, weekday);

    return gone > 0;
}

int ttrade_stock_price(const TTrade *t, int index)
{
    if (!t || index < 0 || index >= t->stock_count) return 0;

    const TShopItem *item = &t->stock[index];
    if (item->price > 0) return item->price;
    return tinv_buy_price(item->name);
}

void ttrade_open(TTrade *t)
{
    if (!t) return;
    t->open = true;
    t->message[0] = '\0';
    t->message_timer = 0.0f;
    t->hover_stock = -1;
    t->hover_sell = -1;
}

void ttrade_close(TTrade *t)
{
    if (t) t->open = false;
}

static void say(TTrade *t, const char *text)
{
    snprintf(t->message, sizeof(t->message), "%s", text);
    t->message_timer = 2.5f;
}

// -----------------------------------------------------------------------------
//  Покупка
// -----------------------------------------------------------------------------
bool ttrade_buy(TTrade *t, TInventory *inv, int index)
{
    if (!t || !inv) return false;
    if (index < 0 || index >= t->stock_count) return false;

    TShopItem *item = &t->stock[index];

    if (item->count <= 0)
    {
        say(t, "это уже разобрали");
        return false;
    }

    int price = ttrade_stock_price(t, index);

    if (inv->money < price)
    {
        char m[96];
        snprintf(m, sizeof(m), "не хватает монет: нужно %d", price);
        say(t, m);
        return false;
    }

    // Сначала проверяем место, потом снимаем деньги: иначе можно остаться
    // без монет и без покупки, если сумка полна.
    if (tinv_free_slots(inv) == 0 && tinv_count(inv, item->name) == 0)
    {
        say(t, "сумка полна");
        return false;
    }

    if (!tinv_add(inv, item->name, 1))
    {
        say(t, "сумка полна");
        return false;
    }

    tinv_add_money(inv, -price);
    item->count--;

    char m[128];
    snprintf(m, sizeof(m), "купил: %s за %d", item->name, price);
    say(t, m);

    TLOG_INFO("покупка: %s за %d, монет осталось %d", item->name, price, inv->money);
    return true;
}

// -----------------------------------------------------------------------------
//  Продажа
// -----------------------------------------------------------------------------
//  Купленная у игрока вещь остаётся У ТОРГОВЦА, а не исчезает. Раньше прилавок
//  был фиксированным списком: продал настойку — и её больше нет ни у кого.
//  Теперь у торговца настоящий инвентарь: проданное лежит на полке и его можно
//  выкупить обратно (по обычной цене покупки). Если полки забиты, торговец
//  честно отказывает — предмет не должен пропасть из сумки в никуда.
static bool stock_store_sold(TTrade *t, const char *name)
{
    int idx = stock_find(t, name);
    if (idx >= 0)
    {
        t->stock[idx].count++;
        return true;
    }

    if (t->stock_count >= TTRADE_STOCK) return false;

    TShopItem *item = &t->stock[t->stock_count];
    memset(item, 0, sizeof(*item));
    snprintf(item->name, sizeof(item->name), "%s", name);
    item->count = 1;
    item->price = tinv_buy_price(name);

    // Привоз сюда не приходит: это чужая вещь, а не закупка лавки.
    t->restock_cap[t->stock_count] = 0;
    t->restock_total[t->stock_count] = 0;
    t->stock_count++;

    return true;
}

bool ttrade_sell(TTrade *t, TInventory *inv, int slot)
{
    if (!t || !inv) return false;
    if (slot < 0 || slot >= TINV_SLOTS) return false;

    TInvSlot *s = &inv->slots[slot];
    if (s->count <= 0)
    {
        say(t, "нечего продавать");
        return false;
    }

    int price = tinv_sell_price(s->name);
    if (price <= 0)
    {
        say(t, "это я не возьму");
        return false;
    }

    char name[TINV_NAME_MAX];
    snprintf(name, sizeof(name), "%s", s->name);

    // Сначала находим место на полке, потом отдаём вещь: иначе при полном
    // прилавке предмет исчез бы из сумки без денег.
    if (!stock_store_sold(t, name))
    {
        say(t, "мне некуда это положить");
        return false;
    }

    s->count--;
    tinv_compact(inv);
    tinv_add_money(inv, price);

    char m[128];
    snprintf(m, sizeof(m), "продал: %s за %d", name, price);
    say(t, m);

    TLOG_INFO("продажа: %s за %d, монет стало %d", name, price, inv->money);
    return true;
}

// -----------------------------------------------------------------------------
//  Ввод
// -----------------------------------------------------------------------------
//  Геометрия
// -----------------------------------------------------------------------------
//  Слева — окно торговца с ЕГО инвентарём, справа — окно твоих вещей.
//  Оба окна того же вида, что сумка и HUD: фаска, заголовок, утопленные
//  слоты. Геометрия вынесена в чистую функцию: её проверяет тест без GPU,
//  а ввод и отрисовка обязаны попадать в одни и те же прямоугольники —
//  иначе клик «мимо» появляется только у игрока.
#define TTRADE_WIN_W     372.0f
#define TTRADE_WIN_H     250.0f
#define TTRADE_CELL_W    168.0f
#define TTRADE_CELL_H     30.0f
#define TTRADE_CELL_GAP    3.0f
#define TTRADE_WIN_GAP    28.0f

void ttrade_layout(int sw, int sh, TTradeLayout *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));

    float win_w = TTRADE_WIN_W;
    float total = win_w*2.0f + TTRADE_WIN_GAP;

    // На узком экране два окна не влезают — сжимаем их, но не до абсурда:
    // лучше чуть уже слоты, чем окно, уехавшее за край.
    if (total + 16.0f > (float)sw)
        win_w = ((float)sw - TTRADE_WIN_GAP - 16.0f)*0.5f;
    if (win_w < 240.0f) win_w = 240.0f;

    total = win_w*2.0f + TTRADE_WIN_GAP;

    float x = ((float)sw - total)*0.5f;
    if (x < 8.0f) x = 8.0f;

    float y = ((float)sh - TTRADE_WIN_H)*0.5f;
    if (y < 8.0f) y = 8.0f;

    Rectangle shop_frame = { x, y, win_w, TTRADE_WIN_H };
    Rectangle sell_frame = { x + win_w + TTRADE_WIN_GAP, y, win_w, TTRADE_WIN_H };

    out->shop = tui_window_layout(shop_frame, true);
    out->sell = tui_window_layout(sell_frame, true);

    // Слоты внутри тела: два столбика, как в сумке.
    float cell_w = (out->shop.body.width - 12.0f - TTRADE_CELL_GAP)*0.5f;
    if (cell_w > TTRADE_CELL_W) cell_w = TTRADE_CELL_W;
    if (cell_w < 80.0f) cell_w = 80.0f;

    for (int i = 0; i < TTRADE_STOCK; i++)
    {
        int col = i % 2;
        int row = i / 2;

        out->shop_slots[i] = (Rectangle){
            out->shop.body.x + 6.0f + col*(cell_w + TTRADE_CELL_GAP),
            out->shop.body.y + 8.0f + row*(TTRADE_CELL_H + TTRADE_CELL_GAP),
            cell_w, TTRADE_CELL_H
        };
    }

    for (int i = 0; i < TINV_SLOTS; i++)
    {
        int col = i % 2;
        int row = i / 2;

        out->sell_slots[i] = (Rectangle){
            out->sell.body.x + 6.0f + col*(cell_w + TTRADE_CELL_GAP),
            out->sell.body.y + 8.0f + row*(TTRADE_CELL_H + TTRADE_CELL_GAP),
            cell_w, TTRADE_CELL_H
        };
    }

    // Плашка с монетами: над окнами, а если сверху нет места — под ними.
    out->money.width = 240.0f;
    out->money.height = 26.0f;
    out->money.x = ((float)sw - out->money.width)*0.5f;
    out->money.y = (y >= 44.0f) ? (y - 34.0f) : (y + TTRADE_WIN_H + 8.0f);
}

bool ttrade_input(TTrade *t, TInventory *inv)
{
    if (!t || !t->open || !inv) return false;

    TTradeLayout L;
    ttrade_layout(GetScreenWidth(), GetScreenHeight(), &L);

    Vector2 mouse = GetMousePosition();

    if (t->message_timer > 0.0f) t->message_timer -= GetFrameTime();

    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_E) || IsKeyPressed(KEY_I))
    {
        ttrade_close(t);
        return false;
    }

    // Крестик закрывает окно, как в любом окне 95-й.
    if (tui_close_clicked(L.shop) || tui_close_clicked(L.sell))
    {
        ttrade_close(t);
        return false;
    }

    // Наведение
    t->hover_stock = -1;
    for (int i = 0; i < t->stock_count; i++)
        if (CheckCollisionPointRec(mouse, L.shop_slots[i])) { t->hover_stock = i; break; }

    t->hover_sell = -1;
    for (int i = 0; i < TINV_SLOTS; i++)
        if (CheckCollisionPointRec(mouse, L.sell_slots[i])) { t->hover_sell = i; break; }

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (t->hover_stock >= 0) { ttrade_buy(t, inv, t->hover_stock); return true; }
        if (t->hover_sell >= 0)  { ttrade_sell(t, inv, t->hover_sell); return true; }
    }

    return true;
}

// -----------------------------------------------------------------------------
//  Отрисовка
// -----------------------------------------------------------------------------
void ttrade_draw(TTrade *t, TInventory *inv)
{
    if (!t || !t->open || !inv) return;
    if (!thud_font_ready()) return;

    const TUiTheme *theme = tui_theme();

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    TTradeLayout L;
    ttrade_layout(sw, sh, &L);

    // Лёгкое затемнение: окна читаются, но игра за ними не исчезает.
    DrawRectangle(0, 0, sw, sh, (Color){ 10, 9, 11, 120 });

    // ---- Два окна ------------------------------------------------------------
    TUiWindow shop_w = tui_window(L.shop.frame, t->title, true);
    tui_close_hover(shop_w);

    TUiWindow sell_w = tui_window(L.sell.frame, "ТВОИ ВЕЩИ", true);
    tui_close_hover(sell_w);

    // ---- Инвентарь торговца --------------------------------------------------
    for (int i = 0; i < TTRADE_STOCK; i++)
    {
        Rectangle r = L.shop_slots[i];
        tui_sunken(r);

        if (i >= t->stock_count) continue;

        const TShopItem *item = &t->stock[i];
        bool hover = (i == t->hover_stock);
        bool sold_out = (item->count <= 0);

        if (hover && !sold_out) tui_border(r, theme->accent);

        Color name_c = sold_out ? theme->dark : theme->text;
        tui_text(item->name, (Vector2){ r.x + 8.0f, r.y + 6.0f }, 16.0f, name_c);

        int price = ttrade_stock_price(t, i);
        char right[64];
        if (sold_out) snprintf(right, sizeof(right), "нет");
        else          snprintf(right, sizeof(right), "%d x%d", price, item->count);

        Color price_c = (inv->money >= price && !sold_out) ? theme->accent : theme->dark;
        float rw = tui_text_width(right, 14.0f);
        tui_text(right, (Vector2){ r.x + r.width - rw - 8.0f, r.y + 7.0f }, 14.0f, price_c);
    }

    // ---- Твои вещи -----------------------------------------------------------
    for (int i = 0; i < TINV_SLOTS; i++)
    {
        Rectangle r = L.sell_slots[i];
        tui_sunken(r);

        const TInvSlot *s = &inv->slots[i];
        bool hover = (i == t->hover_sell) && (s->count > 0);

        if (hover) tui_border(r, theme->accent);
        if (s->count <= 0) continue;

        tui_text(s->name, (Vector2){ r.x + 8.0f, r.y + 6.0f }, 16.0f, theme->text);

        int price = tinv_sell_price(s->name);
        char right[48];
        if (price > 0) snprintf(right, sizeof(right), "%d x%d", price, s->count);
        else           snprintf(right, sizeof(right), "x%d", s->count);

        float rw = tui_text_width(right, 14.0f);
        tui_text(right, (Vector2){ r.x + r.width - rw - 8.0f, r.y + 7.0f }, 14.0f,
                 (Color){ 180, 170, 144, 255 });
    }

    // ---- Подсказка у курсора -------------------------------------------------
    //  В строке помещается только имя и цена. Описание предмета — в той же
    //  подсказке, что и в сумке: иначе торговец продаёт кота в мешке.
    {
        const char *tip_name = NULL;
        const char *tip_desc = NULL;
        char tip_meta[128];
        tip_meta[0] = '\0';

        if (t->hover_stock >= 0 && t->hover_stock < t->stock_count)
        {
            const TShopItem *it = &t->stock[t->hover_stock];
            if (it->count > 0)
            {
                tip_name = it->name;
                snprintf(tip_meta, sizeof(tip_meta), "у торговца, %d шт. · покупка %d",
                         it->count, ttrade_stock_price(t, t->hover_stock));
            }
        }
        else if (t->hover_sell >= 0 && t->hover_sell < TINV_SLOTS)
        {
            const TInvSlot *s = &inv->slots[t->hover_sell];
            if (s->count > 0)
            {
                tip_name = s->name;
                int price = tinv_sell_price(s->name);

                if (price > 0)
                    snprintf(tip_meta, sizeof(tip_meta), "%d шт. · продажа %d",
                             s->count, price);
                else
                    snprintf(tip_meta, sizeof(tip_meta), "%d шт. · не продаётся",
                             s->count);
            }
        }

        if (tip_name)
        {
            const TItemDef *def = tinv_def(tip_name);
            tip_desc = (def && def->desc[0]) ? def->desc
                                             : "Обычный предмет. Ничего особенного.";

            TInvDescLayout lay = tinv_desc_layout(tip_desc, "", true, (float)sh);
            Rectangle pane = tui_tooltip_layout(GetMousePosition(), lay.width, lay.height,
                                                sw, sh);
            tui_tooltip(pane);

            const float pad = 10.0f;
            float tx = pane.x + pad;
            float ty = pane.y + pad;

            tui_text(tip_name, (Vector2){ tx, ty }, 17.0f, theme->tip_text);
            ty += 17.0f + 8.0f;

            tui_text(tip_meta, (Vector2){ tx, ty }, 12.0f, (Color){ 92, 82, 58, 255 });
            ty += 16.0f + 6.0f;

            tui_text_wrapped(tip_desc, (Vector2){ tx, ty }, 12.0f, 4.0f,
                             lay.width - pad*2.0f, (Color){ 58, 52, 38, 255 },
                             lay.max_lines);
        }
    }

    // ---- Монеты --------------------------------------------------------------
    tui_sunken(L.money);
    {
        char money[64];
        snprintf(money, sizeof(money), "монет: %d", inv->money);
        tui_text_center(money, L.money, 16.0f, theme->accent);
    }

    // ---- Подсказка и сообщение ----------------------------------------------
    const char *hint = "ЛКМ — купить слева / продать справа     Esc — уйти";
    float hw = tui_text_width(hint, 15.0f);
    tui_text(hint, (Vector2){ ((float)sw - hw)*0.5f, (float)sh - 32.0f },
             15.0f, theme->dark);

    if (t->message_timer > 0.0f && t->message[0])
    {
        float mw = tui_text_width(t->message, 17.0f);
        tui_text(t->message, (Vector2){ ((float)sw - mw)*0.5f, (float)sh - 58.0f },
                 17.0f, theme->accent);
    }
}
