// =============================================================================
//  t_demo.h — мостик из автопрогона в движок (только для сборки make demo)
// =============================================================================
//  Зачем отдельный заголовок: прогон сценариев (tests/demo.c) должен уметь
//  то же, что человек за клавиатурой, — встать, посмотреть, нажать E и
//  снять кадр. Всё это живёт внутри main.c (там TEngine и порядок кадра),
//  и вытаскивать наружу весь движок ради нескольких вызовов неправильно.
//
//  Поэтому: здесь тонкий набор команд, а реализация — в main.c под
//  #if defined(TENGINE_DEMO). В обычной сборке этих функций нет вообще,
//  и на игру они не влияют никак.
//
//  Собирается только целью `make demo` (см. Makefile).
// =============================================================================
#ifndef T_DEMO_H
#define T_DEMO_H

#include "t_common.h"
#include "t_interact.h"

typedef struct TDemo TDemo;

// Запуск движка целиком (окно, мир, люди, звук) — как в игре.
TDemo *tdemo_create(void);
void   tdemo_destroy(TDemo *d);

// Поставить игрока и повернуть камеру. yaw: 0 — смотрим на +Z.
void tdemo_place(TDemo *d, Vector3 feet, float yaw, float pitch);

// Найти объект по заголовку (или внутреннему имени, или названию вида:
// «Травница», «растение»). NULL — не нашли.
const TInterObject *tdemo_find(TDemo *d, const char *what);

// Встать напротив объекта на расстоянии dist и навестись на его центр.
// Возвращает false, если объекта нет. Мир не трогает, только игрока.
bool tdemo_aim_at(TDemo *d, const char *what, float dist);

// Один кадр игры: ровно то же, что делает цикл в main.c.
void tdemo_frame(TDemo *d);

// Нажать E (то, что игрок делает руками).
void tdemo_press_e(TDemo *d);

// Что видно в этом кадре. Все функции только читают.
const TInterObject *tdemo_focused(TDemo *d);
bool  tdemo_cctv_visible(TDemo *d);
bool  tdemo_frame_visible(TDemo *d);
float tdemo_frame_spring(TDemo *d);
int   tdemo_npc_loaded(TDemo *d);
int   tdemo_object_count(TDemo *d);

// Снимок экрана (raylib пишет файл после конца кадра).
void tdemo_screenshot(TDemo *d, const char *path);

// Можно ли вообще снимать кадры. В сборке с заглушкой raylib (make check)
// нельзя: TakeScreenshot там ничего не делает. Отчёт автопрогона пишет
// это прямо, чтобы отсутствие PNG в shots/ не искали как поломку.
bool tdemo_can_screenshot(void);

#endif // T_DEMO_H
