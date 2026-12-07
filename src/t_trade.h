// =============================================================================
//  t_trade.h — торговля: прилавок, покупка, продажа
// =============================================================================
//  Зачем это нужно именно сейчас: монеты капают из сундуков и за задания,
//  а тратить их было некуда. Торговец замыкает петлю:
//
//      собрал траву -> сдал задание -> получил монеты ->
//      купил у торговца ткань/спирт/сосуд -> сделал бинты и настойку ->
//      выжил в следующей драке
//
//  Устроено предельно просто, без торговых наценок и репутационных скидок:
//
//    * у торговца есть СПИСОК товара (что, сколько, по какой цене);
//    * покупка = клик по товару, если хватает монет и места в сумке;
//    * продажа = клик по своей вещи, платят половину цены;
//    * товар у торговца кончается и не восстанавливается (это важно:
//      ресурс конечный, значит решение весомое).
//
//  Экран: слева прилавок, справа твои вещи, между ними — монеты.
// =============================================================================
#ifndef T_TRADE_H
#define T_TRADE_H

#include "t_common.h"
#include "t_inventory.h"

#define TTRADE_STOCK 12

typedef struct TShopItem {
    char name[TINV_NAME_MAX];
    int  price;      // за штуку при покупке (0 — берём из таблицы предметов)
    int  count;      // сколько осталось у торговца
} TShopItem;

typedef struct TTrade {
    bool     open;
    char     title[48];      // «Лавка Травницы»

    TShopItem stock[TTRADE_STOCK];
    int       stock_count;

    int      hover_stock;    // наведённый товар (-1 — нет)
    int      hover_sell;     // наведённая своя вещь, индекс слота (-1 — нет)

    char     message[128];
    float    message_timer;
} TTrade;

void ttrade_init(TTrade *t, const char *title);
bool ttrade_add_stock(TTrade *t, const char *name, int count, int price);

// Цена покупки строки (если 0 — берётся из таблицы предметов).
int  ttrade_stock_price(const TTrade *t, int index);

bool ttrade_buy(TTrade *t, TInventory *inv, int index);
bool ttrade_sell(TTrade *t, TInventory *inv, int slot);

void ttrade_open(TTrade *t);
void ttrade_close(TTrade *t);

// Ввод мышью/клавишами. false — торговля закрылась.
bool ttrade_input(TTrade *t, TInventory *inv);
void ttrade_draw(TTrade *t, TInventory *inv);

#endif // T_TRADE_H
