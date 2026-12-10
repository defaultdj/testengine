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
//  Геометрия: прилавок слева, свои вещи справа. Ряды по 2 колонки,
//  чтобы поместилось всё и не закрывало центр экрана.
static void layout(int sw, int sh,
                   Rectangle *shop_rects, int *shop_rows,
                   Rectangle *sell_rects)
{
    const float cell_w = 168.0f;
    const float cell_h = 30.0f;
    const float gap = 3.0f;

    int rows = (TTRADE_STOCK + 1)/2;
    *shop_rows = rows;

    float block_w = 2*cell_w + gap;
    float start_x = 24.0f;
    float start_y = (float)sh*0.5f - (float)rows*(cell_h + gap)*0.5f;

    for (int i = 0; i < TTRADE_STOCK; i++)
    {
        int col = i % 2;
        int row = i / 2;

        Rectangle r;
        r.x = start_x + col*(cell_w + gap);
        r.y = start_y + row*(cell_h + gap);
        r.width = cell_w;
        r.height = cell_h;
        shop_rects[i] = r;
    }

    // Свои вещи — справа, двумя колонками
    float sell_x = (float)sw - block_w - 24.0f;

    for (int i = 0; i < TINV_SLOTS; i++)
    {
        int col = i % 2;
        int row = i / 2;

        Rectangle r;
        r.x = sell_x + col*(cell_w + gap);
        r.y = start_y + row*(cell_h + gap);
        r.width = cell_w;
        r.height = cell_h;
        sell_rects[i] = r;
    }
}

bool ttrade_input(TTrade *t, TInventory *inv)
{
    if (!t || !t->open || !inv) return false;

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    Rectangle shop_rects[TTRADE_STOCK];
    Rectangle sell_rects[TINV_SLOTS];
    int shop_rows = 0;

    layout(sw, sh, shop_rects, &shop_rows, sell_rects);

    Vector2 mouse = GetMousePosition();

    if (t->message_timer > 0.0f) t->message_timer -= GetFrameTime();

    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_E) || IsKeyPressed(KEY_I))
    {
        ttrade_close(t);
        return false;
    }

    // Наведение
    t->hover_stock = -1;
    for (int i = 0; i < t->stock_count; i++)
        if (CheckCollisionPointRec(mouse, shop_rects[i])) { t->hover_stock = i; break; }

    t->hover_sell = -1;
    for (int i = 0; i < TINV_SLOTS; i++)
        if (CheckCollisionPointRec(mouse, sell_rects[i])) { t->hover_sell = i; break; }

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

    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    Rectangle shop_rects[TTRADE_STOCK];
    Rectangle sell_rects[TINV_SLOTS];
    int shop_rows = 0;

    layout(sw, sh, shop_rects, &shop_rows, sell_rects);

    // Лёгкое затемнение по краям: центр оставляем игре
    DrawRectangle(0, 0, sw, 44, (Color){ 10, 9, 11, 190 });
    DrawRectangle(0, sh - 44, sw, 44, (Color){ 10, 9, 11, 190 });

    // ---- Заголовок и деньги --------------------------------------------------
    thud_draw_text(t->title, (Vector2){ 24.0f, 12.0f }, 20.0f,
                   (Color){ 214, 178, 110, 255 });

    {
        char money[64];
        snprintf(money, sizeof(money), "у тебя монет: %d", inv->money);
        Vector2 m = MeasureTextEx(thud_font(), money, 20.0f, 1.0f);
        thud_draw_text(money, (Vector2){ (float)sw - m.x - 24.0f, 12.0f }, 20.0f,
                       (Color){ 240, 214, 140, 255 });
    }

    // ---- Прилавок ------------------------------------------------------------
    thud_draw_text("товар", (Vector2){ 24.0f, shop_rects[0].y - 24.0f }, 15.0f,
                   (Color){ 168, 156, 130, 255 });

    for (int i = 0; i < t->stock_count; i++)
    {
        Rectangle r = shop_rects[i];
        const TShopItem *item = &t->stock[i];

        bool hover = (i == t->hover_stock);
        bool sold_out = (item->count <= 0);

        Color bg = sold_out ? (Color){ 20, 18, 18, 190 }
                            : (hover ? (Color){ 44, 38, 26, 240 } : (Color){ 22, 21, 24, 220 });

        DrawRectangleRec(r, bg);
        DrawRectangleLinesEx(r, 1.0f,
            hover ? (Color){ 214, 178, 110, 255 } : (Color){ 78, 70, 58, 210 });

        int price = ttrade_stock_price(t, i);

        Color name_c = sold_out ? (Color){ 110, 104, 94, 255 } : (Color){ 226, 214, 186, 255 };
        thud_draw_text(item->name, (Vector2){ r.x + 8.0f, r.y + 5.0f }, 17.0f, name_c);

        char right[64];
        if (sold_out) snprintf(right, sizeof(right), "нет");
        else          snprintf(right, sizeof(right), "%d  (%d шт.)", price, item->count);

        Vector2 rm = MeasureTextEx(thud_font(), right, 15.0f, 1.0f);
        Color price_c = (inv->money >= price && !sold_out)
                            ? (Color){ 220, 196, 130, 255 }
                            : (Color){ 160, 116, 100, 255 };

        thud_draw_text(right, (Vector2){ r.x + r.width - rm.x - 8.0f, r.y + 7.0f },
                       15.0f, price_c);
    }

    // ---- Свои вещи -----------------------------------------------------------
    thud_draw_text("твоё", (Vector2){ sell_rects[0].x, sell_rects[0].y - 24.0f }, 15.0f,
                   (Color){ 168, 156, 130, 255 });

    for (int i = 0; i < TINV_SLOTS; i++)
    {
        Rectangle r = sell_rects[i];
        const TInvSlot *s = &inv->slots[i];

        bool hover = (i == t->hover_sell) && (s->count > 0);

        DrawRectangleRec(r, hover ? (Color){ 44, 38, 26, 240 } : (Color){ 22, 21, 24, 210 });
        DrawRectangleLinesEx(r, 1.0f,
            hover ? (Color){ 214, 178, 110, 255 } : (Color){ 70, 64, 54, 200 });

        if (s->count <= 0) continue;

        char left[64];
        snprintf(left, sizeof(left), "%s", s->name);
        thud_draw_text(left, (Vector2){ r.x + 8.0f, r.y + 5.0f }, 16.0f,
                       (Color){ 214, 206, 184, 255 });

        int price = tinv_sell_price(s->name);
        char right[48];
        if (price > 0) snprintf(right, sizeof(right), "%d x%d", price, s->count);
        else           snprintf(right, sizeof(right), "x%d", s->count);

        Vector2 rm = MeasureTextEx(thud_font(), right, 14.0f, 1.0f);
        thud_draw_text(right, (Vector2){ r.x + r.width - rm.x - 8.0f, r.y + 7.0f },
                       14.0f, (Color){ 180, 170, 144, 255 });
    }

    // ---- Подсказка и сообщение ----------------------------------------------
    const char *hint = "ЛКМ — купить слева / продать справа     Esc — уйти";
    Vector2 hm = MeasureTextEx(thud_font(), hint, 15.0f, 1.0f);
    thud_draw_text(hint, (Vector2){ ((float)sw - hm.x)*0.5f, (float)sh - 32.0f },
                   15.0f, (Color){ 140, 132, 114, 255 });

    if (t->message_timer > 0.0f && t->message[0])
    {
        Vector2 m = MeasureTextEx(thud_font(), t->message, 17.0f, 1.0f);
        thud_draw_text(t->message, (Vector2){ ((float)sw - m.x)*0.5f, (float)sh - 58.0f },
                       17.0f, (Color){ 232, 204, 148, 255 });
    }
}
