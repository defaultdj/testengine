# Код рамки прицела — целиком, для переписывания

Всё скопировано с HEAD **`6e18f1e`** (ветка `arena/830b1c23-testengine`).
Это то, что компилировалось и проходило 1944 проверки на тот момент;
сейчас код рамки уже переписан (см. `docs/next-session.md`), так что файл —
историческая база для сравнения, а не текущее состояние.

> **Моя ошибка в этом файле.** Блок 2 (`tinter_update`) я вырезал по номерам
> строк и оборвал его на середине: после `in->frame_msg_chars += ...` нет
> закрывающих скобок. Это НЕ порча репозитория — это обрыв при копировании
> в документ. Правку границ я не проверил, из-за чего читателю пришлось
> гадать, цел ли код. Цел: он компилируется и проходит тесты.

Перед правкой стоит знать пять ловушек (все проверены на живом коде):

1. **Объявления есть, но разбросаны.** `thud_draw_corner_frame` —
   `src/t_hud.h:57`; `thud_object_caption_rect` — `:91`;
   `thud_draw_object_caption_at` — `:96`; `thud_draw_object_caption` — `:101`.
   Меняешь сигнатуру — правь и заголовок, иначе `t_interact.c` начнёт
   ругаться на несовпадение типов.
2. **`caption_metrics` — `static`** в `t_hud.c`. Из другого файла не видна.
3. **`tinter_draw_focus_frame` принимает `const TInteract *`**, но внутри
   кастует к `TInteract *`, чтобы записать `frame_prev`. Если менять
   сигнатуру на неконстантную — правь и объявление в `src/t_interact.h:289`,
   и вызов в `src/main.c:1857`.
4. **`static`-переменные внутри функции** (`frame_clock`, `shake_sign`,
   `spring_vel` в `tinter_update`) — это состояние ОДНОЙ игры на процесс.
   Тесты гоняют мир в том же процессе, поэтому такие переменные уже
   подводили. Если будешь переносить их в структуру — правь и тесты
   (`tests/test_interact.c`, `tests/test_frame.c`).
5. **Подпись рисуется в ДВУХ местах с одинаковыми константами**: размеры
   шрифтов (19/16/16) и `pad = 6.0f` продублированы в `caption_metrics` и в
   `thud_draw_object_caption_at`. Меняешь одно — меняй оба, иначе плашка
   будет меньше текста или наоборот.

Что я сделаю с твоим кодом, когда пришлёшь: вставлю, поправлю заголовки при
необходимости, прогоню `make check`, `make syntax`, `make map` +
`make map-check`, при падении тестов покажу какие именно и почему, закоммичу
и запушу в `arena/830b1c23-testengine`.

---

## 1. `src/t_interact.c` — `tinter_draw_focus_frame`, строки 1317–1626 ЦЕЛИКОМ

```c
void tinter_draw_focus_frame(const TInteract *in, Camera3D cam)
{
    if (!in || in->frame_index < 0 || in->frame_index >= in->object_count) return;
    if (in->frame_spring < 0.01f) return;

    const TInterObject *o = &in->objects[in->frame_index];

    // Восемь углов коробки объекта: по ним получаем габарит на экране.
    float hx = o->size.x*0.5f, hz = o->size.z*0.5f;
    Vector3 base = o->base;
    base.y -= 0.02f;   // чуть ниже пола, чтобы нижний край не резался

    Vector3 corners[8] = {
        { base.x - hx, base.y,          base.z - hz },
        { base.x + hx, base.y,          base.z - hz },
        { base.x - hx, base.y,          base.z + hz },
        { base.x + hx, base.y,          base.z + hz },
        { base.x - hx, base.y + o->size.y, base.z - hz },
        { base.x + hx, base.y + o->size.y, base.z - hz },
        { base.x - hx, base.y + o->size.y, base.z + hz },
        { base.x + hx, base.y + o->size.y, base.z + hz },
    };

    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    int visible = 0;

    for (int i = 0; i < 8; i++)
    {
        Vector2 p = GetWorldToScreen(corners[i], cam);

        // Объект позади камеры — GetWorldToScreen вернёт мусорные значения.
        if (!isfinite(p.x) || !isfinite(p.y)) continue;
        if (p.x < -4000.0f || p.x > 8000.0f || p.y < -4000.0f || p.y > 8000.0f) continue;

        if (p.x < minx) minx = p.x;
        if (p.y < miny) miny = p.y;
        if (p.x > maxx) maxx = p.x;
        if (p.y > maxy) maxy = p.y;
        visible++;
    }

    if (visible < 2) return;

    float cx0 = (minx + maxx)*0.5f;
    float cy0 = (miny + maxy)*0.5f;

    // Воздух по краям растёт с расстоянием: вблизи 14 px, вдали до 26 —
    // рамка «парит» вокруг предмета, а не обнимает его вплотную.
    float dist = Vector3Distance(cam.position, o->base);
    float pad = 14.0f + dist*4.0f;
    if (pad > 26.0f) pad = 26.0f;

    // ЧЕЛОВЕК: рамка по ГОЛОВЕ И ПЛЕЧАМ, а не по всему габариту.
    //
    //  Габарит человека — 1.75 м цилиндра: рамка выше роста, подпись над ней
    //  висит над шляпой и перекрывает её, а при разговоре вплотную — половину
    //  экрана. Голова и плечи — это то, на что мы смотрим, и рамка там
    //  читается как «вот собеседник».
    float top_limit = 1e9f;

    if (o->kind == THING_NPC)
    {
        const TNpcModel *role = G_npc_set ? tnpc_role_model(G_npc_set, o->npc_role) : NULL;

        if (role && role->loaded && role->head_center.y > 0.1f)
        {
            Matrix mat = tnpc_model_matrix(role, o->position, o->yaw);

            // Низ рамки — на уровне плеч: от головы вниз на полторы её
            // высоты. Верх — макушка (голова по костям, без кончика шляпы).
            float head = role->head_height > 0.05f ? role->head_height : 0.24f;

            Vector3 shoulder = { role->head_center.x, role->head_center.y - head*1.5f,
                                 role->head_center.z };
            Vector3 crown    = { role->head_center.x, role->head_center.y + head*0.5f,
                                 role->head_center.z };

            Vector2 sh = GetWorldToScreen(Vector3Transform(shoulder, mat), cam);
            Vector2 cr = GetWorldToScreen(Vector3Transform(crown, mat), cam);

            if (isfinite(sh.y) && isfinite(cr.y) && cr.y < sh.y)
            {
                miny = cr.y - 8.0f;
                maxy = sh.y + 8.0f;

                top_limit = miny;
            }
        }
    }

    Rectangle probe = { minx - pad, miny - pad, maxx - minx + pad*2, maxy - miny + pad*2 };

    T_UNUSED(top_limit);

    if (probe.width < 6.0f || probe.height < 6.0f) return;
    if (probe.width > GetScreenWidth()*1.5f) return;   // стоим вплотную — не рисуем

    Rectangle r = probe;

    // Минимальный размер: на мелкой траве вдали рамка схлопывалась в точку.
    const float min_side = 30.0f;
    if (r.width < min_side)  { r.x -= (min_side - r.width)*0.5f;  r.width = min_side; }
    if (r.height < min_side) { r.y -= (min_side - r.height)*0.5f; r.height = min_side; }

    // ---- Переезд с прошлой цели --------------------------------------------
    //  Интерполируем ИЗ старого места, пока morph не дошёл до 1. Это и есть
    //  «фокус переехал», вместо «мигнуло».
    Rectangle target_rect = r;

    if (in->frame_from_valid && in->frame_morph < 1.0f)
    {
        float m = in->frame_morph;
        float e = m*m*(3.0f - 2.0f*m);          // плавно, без рывка в конце

        r.x      = in->frame_from.x      + (target_rect.x      - in->frame_from.x)*e;
        r.y      = in->frame_from.y      + (target_rect.y      - in->frame_from.y)*e;
        r.width  = in->frame_from.width  + (target_rect.width  - in->frame_from.width)*e;
        r.height = in->frame_from.height + (target_rect.height - in->frame_from.height)*e;
    }

    // Запоминаем место этого кадра: из него будет переезд при смене цели.
    {
        TInteract *mutable_in = (TInteract *)in;
        mutable_in->frame_prev = r;
    }

    float ap = in->frame_spring;

    // Появление: уголки расходятся из центра. ap > 1 — перелёт пружины,
    // рамка на миг оказывается чуть БОЛЬШЕ своего места. Именно это и
    // читается как «раскрылось».
    {
        float k = 0.35f + 0.65f*ap;
        r.x = cx0 + (r.x - cx0)*k;
        r.y = cy0 + (r.y - cy0)*k;
        r.width  *= k;
        r.height *= k;
    }

    // Дыхание: ±1.5 px, период 2.5 с. Только пока цель НЕ выбрана —
    // в выбраном состоянии рамка замирает, и это различие видно.
    // Время берём из счётчика обновлений, а не из GetTime: так «дыхание»
    // не зависит от системных часов и одинаково считается в тестах.
    static float frame_clock = 0.0f;
    frame_clock += GetFrameTime();

    float breath = 0.0f;

    if (!in->frame_from_valid || in->frame_morph >= 1.0f)
    {
        breath = sinf(frame_clock*(6.28318531f/2.5f))*1.5f;
        r.x -= breath; r.y -= breath;
        r.width += breath*2.0f; r.height += breath*2.0f;
    }

    bool held = (in->frame_timer > 0.0f);
    Color frame_col = held ? (Color){ 176, 168, 140, 200 }
                           : (Color){ 232, 208, 150, 235 };

    // ---- Микроанимации -----------------------------------------------------
    //
    //  1) Нажатие: рамка сжимается на 2-3% к центру и отпускает. Движение
    //     маленькое, но глаз его ловит — «кнопка под пальцем».
    //  2) Успех: контур на миг становится теплее и чуть расходится.
    //  3) Провал: 40-60 мс дрожи влево-вправо и красный оттенок. Дрожь —
    //     это ФОРМА, поэтому отказ читается и без цвета.
    if (in->frame_press > 0.0f)
    {
        float k = 1.0f - 0.028f*in->frame_press;

        r.x = cx0 + (r.x - cx0)*k;
        r.y = cy0 + (r.y - cy0)*k;
        r.width  *= k;
        r.height *= k;
    }

    if (in->frame_shake > 0.0f)
    {
        // Дрожь в 50 Гц не нужна: на 60 кадрах достаточно чередования знака
        // от кадра к кадру. Амплитуда — 2 px, больше выглядит как поломка.
        static int shake_sign = 1;
        shake_sign = -shake_sign;

        r.x += (float)(shake_sign*2);
    }

    if (in->frame_flash > 0.0f)
    {
        float f = in->frame_flash;

        if (in->frame_flash_deny)
        {
            frame_col = (Color){ (unsigned char)(232 + 20*f), (unsigned char)(110*f + 60*(1.0f - f)),
                                 (unsigned char)(80*(1.0f - f) + 40*f), frame_col.a };
        }
        else
        {
            frame_col = (Color){ 255, (unsigned char)(224 + 30*f),
                                 (unsigned char)(160 + 60*f), frame_col.a };
        }

        // Успех «расходится»: контур на эти 180 мс чуть больше.
        float g = 1.0f + 0.035f*f;
        r.x = r.x - r.width *(g - 1.0f)*0.5f;
        r.y = r.y - r.height*(g - 1.0f)*0.5f;
        r.width  *= g;
        r.height *= g;
    }

    // ---- Что писать: название, действие, сообщение --------------------------
    //
    //  Строки считаются ДО отрисовки: подпись — отдельная плашка рядом с
    //  объектом, и она не должна наезжать ни на лицо, ни на шляпу. Раньше
    //  текст рисовался поверх рамки вплотную к голове, и вблизи человека
    //  плашка лежала прямо на нём.
    char action[96];
    action[0] = '\0';

    if (o->kind == THING_PLANT)
    {
        if (o->used) snprintf(action, sizeof(action), "ещё растёт");
        else         snprintf(action, sizeof(action), "[E] сорвать");
    }
    else if (o->kind == THING_CHEST)
        snprintf(action, sizeof(action), o->used ? "пусто" : "[E] открыть");
    else if (o->kind == THING_CABINET)
        snprintf(action, sizeof(action), o->used ? "пусто" : "[E] обыскать");
    else if (o->kind == THING_NOTE) snprintf(action, sizeof(action), "[E] прочитать");
    else if (o->kind == THING_DOOR) snprintf(action, sizeof(action), "[E] дверь");
    else if (o->kind == THING_NPC)  snprintf(action, sizeof(action), o->shop[0] ? "[E] торговать" : "[E] поговорить");

    const char *title = o->title[0] ? o->title : o->name;

    // Печатаем текст по букве: берём первые frame_msg_chars символов.
    // UTF-8 режем только по границам байтов, иначе рвётся кириллица.
    char typed[128];
    const char *msg = tinter_frame_message(in);
    snprintf(typed, sizeof(typed), "%s", msg);

    if (msg[0] && in->frame_msg_chars < (int)strlen(msg))
    {
        int n = in->frame_msg_chars;
        if (n < 0) n = 0;
        if (n > (int)sizeof(typed) - 1) n = (int)sizeof(typed) - 1;

        while (n > 0 && ((unsigned char)msg[n] & 0xC0) == 0x80) n--;   // не режем букву
        typed[n] = '\0';
    }

    Rectangle caption;

    thud_object_caption_rect(r, title, action, typed,
                             in->frame_info, in->frame_actions, in->frame_msg_alpha,
                             &caption);

    // ---- Подпись не должна лежать на объекте -------------------------------
    //
    //  Правило из документации: интерфейс не перекрывает то, на что смотрим.
    //  Сверху плашка встаёт над рамкой — там она уже не на объекте. А если
    //  места сверху нет и она уехала ПОД рамку (объект у самого верха
    //  экрана), то вблизи человека она ложится на его тело. Тогда уводим её
    //  вбок: слева или справа от рамки, где свободно.
    {
        float overlap_x = (caption.x < r.x + r.width) && (caption.x + caption.width > r.x);
        float overlap_y = (caption.y < r.y + r.height) && (caption.y + caption.height > r.y);

        if (overlap_x && overlap_y)
        {
            float screen_w = (float)GetScreenWidth();

            float right = r.x + r.width + 10.0f;
            float left  = r.x - 10.0f - caption.width;

            if (right + caption.width <= screen_w - 8.0f)
                caption.x = right;
            else if (left >= 8.0f)
                caption.x = left;
            else
                caption.x = (screen_w > caption.width) ? (screen_w - caption.width)*0.5f : 8.0f;

            // По вертикали — на уровне верхней части рамки: так подпись
            // «привязана» к объекту и не уезжает от него.
            caption.y = r.y + 6.0f;

            float screen_h = (float)GetScreenHeight();
            if (caption.y + caption.height > screen_h - 8.0f)
                caption.y = screen_h - 8.0f - caption.height;
            if (caption.y < 8.0f) caption.y = 8.0f;
        }
    }

    // Уголки чуть отрастают вместе с появлением.
    float arm = (10.0f + 6.0f*(ap > 1.0f ? 1.0f : ap));

    // Альфа контура: при переезде рамка чуть прозрачнее — так переход
    // читается мягче.
    if (in->frame_from_valid && in->frame_morph < 1.0f)
    {
        float a = 0.55f + 0.45f*in->frame_morph;
        frame_col.a = (unsigned char)(frame_col.a*a);
    }

    thud_draw_corner_frame(r, frame_col, 1.0f, arm);

    // Подпись рисуется ровно там, где её уже посчитали. Каскад (название
    // раньше действий) остаётся: альфы разные.
    thud_draw_object_caption_at(caption, title, action, typed,
                                in->frame_msg_alpha, in->frame_info, in->frame_actions);
}
```

## 2. `src/t_interact.c` — `tinter_update`, строки 370–512: пружина, каскад, морфинг, микроанимации, печать текста

```c
void tinter_update(TInteract *in, Camera3D cam, float dt)
{
    if (!in) return;

    // Растения отрастают — их таймеры тикают всегда, даже если не смотрим
    for (int i = 0; i < in->object_count; i++)
    {
        TInterObject *o = &in->objects[i];
        if (o->kind != THING_PLANT || !o->used) continue;

        o->regrow_timer -= dt;
        if (o->regrow_timer <= 0.0f)
        {
            o->used = false;
            o->regrow_timer = 0.0f;
            TLOG_INFO("выросло заново: %s", o->name);
        }
    }

    update_animations(in, dt);

    // ---- Анимация рамки -----------------------------------------------------
    //
    //  Появление рамки — ПРУЖИНА, а не линейный рост. Пружина (позиция +
    //  скорость, гасимая затуханием) даёт перелёт в 5-8%, и именно он
    //  читается как «раскрылось», а не «дёрнулось».
    //
    //  Вход быстрый (~0.12 с), выход медленнее (~0.25 с): быстрый вход
    //  ощущается отзывчивым, медленный выход — аккуратным.
    {
        static float spring_vel = 0.0f;

        float target = (in->frame_index >= 0) ? 1.0f : 0.0f;

        // Жёсткость и затухание. k=260, c=26 — перелёт около 6%: заметно,
        // но не «прыгает».
        const float k = 260.0f;
        const float c = 26.0f;

        float acc = (target - in->frame_spring)*k - spring_vel*c;

        spring_vel += acc*dt;
        in->frame_spring += spring_vel*dt;

        // Не улетаем в минус: рамка, «сложившаяся наизнанку», выглядит
        // как артефакт.
        if (in->frame_spring < 0.0f) { in->frame_spring = 0.0f; spring_vel = 0.0f; }
        if (in->frame_spring > 1.25f) in->frame_spring = 1.25f;

        if (target == 0.0f && in->frame_spring < 0.01f)
        {
            in->frame_spring = 0.0f;
            spring_vel = 0.0f;
        }

        in->frame_appear = in->frame_spring > 1.0f ? 1.0f : in->frame_spring;

        // Каскад: контур сразу, название через 0.12 с, действия ещё через
        // 0.08 с. Это те самые «100-150 мс», после которых интерфейс
        // читается как сканирующий, а не как вывалившийся весь разом.
        if (in->frame_index >= 0)
        {
            in->frame_info    += dt/0.12f;
            in->frame_actions += dt/0.20f;

            if (in->frame_info    > 1.0f) in->frame_info    = 1.0f;
            if (in->frame_actions > 1.0f) in->frame_actions = 1.0f;
        }
        else
        {
            in->frame_info    = 0.0f;
            in->frame_actions = 0.0f;
        }

        // Морфинг: за 0.16 с рамка переезжает на новую цель. Мгновенный
        // перенос читается как «мигнуло», переезд — как «фокус переехал».
        in->frame_morph += dt/0.16f;
        if (in->frame_morph > 1.0f) in->frame_morph = 1.0f;
    }

    // Микроанимации затухают сами: нажатие — 120 мс, вспышка — 180 мс,
    // дрожь — 60 мс. Ни одно из этих чисел не должно остаться на экране:
    // «застывшая» реакция читается как поломка.
    if (in->frame_press > 0.0f)
    {
        in->frame_press -= dt/0.12f;
        if (in->frame_press < 0.0f) in->frame_press = 0.0f;
    }

    if (in->frame_flash > 0.0f)
    {
        in->frame_flash -= dt/0.18f;
        if (in->frame_flash < 0.0f) in->frame_flash = 0.0f;
    }

    if (in->frame_shake > 0.0f)
    {
        in->frame_shake -= dt;
        if (in->frame_shake < 0.0f) in->frame_shake = 0.0f;
    }

    // «в сундуке: монеты ×5» — отдельная всплывающая строка, чтобы игрок
    // успел прочитать добычу, даже если слайдер уже уехал.
    if (in->box_toast_timer > 0.0f)
    {
        in->box_toast_timer -= dt;
        if (in->box_toast_timer <= 0.0f) in->box_toast[0] = '\0';
    }

    // Рамка живёт ещё немного после действия: игрок нажал E, объект уже
    // «сорван», но подпись «сорвал: полынь» должна быть под той же рамкой,
    // а не прыгать в центр экрана.
    if (in->frame_timer > 0.0f)
    {
        in->frame_timer -= dt;
        if (in->frame_timer <= 0.0f)
        {
            in->frame_timer = 0.0f;
            in->frame_index = -1;
            in->frame_message[0] = '\0';
        }
    }

    // Текстовая анимация: сообщение под рамкой печатается по букве,
    // а не появляется целиком. Так глаз успевает заметить, что что-то
    // произошло, — и это ровно тот приём, что в играх 2000-х.
    {
        int msg_len = (int)strlen(in->frame_message);
        if (in->frame_msg_chars < msg_len)
        {
            in->frame_msg_chars += (int)(dt*34.0f);
    if (in->frame_msg_alpha > 0.0f)
    {
        in->frame_msg_alpha -= dt*0.55f;      // гаснет примерно за 2 секунды
        if (in->frame_msg_alpha < 0.0f) in->frame_msg_alpha = 0.0f;
    }
```

## 3. `src/t_interact.h` — поля состояния рамки, строки 131–176 (`TInteract`)

```c
    // 2D-рамка: что показывали в прошлом кадре и что ответил мир.
    // Анимации
    float    open_anim[TINTER_MAX_OBJECTS];   // 0 — закрыто, 1 — крышка открыта
    TPickup  pickups[TINTER_MAX_PICKUPS];
    TSlider  sliders[TINTER_MAX_SLIDERS];
    int      slider_count;
    float    box_toast_timer;                 // «в сундуке: монеты ×5»
    char     box_toast[128];

    int   frame_index;         // -1 — рамки нет
    float frame_appear;        // 0..1 — рамка «проявляется» углами

    // Пружина появления: 0 — сложена в точку, 1 — своё место, дальше —
    // небольшой перелёт (5-8%), который потом гасится. Линейный разгон
    // читается как «дёрнулось», пружина — как «раскрылось».
    float frame_spring;

    // Каскад: название и действия появляются не вместе с контуром, а с
    // задержкой 100-150 мс и 80 мс. Так читается «система сканирует».
    float frame_info;          // 0..1 — название проявилось
    float frame_actions;       // 0..1 — действия проявились

    // Морфинг при смене цели: рамка не гаснет и не щёлкает, а переезжает.
    // 0..1 — насколько мы уже на новом объекте. Позиция интерполируется.
    float frame_morph;
    Rectangle frame_from;      // где была рамка (экранные пиксели)
    Rectangle frame_prev;      // где была в прошлом кадре (для переезда)
    bool  frame_from_valid;
    int   frame_sound_lock;    // 1 — звук наведения уже сыгран на этот объект
    float frame_timer;         // сколько ещё держать после действия
    char  frame_message[128];  // «взял: полынь» — под рамкой
    float frame_msg_alpha;
    int   frame_msg_chars;     // сколько букв уже «напечатано»

    // Микроанимации. Без них интерфейс мертвый: нажатие не чувствуется,
    // успех и провал выглядят одинаково.
    //
    //  frame_press — рамка сжимается на 2-3% при нажатии и отпускает.
    //  frame_flash — короткая вспышка контура: успех (тёплая) или
    //                провал (красная, с дрожью).
    float frame_press;
    float frame_flash;
    bool  frame_flash_deny;    // true — это провал, а не успех
    float frame_shake;         // остаток дрожи, секунды

    // Строка задания на экране: «Травница просит три пучка травы (2/3)».
```

## 4. `src/t_hud.c` — `thud_draw_corner_frame`, `caption_metrics`, `thud_object_caption_rect`, `thud_draw_object_caption_at`, строки 571–737

```c
void thud_draw_corner_frame(Rectangle r, Color color, float thick, float arm)
{
    if (r.width < 4.0f || r.height < 4.0f) return;

    float x = r.x, y = r.y, w = r.width, h = r.height;

    // Верхний левый
    DrawRectangle((int)x, (int)y, (int)arm, (int)thick, color);
    DrawRectangle((int)x, (int)y, (int)thick, (int)arm, color);
    // Верхний правый
    DrawRectangle((int)(x + w - arm), (int)y, (int)arm, (int)thick, color);
    DrawRectangle((int)(x + w - thick), (int)y, (int)thick, (int)arm, color);
    // Нижний левый
    DrawRectangle((int)x, (int)(y + h - thick), (int)arm, (int)thick, color);
    DrawRectangle((int)x, (int)(y + h - arm), (int)thick, (int)arm, color);
    // Нижний правый
    DrawRectangle((int)(x + w - arm), (int)(y + h - thick), (int)arm, (int)thick, color);
    DrawRectangle((int)(x + w - thick), (int)(y + h - arm), (int)thick, (int)arm, color);
}

// Вспомогательное: размеры всех строк подписи.
static void caption_metrics(const char *title, const char *action, const char *message,
                            float title_alpha, float action_alpha, float msg_alpha,
                            Rectangle frame,
                            bool *has_title, bool *has_action, bool *has_msg,
                            Vector2 *tm, Vector2 *am, Vector2 *mm,
                            float *wmax, float *h)
{
    Font font = thud_font();

    const float title_size = 19.0f;
    const float act_size   = 16.0f;
    const float msg_size   = 16.0f;

    *has_title  = title && title[0]  && title_alpha  > 0.02f;
    *has_action = action && action[0] && action_alpha > 0.02f;
    *has_msg    = message && message[0] && msg_alpha > 0.01f;

    *tm = (Vector2){ 0 };
    *am = (Vector2){ 0 };
    *mm = (Vector2){ 0 };

    *wmax = frame.width;

    if (*has_title)  { *tm = MeasureTextEx(font, title, title_size, 1.0f);  if (tm->x > *wmax) *wmax = tm->x; }
    if (*has_action) { *am = MeasureTextEx(font, action, act_size, 1.0f);   if (am->x > *wmax) *wmax = am->x; }
    if (*has_msg)    { *mm = MeasureTextEx(font, message, msg_size, 1.0f);  if (mm->x > *wmax) *wmax = mm->x; }

    *h = 4.0f;

    if (*has_title)  *h += title_size + 3.0f;
    if (*has_action) *h += act_size + 2.0f;
    if (*has_msg)    *h += msg_size + 4.0f;
}

void thud_object_caption_rect(Rectangle frame, const char *title,
                              const char *action, const char *message,
                              float title_alpha, float action_alpha,
                              float msg_alpha, Rectangle *out)
{
    if (!out) return;

    bool has_title, has_action, has_msg;
    Vector2 tm, am, mm;
    float wmax, h;

    caption_metrics(title, action, message, title_alpha, action_alpha, msg_alpha,
                    frame, &has_title, &has_action, &has_msg, &tm, &am, &mm, &wmax, &h);

    float pad = 6.0f;

    float screen_w = (float)GetScreenWidth();
    float screen_h = (float)GetScreenHeight();

    float x = frame.x + frame.width*0.5f - wmax*0.5f - pad;
    float bw = wmax + pad*2.0f;

    bool above = (frame.y - 6.0f - h) >= 4.0f;
    float y = above ? (frame.y - 6.0f - h) : (frame.y + frame.height + 6.0f);

    if (y + h > screen_h - 4.0f) y = screen_h - 4.0f - h;
    if (y < 4.0f) y = 4.0f;

    if (x < 8.0f) x = 8.0f;
    if (x + bw > screen_w - 8.0f) x = screen_w - 8.0f - bw;

    out->x = x;
    out->y = y;
    out->width  = bw;
    out->height = h;
}

float thud_draw_object_caption_at(Rectangle box, const char *title,
                                  const char *action, const char *message,
                                  float msg_alpha, float title_alpha,
                                  float action_alpha)
{
    Font font = thud_font();

    const float title_size = 19.0f;
    const float act_size   = 16.0f;
    const float msg_size   = 16.0f;

    bool has_title  = title && title[0]  && title_alpha  > 0.02f;
    bool has_action = action && action[0] && action_alpha > 0.02f;
    bool has_msg    = message && message[0] && msg_alpha > 0.01f;

    float pad = 6.0f;

    float x = box.x, y = box.y, bw = box.width;
    float wmax = bw - pad*2.0f;
    float h = box.height;

    Vector2 tm = { 0 }, am = { 0 }, mm = { 0 };

    if (has_title)  tm = MeasureTextEx(font, title, title_size, 1.0f);
    if (has_action) am = MeasureTextEx(font, action, act_size, 1.0f);
    if (has_msg)    mm = MeasureTextEx(font, message, msg_size, 1.0f);

    DrawRectangle((int)x, (int)y, (int)bw, (int)h, (Color){ 12, 11, 13, 170 });
    DrawRectangle((int)x, (int)y, (int)bw, 1, (Color){ 120, 110, 84, 200 });

    float ty = y + 2.0f;

    if (has_title)
    {
        unsigned char a = (unsigned char)(255.0f*(title_alpha > 1.0f ? 1.0f : title_alpha));

        draw_text_shadow(font, title, (Vector2){ x + pad + (wmax - tm.x)*0.5f, ty },
                         title_size, (Color){ 240, 228, 196, a });
        ty += title_size + 3.0f;

        DrawRectangle((int)(x + pad), (int)ty - 1, (int)(bw - pad*2), 1,
                      (Color){ 120, 110, 84, (unsigned char)(120*title_alpha) });
        ty += 2.0f;
    }

    if (has_action)
    {
        unsigned char a = (unsigned char)(235.0f*(action_alpha > 1.0f ? 1.0f : action_alpha));

        draw_text_shadow(font, action, (Vector2){ x + pad + (wmax - am.x)*0.5f, ty },
                         act_size, (Color){ 176, 168, 140, a });
        ty += act_size + 2.0f;
    }

    if (has_msg)
    {
        Color mc = Fade((Color){ 226, 210, 160, 255 }, msg_alpha);
        draw_text_shadow(font, message, (Vector2){ x + pad + (wmax - mm.x)*0.5f, ty },
                         msg_size, mc);
    }

    return h;
}

float thud_draw_object_caption(Rectangle frame, const char *title,
                               const char *action, const char *message,
                               float msg_alpha, float title_alpha, float action_alpha)
{
    Rectangle box;
    thud_object_caption_rect(frame, title, action, message,
                             title_alpha, action_alpha, msg_alpha, &box);

    return thud_draw_object_caption_at(box, title, action, message,
                                       msg_alpha, title_alpha, action_alpha);
}
```
