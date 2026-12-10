# Карта кода

> **Файл собран автоматически** (`make map`). Правки перезапишутся —
> меняй исходники, а не этот файл. Устарела карта или нет — скажет
> `make map-check`.

Отвечает на вопрос «куда смотреть», и только на него. «Почему так» —
в шапках модулей и в [design.md](design.md), «что дальше» — в
[next-session.md](next-session.md).

Объём: **22687** строк кода (`src/*.c`), **4675** строк в заголовках, **8827** строк тестов.

---

## 1. Модули

| модуль | строк | назначение | зависит от |
|---|---:|---|---|
| `main` | 74 | main.c — точка входа: открыть движок, крутить цикл, закрыть | `t_engine`, `t_log` |
| `t_asset` | 294 | пайплайн ассетов: меш отдельно, текстура отдельно | `t_log`, `t_render`, `t_math` |
| `t_audio` | 1176 | звук: синтез в памяти, без чужих сэмплов | `t_sndmap`, `t_log` |
| `t_boot` | 746 | загрузка и остановка движка: конфиг, окно, мир, звук | `t_engine`, `t_log` |
| `t_cctv` | 237 | «лицо как на камере»: экранный квадрат с пикселями | `t_log` |
| `t_char` | 434 | окно персонажа: «карточка» в том же стиле, что сумка | `t_hud`, `t_log` |
| `t_config` | 330 | настройки движка, читаются из config.ini | `t_math` |
| `t_death` | 22 | что происходит в МОМЕНТ смерти игрока | `t_log` |
| `t_demo_bridge` | 173 | мостик автопрогона (make demo), см. src/t_demo.h | `t_engine`, `t_demo`, `t_log` |
| `t_dialog` | 779 | диалоги с NPC | `t_hud`, `t_log` |
| `t_engine` | 932 | данные движка (TEngine) и то, что нужно не только main.c | `t_log`, `t_hud` |
| `t_eye` | 312 | что видит игрок ПРЯМО СЕЙЧАС (отладка глазами, F10) | `t_hud` |
| `t_frame` | 697 | 2D-рамка выделения объекта в прицеле | `t_npc`, `t_hud` |
| `t_health` | 431 | здоровье, раны и заражение | `t_hud`, `t_log` |
| `t_herb` | 705 | трава: крест из двух плоскостей, свой шейдер, свои тайлы | `t_log`, `t_mesh`, `t_math` |
| `t_hud` | 1417 | экранный интерфейс: отладка, подсказки, консоль | `t_ui`, `t_log` |
| `t_input` | 662 | ввод игрока: клавиши, мышь, свободная камера, снимок | `t_engine`, `t_log`, `t_hud` |
| `t_interact` | 1181 | объекты, с которыми можно взаимодействовать | `t_npc`, `t_math`, `t_log` |
| `t_interdraw` | 363 | пиксели объектов, HUD, летящие предметы и слайдеры | `t_interact`, `t_frame`, `t_hud`, `t_herb`, `t_math` |
| `t_intertext` | 369 | что написать на рамке и в панели: подписи, причины, тон | `t_interact` |
| `t_interupdate` | 690 | кадр взаимодействия: рост, пружина рамки, удержание | `t_interact`, `t_math`, `t_log` |
| `t_invdata` | 248 | таблица предметов и рецептов (данные, без окна) | `t_inventory`, `t_log` |
| `t_inventory` | 309 | сумка: отдельное окно «как в Windows 95, но мрачное» | `t_log` |
| `t_invui` | 1567 | окно сумки: открытие, мышь, меню, вопрос о количестве, отрисовка | `t_inventory`, `t_health`, `t_hud`, `t_ui`, `t_uistate`, `t_log` |
| `t_jason` | 437 | маленький JSON-парсер для сцен и сохранений | — |
| `t_level` | 220 | карта уровня (сетка клеток) | `t_log` |
| `t_log` | 171 | маленький логгер | — |
| `t_math` | 123 | мелкая математика: сглаживание, шум, ГСЧ | — |
| `t_mesh` | 211 | свой загрузчик статических мешей в GPU | `t_log` |
| `t_mine` | 97 | добыча руды: кирка, удары, что выпадает | — |
| `t_npc` | 1665 | люди в мире: травница, торговец | `t_log`, `t_math`, `t_render` |
| `t_player` | 218 | игрок от первого лица: движение, столкновения, покачивание | `t_math` |
| `t_props` | 105 | чтение assets/level1.props (список моделей в сцене) | `t_log`, `t_math` |
| `t_qmap` | 693 | чтение карт TrenchBroom (формат Quake .map) | `t_log` |
| `t_quest` | 163 | задания («принеси три пучка травы») | `t_log` |
| `t_render` | 159 | свет, туман, шейдер мира | `t_log` |
| `t_save` | 115 | сохранение позиции игрока (простой JSON) | `t_jason`, `t_log` |
| `t_shaders` | 277 | GLSL-исходники, вшитые в бинарь | `t_common` |
| `t_sndmap` | 402 | карта звуков: роль в игре → файлы на диске | `t_log` |
| `t_textures` | 713 | процедурные текстуры и загрузка своих | `t_math`, `t_log` |
| `t_trade` | 626 | торговля: прилавок, покупка, продажа | `t_hud`, `t_log` |
| `t_ui` | 487 | виджеты в духе Windows 95, но мрачные | `t_hud`, `t_log` |
| `t_uistate` | 193 | где на экране стоят окна (запоминается между запусками) | `t_jason`, `t_log` |
| `t_world` | 1464 | геометрия уровня: стены, пол, потолок, факелы | `t_math`, `t_log` |

## 2. Публичный API

Только объявления из `.h` — по ним видно, что модуль умеет, не читая
реализацию. Номер строки — в заголовке.

### `t_asset.h` — пайплайн ассетов: меш отдельно, текстура отдельно

```c
void tasset_init(TAssetSet *set, const char *asset_dir);   // t_asset.h:57
bool tasset_add_prop(TAssetSet *set, const char *mesh_file, const char *texture_file, Vector3 position, float scale, float yaw);   // t_asset.h:62
void tasset_update(TAssetSet *set, float dt);   // t_asset.h:66
Matrix tasset_prop_matrix(const TProp *p);   // t_asset.h:71
void tasset_draw(const TAssetSet *set);   // t_asset.h:73
Texture2D tasset_placeholder_texture(void);   // t_asset.h:77
void tasset_shutdown(TAssetSet *set);   // t_asset.h:79
```

### `t_audio.h` — звук: синтез в памяти, без чужих сэмплов

```c
bool taudio_init(TAudio *a, const char *assets_dir);   // t_audio.h:79
void taudio_shutdown(TAudio *a);   // t_audio.h:81
void taudio_play(TAudio *a, TSoundId id, float pitch);   // t_audio.h:84
void taudio_step(TAudio *a, float speed01);   // t_audio.h:87
int taudio_step_foreign(TAudio *a, float speed01);   // t_audio.h:95
void taudio_start_hum(TAudio *a);   // t_audio.h:98
int taudio_load_pack(TAudio *a, const char *assets_dir, const char *pack);   // t_audio.h:104
int taudio_collect_steps(const TAudio *a, const char **names, int max);   // t_audio.h:114
bool taudio_play_role(TAudio *a, const char *role, float pitch, float volume, const char *folder);   // t_audio.h:125
const char *taudio_last_role_key(void);   // t_audio.h:131
bool taudio_role_rotates(const char *role);   // t_audio.h:135
bool taudio_has_role(const TAudio *a, const char *role, const char *folder);   // t_audio.h:139
void taudio_forget_disk_sounds(void);   // t_audio.h:144
bool taudio_play_named(TAudio *a, const char *name, float pitch, float volume);   // t_audio.h:147
bool taudio_has_named(const TAudio *a, const char *name);   // t_audio.h:150
bool taudio_play_named_loop(TAudio *a, const char *name, float volume);   // t_audio.h:154
void taudio_stop_named_loop(TAudio *a);   // t_audio.h:155
void taudio_update(TAudio *a);   // t_audio.h:156
int taudio_pack_count(const TAudio *a);   // t_audio.h:159
const char *taudio_pack_name(const TAudio *a);   // t_audio.h:160
```

### `t_cctv.h` — «лицо как на камере»: экранный квадрат с пикселями

```c
void tcctv_init(TCctv *c);   // t_cctv.h:84
void tcctv_shutdown(TCctv *c);   // t_cctv.h:85
Rectangle tcctv_box_for(Vector3 head_world, float head_height, Camera3D cam, int screen_w, int screen_h);   // t_cctv.h:89
bool tcctv_capture_begin(TCctv *c);   // t_cctv.h:100
void tcctv_capture_end(TCctv *c);   // t_cctv.h:101
Rectangle tcctv_region_for(const TCctv *c, Rectangle box);   // t_cctv.h:105
void tcctv_set_rect(TCctv *c, Rectangle box, int target_index, const char *name, float dt);   // t_cctv.h:108
float tcctv_source_inset(void);   // t_cctv.h:113
void tcctv_draw(const TCctv *c);   // t_cctv.h:115
```

### `t_char.h` — окно персонажа: «карточка» в том же стиле, что сумка

```c
void tchar_init(TChar *ch);   // t_char.h:109
void tchar_open(TChar *ch);   // t_char.h:110
void tchar_close(TChar *ch);   // t_char.h:111
void tchar_toggle(TChar *ch);   // t_char.h:112
void tchar_center_window(TChar *ch);   // t_char.h:113
Rectangle tchar_window_rect(TChar *ch);   // t_char.h:114
int tchar_build_rows(const TCharInfo *info, TCharRow *out, int max);   // t_char.h:119
float tchar_health_fill(int health, int health_max);   // t_char.h:123
Color tchar_health_color(float fill);   // t_char.h:127
Color tchar_infection_color(float infection);   // t_char.h:128
void tchar_update(TChar *ch, float dt);   // t_char.h:130
void tchar_draw(TChar *ch, const TCharInfo *info);   // t_char.h:133
bool tchar_input(TChar *ch, TCharInfo *info);   // t_char.h:134
```

### `t_common.h` — общие включает/типы для всего движка

_(только типы и константы)_

### `t_config.h` — настройки движка, читаются из config.ini

```c
void tconfig_set_defaults(TConfig *cfg);   // t_config.h:51
bool tconfig_load(TConfig *cfg, const char *path);   // t_config.h:55
bool tconfig_apply_line(TConfig *cfg, const char *line);   // t_config.h:58
int tconfig_write_template(char *buf, int cap);   // t_config.h:62
void tconfig_sanitize(TConfig *cfg);   // t_config.h:65
```

### `t_death.h` — что происходит в МОМЕНТ смерти игрока

_(только типы и константы)_

### `t_demo.h` — мостик из автопрогона в движок (только для сборки make demo)

```c
TDemo *tdemo_create(void);   // t_demo.h:24
void tdemo_destroy(TDemo *d);   // t_demo.h:25
void tdemo_place(TDemo *d, Vector3 feet, float yaw, float pitch);   // t_demo.h:28
const TInterObject *tdemo_find(TDemo *d, const char *what);   // t_demo.h:32
bool tdemo_aim_at(TDemo *d, const char *what, float dist);   // t_demo.h:36
void tdemo_frame(TDemo *d);   // t_demo.h:39
void tdemo_press_e(TDemo *d);   // t_demo.h:42
const TInterObject *tdemo_focused(TDemo *d);   // t_demo.h:45
bool tdemo_cctv_visible(TDemo *d);   // t_demo.h:46
bool tdemo_frame_visible(TDemo *d);   // t_demo.h:47
float tdemo_frame_spring(TDemo *d);   // t_demo.h:48
int tdemo_npc_loaded(TDemo *d);   // t_demo.h:49
int tdemo_object_count(TDemo *d);   // t_demo.h:50
void tdemo_screenshot(TDemo *d, const char *path);   // t_demo.h:53
bool tdemo_can_screenshot(void);   // t_demo.h:58
```

### `t_dialog.h` — диалоги с NPC

```c
void tdialog_init(TDialogState *st);   // t_dialog.h:109
bool tdialog_load(TDialogBank *bank, const char *path, char *err, int errcap);   // t_dialog.h:134
bool tdialog_open(TDialogState *st, const TDialogBank *bank, const char *npc_name, const char *first_page);   // t_dialog.h:137
bool tdialog_open_for(TDialogState *st, const TDialogBank *bank, const char *owner, const char *npc_name, const char *first_page);   // t_dialog.h:142
bool tdialog_choose(TDialogState *st, int number, TQuests *quests, TInteract *bag, char *msg, int msgcap);   // t_dialog.h:147
bool tdialog_advance(TDialogState *st, TQuests *quests, TInteract *bag, char *msg, int msgcap);   // t_dialog.h:151
void tdialog_close(TDialogState *st);   // t_dialog.h:154
int tdialog_visible_choices(const TDialogState *st, const TQuests *quests);   // t_dialog.h:157
const char *tdialog_npc_display(const TDialogBank *bank, const char *id);   // t_dialog.h:160
const char *tdialog_greeting(const TDialogBank *bank, const char *owner, const char *first_page, char *out, int out_cap);   // t_dialog.h:172
void tdialog_draw(const TDialogState *st, const TQuests *quests, const TQuest *tracked);   // t_dialog.h:178
void tdialog_layout(int sw, int sh, const char *text, int visible_choices, TDialogLayout *out);   // t_dialog.h:192
int tdialog_choice_at(const TDialogLayout *L, Vector2 mouse);   // t_dialog.h:198
int tdialog_hit(const TDialogState *st, const TQuests *quests, int sw, int sh, Vector2 mouse);   // t_dialog.h:203
```

### `t_engine.h` — данные движка (TEngine) и то, что нужно не только main.c

```c
float engine_day_light(float frac);   // t_engine.h:56
float engine_day_fraction(float play_time);   // t_engine.h:57
bool engine_init(TEngine *e);   // t_engine.h:135
void engine_shutdown(TEngine *e);   // t_engine.h:136
void engine_frame(TEngine *e);   // t_engine.h:139
void engine_handle_input(TEngine *e);   // t_engine.h:143
void engine_update_freecam(TEngine *e, float dt);   // t_engine.h:144
void engine_update_cursor_mode(TEngine *e);   // t_engine.h:145
const char *npc_first_step(const TEngine *e, const char *dialog_id);   // t_engine.h:146
bool play_role(TAudio *a, const char *role, float pitch, float volume);   // t_engine.h:147
```

### `t_eye.h` — что видит игрок ПРЯМО СЕЙЧАС (отладка глазами, F10)

```c
void teye_init(void);   // t_eye.h:99
void teye_capture(TEyeFrame *f, const TInteract *inter, const TCctv *cctv, const TNpcSet *npcs, Camera3D cam, int light_count);   // t_eye.h:103
void teye_draw(const TEyeFrame *f);   // t_eye.h:112
int teye_last_line_count(void);   // t_eye.h:115
```

### `t_frame.h` — 2D-рамка выделения объекта в прицеле

```c
float tframe_lock_arm(int corner, float lock);   // t_frame.h:43
float tframe_lock_sweep(float lock);   // t_frame.h:47
```

### `t_health.h` — здоровье, раны и заражение

```c
void thealth_init(THealth *h, float hp_max);   // t_health.h:70
void thealth_damage(THealth *h, float amount, int wounds_add);   // t_health.h:73
void thealth_cure(THealth *h, float keep_fraction);   // t_health.h:78
void thealth_heal(THealth *h, float amount);   // t_health.h:80
int thealth_bandage(THealth *h);   // t_health.h:84
bool thealth_needs_bandage(const THealth *h);   // t_health.h:87
bool thealth_has_wounds(const THealth *h);   // t_health.h:90
void thealth_update(THealth *h, float dt);   // t_health.h:93
float thealth_fraction(const THealth *h);   // t_health.h:96
float thealth_dirt_total(const THealth *h);   // t_health.h:97
void thealth_draw_bar(const THealth *h);   // t_health.h:102
void thealth_reputation(THealth *h, float delta);   // t_health.h:105
```

### `t_herb.h` — трава: крест из двух плоскостей, свой шейдер, свои тайлы

```c
void therb_shutdown(void);   // t_herb.h:23
void therb_set_texture(Texture2D tex, int segment);   // t_herb.h:27
void therb_set_variants(int count);   // t_herb.h:30
void therb_set_names(const char **names, int count);   // t_herb.h:34
int therb_variant_of_name(const char *name);   // t_herb.h:37
void therb_set_lighting(float ambient);   // t_herb.h:40
bool therb_mesh_ready(void);   // t_herb.h:44
int therb_mesh_triangles(void);   // t_herb.h:45
Matrix therb_matrix(Vector3 base, float w, float h, float sway_rad);   // t_herb.h:48
TPluckLook therb_pluck_look(float t);   // t_herb.h:61
void therb_draw_pluck_dust(const TInteract *in, Camera3D cam);   // t_herb.h:65
void therb_draw_pluck_scars(const TInteract *in, Camera3D cam);   // t_herb.h:69
void therb_set_item_sprites(Texture2D atlas, int herb_segment, int coin_segment);   // t_herb.h:72
Texture2D therb_item_texture(void);   // t_herb.h:73
int therb_item_segment(const char *item);   // t_herb.h:74
void therb_draw(const TInteract *in, float time);   // t_herb.h:78
```

### `t_hud.h` — экранный интерфейс: отладка, подсказки, консоль

```c
void thud_init(THud *hud);   // t_hud.h:26
void thud_loading_begin(const char *title);   // t_hud.h:40
void thud_loading_step(const char *what, float progress01);   // t_hud.h:41
void thud_loading_end(void);   // t_hud.h:42
void thud_shutdown(THud *hud);   // t_hud.h:43
void thud_message(THud *hud, const char *fmt, ...) T_PRINTF(2, 3);   // t_hud.h:45
void thud_log(THud *hud, const char *fmt, ...) T_PRINTF(2, 3);   // t_hud.h:46
void thud_update(THud *hud, float dt);   // t_hud.h:49
void thud_draw_action_prompt(const char *text);   // t_hud.h:53
void thud_draw_corner_frame(Rectangle r, Color color, float thick, float arm);   // t_hud.h:57
void thud_draw_corner_frame_arms(Rectangle r, Color color, float thick, const float arms[4]);   // t_hud.h:63
void thud_draw_corner_frame_tailed(Rectangle r, Color color, float thick, float arm, float tail);   // t_hud.h:72
void thud_draw_hold_progress(Rectangle r, float progress, Color color, float ui);   // t_hud.h:81
void thud_panel_rect(Rectangle frame, int lines, float row_h, float wide, TTargetPanel *out);   // t_hud.h:124
void thud_draw_target_panel(const TTargetPanel *p, const TPanelLine *lines, float alpha, float flow, float glitch);   // t_hud.h:129
void thud_draw_hidden_marker(Rectangle frame, float alpha, float flow);   // t_hud.h:135
Rectangle thud_atlas_tile(Texture2D atlas, int segment);   // t_hud.h:138
void thud_reset_item_sprites(void);   // t_hud.h:145
void thud_set_item_atlas(Texture2D atlas);   // t_hud.h:146
void thud_set_item_fallback(int herb_segment, int coin_segment);   // t_hud.h:147
void thud_set_item_sprite(const char *item_name, int segment);   // t_hud.h:148
Texture2D thud_item_atlas(void);   // t_hud.h:149
int thud_item_segment(const char *item_name);   // t_hud.h:150
void thud_object_caption_rect(Rectangle frame, const char *title, const char *action, const char *message, float title_alpha, float action_alpha, float msg_alpha, Rectangle *out);   // t_hud.h:169
float thud_draw_object_caption_at(Rectangle box, const char *title, const char *action, const char *message, float msg_alpha, float title_alpha, float action_alpha);   // t_hud.h:174
float thud_draw_object_caption(Rectangle frame, const char *title, const char *action, const char *message, float msg_alpha, float title_alpha, float action_alpha);   // t_hud.h:179
void thud_draw_anchored_message(const char *text, Vector2 anchor, float alpha);   // t_hud.h:184
bool thud_font_ready(void);   // t_hud.h:188
Font thud_font(void);   // t_hud.h:189
void thud_draw_text(const char *text, Vector2 pos, float size, Color color);   // t_hud.h:192
void draw_text_shadow(Font font, const char *text, Vector2 pos, float size, Color color);   // t_hud.h:197
void thud_draw_icon(THudIcon icon, Vector2 pos, float size, Color color);   // t_hud.h:211
void thud_draw_bag_panel(const char **lines, int count);   // t_hud.h:215
void thud_draw(THud *hud, const char *stats_text, bool paused);   // t_hud.h:218
```

### `t_interact.h` — объекты, с которыми можно взаимодействовать

```c
void tinter_init(TInteract *in);   // t_interact.h:466
int tinter_add(TInteract *in, TThingKind kind, Vector3 position, const char *item, int count);   // t_interact.h:469
void tinter_set_day(TInteract *in, int day, float day_time);   // t_interact.h:474
float tinter_scar_alpha(const TInterObject *o);   // t_interact.h:478
float tinter_regrow_grow(const TInterObject *o);   // t_interact.h:484
float tinter_hold_pull(const TInteract *in);   // t_interact.h:493
TThingKind tinter_focused_kind(const TInteract *in);   // t_interact.h:497
const TInterObject *tinter_focused(const TInteract *in);   // t_interact.h:500
void tinter_update(TInteract *in, Camera3D cam, float dt);   // t_interact.h:504
float tinter_reach_to_box(const struct TInterObject *o, Vector3 from);   // t_interact.h:508
bool tinter_use(TInteract *in, char *out_message, int cap);   // t_interact.h:511
int tinter_use_ex(TInteract *in, char *out_message, int cap, bool *out_ok, bool *out_deny);   // t_interact.h:516
void tinter_spawn_pickup(TInteract *in, const TInterObject *o, bool money);   // t_interact.h:520
float tinter_open_anim(const TInteract *in, int index);   // t_interact.h:523
void tinter_set_frame_message(TInteract *in, const char *text);   // t_interact.h:526
void tinter_press(TInteract *in);   // t_interact.h:533
int tinter_count(const TInteract *in, const char *item);   // t_interact.h:538
bool tinter_add_item(TInteract *in, const char *item, int count);   // t_interact.h:541
const char *tinter_prompt(const TInteract *in);   // t_interact.h:544
const char *tinter_kind_name(TThingKind kind);   // t_interact.h:547
float tinter_hold_time(TThingKind kind, bool used);   // t_interact.h:556
void tinter_frame_action_text(const TInterObject *o, char *out, int cap);   // t_interact.h:562
void tinter_frame_action_text_pick(const TInterObject *o, const TPick *pick, char *out, int cap);   // t_interact.h:565
void tinter_status_text(const TInterObject *o, TInterCover cover, char *out, int cap);   // t_interact.h:581
void tinter_status_text_pick(const TInterObject *o, TInterCover cover, const TPick *pick, char *out, int cap);   // t_interact.h:584
void tinter_response(const TInteract *in, float *out_scale, float *out_shift);   // t_interact.h:592
Color tinter_status_color(TInterCover cover, const TInterObject *o);   // t_interact.h:596
const char *tinter_mood_word(float reputation);   // t_interact.h:601
void tinter_distance_text(float meters, char *out, int cap);   // t_interact.h:606
float tinter_visible_fraction(Vector3 eye, Vector3 base, Vector3 target_v, const TLevel *lvl);   // t_interact.h:615
float tinter_visible_fraction_level(Vector3 eye, Vector3 base, Vector3 target_v);   // t_interact.h:621
TInterCover tinter_cover_of(float visible);   // t_interact.h:624
TInterCover tinter_cover_at(const TInteract *in, int index, Camera3D cam);   // t_interact.h:631
bool tinter_los_blocked(Vector3 eye, Vector3 target, const TLevel *lvl);   // t_interact.h:638
void tinter_set_level(const TLevel *lvl);   // t_interact.h:658
void tinter_set_world(const TWorld *world);   // t_interact.h:661
bool tinter_world_set(void);   // t_interact.h:667
void tinter_set_npc_line(TInteract *in, const char *text);   // t_interact.h:712
void tinter_start_pluck(TInteract *in, int idx);   // t_interact.h:717
int tinter_pluck_index(const TInteract *in);   // t_interact.h:720
float tinter_pluck_progress(const TInteract *in);   // t_interact.h:721
bool tinter_unavailable_reason(const TInterObject *o, char *out, int cap);   // t_interact.h:726
bool tinter_unavailable_reason_pick(const TInterObject *o, const TPick *pick, char *out, int cap);   // t_interact.h:732
void tinter_draw(const TInteract *in, Vector3 player_pos);   // t_interact.h:739
void tinter_people_update(TInteract *in, TNpcSet *set, Vector3 player_pos, float dt);   // t_interact.h:751
float tinter_face_angle(int index);   // t_interact.h:756
bool tinter_face_known(int index);   // t_interact.h:757
void tinter_draw_people(const TInteract *in, TNpcSet *set, Vector3 player_pos, float dt, Camera3D cam);   // t_interact.h:759
void tinter_draw_hud(const TInteract *in);   // t_interact.h:767
void tinter_set_npc_set(const TNpcSet *set);   // t_interact.h:776
const TNpcSet *tinter_npc_set(void);   // t_interact.h:781
int tinter_frame_target_index(const TInteract *in);   // t_interact.h:787
void tinter_draw_focus_frame(const TInteract *in, Camera3D cam);   // t_interact.h:794
void tinter_draw_pickup_fx(const TInteract *in, Camera3D cam);   // t_interact.h:797
void tinter_draw_sliders(const TInteract *in);   // t_interact.h:800
```

### `t_inventory.h` — сумка: отдельное окно «как в Windows 95, но мрачное»

```c
void tinv_init_defs(void);   // t_inventory.h:160
const TItemDef *tinv_def(const char *name);   // t_inventory.h:161
int tinv_def_count(void);   // t_inventory.h:165
const TItemDef *tinv_def_at(int index);   // t_inventory.h:166
bool tinv_file_slug(const char *name, char *out, int out_cap);   // t_inventory.h:170
int tinv_sell_price(const char *name);   // t_inventory.h:173
int tinv_buy_price(const char *name);   // t_inventory.h:176
const char *tinv_cat_name(TInvCategory cat);   // t_inventory.h:177
int tinv_recipe_count(void);   // t_inventory.h:179
const TRecipe *tinv_recipe(int index);   // t_inventory.h:180
const TRecipe *tinv_find_recipe(const char *a, const char *b);   // t_inventory.h:183
void tinv_init(TInventory *inv);   // t_inventory.h:186
int tinv_count(const TInventory *inv, const char *name);   // t_inventory.h:188
int tinv_count_group(const TInventory *inv, const char *name);   // t_inventory.h:192
bool tinv_consume_group(TInventory *inv, const char *name, int count);   // t_inventory.h:195
bool tinv_is_any_herb(const char *name);   // t_inventory.h:198
bool tinv_name_matches(const char *wanted, const char *have);   // t_inventory.h:201
int tinv_category_from_name(const char *name);   // t_inventory.h:204
bool tinv_add(TInventory *inv, const char *name, int delta);   // t_inventory.h:205
bool tinv_add_money(TInventory *inv, int delta);   // t_inventory.h:208
bool tinv_consume(TInventory *inv, const char *name, int count);   // t_inventory.h:210
void tinv_compact(TInventory *inv);   // t_inventory.h:211
int tinv_free_slots(const TInventory *inv);   // t_inventory.h:212
bool tinv_craft(TInventory *inv, const char *a, const char *b, char *out_result, int out_cap);   // t_inventory.h:216
void tinv_open(TInventory *inv);   // t_inventory.h:220
void tinv_close(TInventory *inv);   // t_inventory.h:221
bool tinv_use(TInventory *inv, int slot, struct THealth *health);   // t_inventory.h:229
bool tinv_input(TInventory *inv, struct THealth *health);   // t_inventory.h:231
TInvDescLayout tinv_desc_layout(const char *desc, const char *eff, bool has_meta, float screen_h);   // t_inventory.h:241
void tinv_draw(TInventory *inv);   // t_inventory.h:244
Rectangle tinv_window_rect(TInventory *inv);   // t_inventory.h:249
Rectangle tinv_close_rect(TInventory *inv);   // t_inventory.h:252
Rectangle tinv_title_rect(TInventory *inv);   // t_inventory.h:255
int tinv_take_sound(TInventory *inv);   // t_inventory.h:273
void tinv_toasts_update(TInventory *inv, float dt);   // t_inventory.h:278
void tinv_ask_drop(TInventory *inv, int slot);   // t_inventory.h:282
bool tinv_ask_is_open(const TInventory *inv);   // t_inventory.h:284
bool tinv_ask_confirm(TInventory *inv);   // t_inventory.h:286
void tinv_ask_cancel(TInventory *inv);   // t_inventory.h:288
Rectangle tinv_ask_rect(TInventory *inv);   // t_inventory.h:291
Rectangle tinv_ask_track(TInventory *inv);   // t_inventory.h:292
Rectangle tinv_ask_cancel_btn(TInventory *inv);   // t_inventory.h:294
int tinv_ask_value_at(TInventory *inv, float mouse_x);   // t_inventory.h:297
void tinv_ask_set_value(TInventory *inv, int value);   // t_inventory.h:299
int tinv_hit_slot(TInventory *inv, Vector2 point);   // t_inventory.h:301
Rectangle tinv_slot_rect(TInventory *inv, int slot);   // t_inventory.h:304
Rectangle tinv_money_rect(TInventory *inv);   // t_inventory.h:305
Rectangle tinv_trash_rect(TInventory *inv);   // t_inventory.h:306
void tinv_center_window(TInventory *inv);   // t_inventory.h:309
bool tinv_window_on_screen(TInventory *inv);   // t_inventory.h:313
bool tinv_swap_slots(TInventory *inv, int a, int b);   // t_inventory.h:317
bool tinv_drop_slot(TInventory *inv, int slot);   // t_inventory.h:320
```

### `t_jason.h` — маленький JSON-парсер для сцен и сохранений

```c
void tj_free(TJValue *v);   // t_jason.h:46
const TJValue *tj_get(const TJValue *obj, const char *key);   // t_jason.h:49
int tj_get_int(const TJValue *obj, const char *key, int def);   // t_jason.h:50
double tj_get_num(const TJValue *obj, const char *key, double def);   // t_jason.h:51
bool tj_get_bool(const TJValue *obj, const char *key, bool def);   // t_jason.h:52
const char *tj_get_str(const TJValue *obj, const char *key, const char *def);   // t_jason.h:53
const TJValue *tj_at(const TJValue *arr, int index);   // t_jason.h:55
int tj_count(const TJValue *v);   // t_jason.h:56
int tj_write(const TJValue *v, char *buf, int cap);   // t_jason.h:60
```

### `t_level.h` — карта уровня (сетка клеток)

```c
void tlevel_clear(TLevel *lvl, const char *name);   // t_level.h:45
bool tlevel_parse(TLevel *lvl, const char *text, int start_x, int start_y, char *err, int err_cap);   // t_level.h:49
int tlevel_to_text(const TLevel *lvl, char *buf, int cap);   // t_level.h:54
Vector3 tlevel_cell_to_world(int cx, int cy);   // t_level.h:58
void tlevel_world_to_cell(Vector3 pos, int *cx, int *cy);   // t_level.h:61
TCellType tlevel_cell(const TLevel *lvl, int cx, int cy);   // t_level.h:64
bool tlevel_is_walkable(const TLevel *lvl, int cx, int cy);   // t_level.h:66
```

### `t_log.h` — маленький логгер

```c
void tlog_open_file(const char *path);   // t_log.h:24
void tlog_close(void);   // t_log.h:25
void tlog_set_level(TLogLevel min_level);   // t_log.h:26
double tlog_ms_since_start(void);   // t_log.h:30
double tlog_mark(const char *what, double started_at_ms);   // t_log.h:37
void tlog_set_hud_sink(TLogSink sink);   // t_log.h:41
void tlog_msg(TLogLevel level, const char *fmt, ...) T_PRINTF(2, 3);   // t_log.h:43
```

### `t_math.h` — мелкая математика: сглаживание, шум, ГСЧ

```c
float tm_clamp01(float v);   // t_math.h:10
float tm_smoothstep(float edge0, float edge1, float x);   // t_math.h:11
float tm_lerp(float a, float b, float t);   // t_math.h:12
float tm_move_towards(float from, float to, float max_delta);   // t_math.h:13
float tm_wrap_angle(float a);   // t_math.h:14
void tm_rng_seed(TMRng *rng, uint32_t seed);   // t_math.h:20
float tm_rng_float(TMRng *rng);   // t_math.h:22
int tm_rng_int(TMRng *rng, int lo, int hi);   // t_math.h:24
float tm_noise2(float x, float y, uint32_t seed);   // t_math.h:28
float tm_fbm2(float x, float y, int octaves, uint32_t seed);   // t_math.h:29
```

### `t_mesh.h` — свой загрузчик статических мешей в GPU

```c
TMesh tmesh_upload(const float *positions, const float *uvs, const float *normals, const unsigned char *colors, int vertex_count, const unsigned short *indices, int index_count);   // t_mesh.h:50
void tmesh_draw(const TMesh *mesh, Material material, Matrix transform);   // t_mesh.h:56
void tmesh_unload(TMesh *mesh);   // t_mesh.h:58
void tmesh_set_colors(TMesh *mesh, const unsigned char *colors);   // t_mesh.h:61
```

### `t_mine.h` — добыча руды: кирка, удары, что выпадает

```c
void tmine_init(TMine *m);   // t_mine.h:70
void tpick_init(TPick *p);   // t_mine.h:71
TMineResult tmine_strike(TMine *m, TPick *pick);   // t_mine.h:84
int tmine_vein_left(const TMine *m);   // t_mine.h:87
bool tmine_can_mine(const TPick *pick);   // t_mine.h:90
int tmine_vein_text(const TMine *m, char *buf, int cap);   // t_mine.h:94
int tmine_pick_text(const TPick *pick, char *buf, int cap);   // t_mine.h:95
```

### `t_npc.h` — люди в мире: травница, торговец

```c
void tnpc_init(TNpcSet *set, const char *asset_dir, const Shader *world_shader);   // t_npc.h:164
void tnpc_update(TNpcSet *set, float dt);   // t_npc.h:167
int tnpc_play_activity(TNpcModel *m, TNpcActivity act);   // t_npc.h:177
TNpcActivity tnpc_activity_of_clip(const TNpcModel *m, int clip);   // t_npc.h:181
const TNpcModel *tnpc_role_model(const TNpcSet *set, const char *role_name);   // t_npc.h:184
const char *tnpc_role_from_id(const char *id);   // t_npc.h:188
void tnpc_draw(TNpcSet *set, const TNpcModel *role, Vector3 position, float yaw, Color cloth, Color skin, float head_yaw, const Camera3D *cam);   // t_npc.h:206
int tnpc_frame_id(void);   // t_npc.h:213
void tnpc_frame_next(void);   // t_npc.h:214
void tnpc_draw_ex(TNpcSet *set, const TNpcModel *role, Vector3 position, float yaw, Color cloth, Color skin, float head_yaw, const Camera3D *cam, int pose_frame);   // t_npc.h:222
Matrix tnpc_model_matrix(const TNpcModel *role, Vector3 position, float yaw);   // t_npc.h:231
float tnpc_body_height(const Mesh *meshes, int mesh_count, float fallback);   // t_npc.h:236
float tnpc_yaw_towards(Vector3 npc_pos, Vector3 player_pos);   // t_npc.h:241
float tnpc_neck_height(const Model *model);   // t_npc.h:248
int tnpc_find_head_bone(const Model *model);   // t_npc.h:253
int tnpc_head_vertices(const Mesh *meshes, int mesh_count, int head_bone, int bone_count, Vector3 *center, float *height);   // t_npc.h:259
float tnpc_body_turn(float head_yaw, float body_yaw);   // t_npc.h:269
Vector3 tnpc_head_pivot(const struct TNpcModel *m);   // t_npc.h:273
Vector3 tnpc_bone_world(const struct TNpcModel *m, int bone);   // t_npc.h:276
float tnpc_head_turn(float head_yaw, float body_yaw);   // t_npc.h:286
int tnpc_triangle_count(const TNpcSet *set);   // t_npc.h:290
int tnpc_loaded_count(const TNpcSet *set);   // t_npc.h:293
void tnpc_shutdown(TNpcSet *set);   // t_npc.h:295
```

### `t_player.h` — игрок от первого лица: движение, столкновения, покачивание

```c
void tplayer_init(TPlayer *p, Vector3 start, float yaw);   // t_player.h:37
void tplayer_set_eye_height(TPlayer *p, float h);   // t_player.h:38
Camera3D tplayer_camera(const TPlayer *p, float fov);   // t_player.h:41
void tplayer_look(TPlayer *p, float dx, float dy, float sensitivity, bool invert_y);   // t_player.h:44
void tplayer_update(TPlayer *p, TLevel *lvl, Vector2 move, bool run, float dt);   // t_player.h:48
void tplayer_update_with(TPlayer *p, TCollideFn collide, const void *ctx, Vector2 move, bool run, float dt);   // t_player.h:52
void tplayer_teleport(TPlayer *p, Vector3 pos, float yaw);   // t_player.h:56
bool tplayer_position_free(const TLevel *lvl, Vector3 pos, float radius);   // t_player.h:59
```

### `t_props.h` — чтение assets/level1.props (список моделей в сцене)

```c
int tprops_load(const char *path, TAssetSet *set);   // t_props.h:34
```

### `t_qmap.h` — чтение карт TrenchBroom (формат Quake .map)

```c
bool tqmap_parse(TQMap *out, char *text, char *err, int err_cap);   // t_qmap.h:89
bool tqmap_load(TQMap *out, const char *path, char *err, int err_cap);   // t_qmap.h:92
void tqmap_free(TQMap *map);   // t_qmap.h:95
int tqmap_brush_points(const TQBrush *brush, Vector3 *out_points);   // t_qmap.h:100
int tqmap_brush_triangle_count(const TQBrush *brush);   // t_qmap.h:104
int tqmap_brush_build(const TQBrush *brush, float *positions, float *normals, float *uvs, unsigned short *indices, int max_vertices, int max_indices, float tex_tile_meters);   // t_qmap.h:110
```

### `t_quest.h` — задания («принеси три пучка травы»)

```c
void tquests_init(TQuests *q);   // t_quest.h:56
TQuest *tquests_add(TQuests *q, const char *id, const char *title, const char *item, int need, const char *reward, int reward_count);   // t_quest.h:60
TQuest *tquests_find(TQuests *q, const char *id);   // t_quest.h:64
const TQuest *tquests_find_const(const TQuests *q, const char *id);   // t_quest.h:69
const char *tquests_state_name(TQuestState s);   // t_quest.h:70
int tquests_have(const TQuest *quest, const TInteract *bag);   // t_quest.h:73
bool tquests_start(TQuests *q, const char *id);   // t_quest.h:76
int tquests_refresh(TQuests *q, const TInteract *bag);   // t_quest.h:80
bool tquests_turn_in(TQuests *q, const char *id, TInteract *bag);   // t_quest.h:83
const TQuest *tquests_tracked(const TQuests *q);   // t_quest.h:86
```

### `t_render.h` — свет, туман, шейдер мира

```c
bool trend_init(TRenderState *rs);   // t_render.h:52
void trend_shutdown(TRenderState *rs);   // t_render.h:53
void trend_begin_frame(TRenderState *rs, Camera3D cam, Color fog_color, float fog_start, float fog_end, float ambient, float specular, float gamma, const TRLight *lights, int light_count);   // t_render.h:56
void trend_apply_mesh_matrices(Material *mat, Matrix matModel, Matrix mvp);   // t_render.h:70
void trend_set_capture(TRenderState *rs, bool on, Rectangle rect, float screen_w, float screen_h);   // t_render.h:77
void trend_release_material(Material *m);   // t_render.h:84
```

### `t_save.h` — сохранение позиции игрока (простой JSON)

```c
bool tsave_write(const char *path, const TSaveData *data);   // t_save.h:24
bool tsave_read(const char *path, TSaveData *data);   // t_save.h:25
bool tsave_mark_dead(const char *path);   // t_save.h:34
```

### `t_sndmap.h` — карта звуков: роль в игре → файлы на диске

```c
void tsnd_reset(void);   // t_sndmap.h:60
int tsnd_load(const char *assets_dir);   // t_sndmap.h:65
bool tsnd_add(const char *line);   // t_sndmap.h:72
int tsnd_count(void);   // t_sndmap.h:74
const TSndRule *tsnd_rule(int i);   // t_sndmap.h:75
int tsnd_index(const char *role);   // t_sndmap.h:78
int tsnd_role_of_path(const char *path);   // t_sndmap.h:82
int tsnd_fallback(int role);   // t_sndmap.h:86
int tsnd_describe(int role, char *buf, int cap);   // t_sndmap.h:90
```

### `t_textures.h` — процедурные текстуры и загрузка своих

```c
int tsprite_segment(const TSpriteBank *bank, Texture2D tex);   // t_textures.h:94
int tsprite_segment_by_name(const TSpriteBank *bank, const char *name);   // t_textures.h:98
Texture2D tsprite_get_named(TSpriteBank *bank, const char *name, const char *asset_dir, int *out_segment);   // t_textures.h:102
Texture2D tsprite_get(TSpriteBank *bank, const char *name, const char *asset_dir);   // t_textures.h:107
void tsprite_shutdown(TSpriteBank *bank);   // t_textures.h:110
void ttex_init(TTextureBank *bank, const char *asset_dir, bool hi_def);   // t_textures.h:125
void ttex_shutdown(TTextureBank *bank);   // t_textures.h:126
const char *ttex_which_file(const char *asset_dir, const char *name);   // t_textures.h:134
Texture2D ttex_get_by_name(TTextureBank *bank, const char *material, const char *asset_dir, bool hi_def);   // t_textures.h:141
```

### `t_trade.h` — торговля: прилавок, покупка, продажа

```c
void ttrade_init(TTrade *t, const char *title);   // t_trade.h:86
bool ttrade_add_stock(TTrade *t, const char *name, int count, int price);   // t_trade.h:87
int ttrade_stock_price(const TTrade *t, int index);   // t_trade.h:90
bool ttrade_buy(TTrade *t, TInventory *inv, int index);   // t_trade.h:92
bool ttrade_sell(TTrade *t, TInventory *inv, int slot);   // t_trade.h:93
void ttrade_set_restock_day(TTrade *t, int weekday);   // t_trade.h:97
bool ttrade_restock_if(TTrade *t, int weekday);   // t_trade.h:101
void ttrade_seed(TTrade *t, uint32_t seed);   // t_trade.h:106
bool ttrade_decay_day(TTrade *t, int weekday);   // t_trade.h:111
const TShopItem *ttrade_stock_at(const TTrade *t, int index);   // t_trade.h:114
void ttrade_open(TTrade *t);   // t_trade.h:116
void ttrade_close(TTrade *t);   // t_trade.h:117
void ttrade_layout(int sw, int sh, TTradeLayout *out);   // t_trade.h:130
bool ttrade_input(TTrade *t, TInventory *inv);   // t_trade.h:133
void ttrade_draw(TTrade *t, TInventory *inv);   // t_trade.h:134
```

### `t_ui.h` — виджеты в духе Windows 95, но мрачные

```c
const TUiTheme *tui_theme(void);   // t_ui.h:40
void tui_raised(Rectangle r);   // t_ui.h:44
void tui_sunken(Rectangle r);   // t_ui.h:46
void tui_border(Rectangle r, Color c);   // t_ui.h:48
void tui_text(const char *text, Vector2 pos, float size, Color color);   // t_ui.h:51
void tui_text_center(const char *text, Rectangle r, float size, Color color);   // t_ui.h:52
float tui_text_width(const char *text, float size);   // t_ui.h:53
void tui_text_embossed(const char *text, Vector2 pos, float size, Color color);   // t_ui.h:57
TUiTextFit tui_measure_wrapped(const char *text, float size, float gap, float max_w);   // t_ui.h:73
float tui_text_wrapped(const char *text, Vector2 pos, float size, float gap, float max_w, Color color, int max_lines);   // t_ui.h:77
TUiButtonState tui_button_state(Rectangle r, Vector2 mouse, bool enabled, bool mouse_down);   // t_ui.h:94
void tui_button(Rectangle r, const char *label, TUiButtonState state, float size);   // t_ui.h:99
Rectangle tui_tooltip_layout(Vector2 anchor, float width, float height, int sw, int sh);   // t_ui.h:108
void tui_tooltip(Rectangle r);   // t_ui.h:113
TUiWindow tui_window(Rectangle frame, const char *title, bool close_box);   // t_ui.h:126
TUiWindow tui_window_layout(Rectangle frame, bool close_box);   // t_ui.h:136
bool tui_close_clicked(TUiWindow w);   // t_ui.h:139
void tui_close_hover(TUiWindow w);   // t_ui.h:142
```

### `t_uistate.h` — где на экране стоят окна (запоминается между запусками)

```c
void tuistate_init(TUiState *st);   // t_uistate.h:37
bool tuistate_load(TUiState *st, const char *path);   // t_uistate.h:41
bool tuistate_save(const TUiState *st, const char *path);   // t_uistate.h:42
void tuistate_set(TUiState *st, int which, float x, float y);   // t_uistate.h:45
bool tuistate_get(const TUiState *st, int which, float *x, float *y);   // t_uistate.h:47
bool tuistate_parse(TUiState *st, const char *text);   // t_uistate.h:50
int tuistate_format(const TUiState *st, char *buf, int cap);   // t_uistate.h:51
TUiState *tuistate(void);   // t_uistate.h:55
```

### `t_world.h` — геометрия уровня: стены, пол, потолок, факелы

```c
void tworld_set_texture_scale(float meters);   // t_world.h:76
bool tworld_build(TWorld *world, const TLevel *lvl, const TTextureBank *bank, TRenderState *rs);   // t_world.h:78
bool tworld_build_from_map(TWorld *world, const TQMap *map, const TTextureBank *bank, TRenderState *rs, const char *asset_dir, bool hi_def, Vector3 *start_pos, float *start_yaw);   // t_world.h:85
void tworld_update(TWorld *world, float dt);   // t_world.h:91
int tworld_collect_lights(const TWorld *world, Camera3D cam, TRLight *out, int max);   // t_world.h:94
void tworld_draw(const TWorld *world);   // t_world.h:97
void tworld_draw_torches(const TWorld *world, Camera3D cam, const TTextureBank *bank);   // t_world.h:100
int tworld_collect_occluders(const TWorld *world, BoundingBox *out, int max);   // t_world.h:104
void tworld_shadow_reset(void);   // t_world.h:109
void tworld_shadow_free(void);   // t_world.h:110
void tworld_update_shadows(TWorld *world, const TRLight *lights, int light_count);   // t_world.h:114
bool tworld_point_free(const TWorld *world, Vector3 pos, float radius);   // t_world.h:118
int tworld_culled_faces(void);   // t_world.h:126
bool tworld_segment_blocked(const TWorld *world, Vector3 from, Vector3 to);   // t_world.h:140
bool tworld_body_contains(const TSolid *solid, Vector3 p, float margin);   // t_world.h:145
void tworld_shutdown(TWorld *world);   // t_world.h:147
```

## 3. Тесты

Проверки разъехались по `tests/test_*.c` (один файл — один блок),
запускает их `tests/run_tests.c`. Всего проверок: **1659**.

Разделы идут в том же порядке, что и в консоли: провал печатается
`[метка]`, поэтому ищи метку из вывода, а строку — в своём файле.

| метка в консоли | функция | файл | строки | проверок |
|---|---|---|---|---:|
| `[математика]` | `test_math()` | `tests/test_core.c` | 10–64 | 5 |
| `[уровень]` | `test_level()` | `tests/test_core.c` | 67–136 | 23 |
| `[конфиг]` | `test_config()` | `tests/test_core.c` | 139–237 | 32 |
| `[JSON]` | `test_json()` | `tests/test_core.c` | 240–309 | 21 |
| `[игрок]` | `test_player()` | `tests/test_core.c` | 312–375 | 13 |
| `[сохранение]` | `test_save()` | `tests/test_core.c` | 378–409 | 6 |
| `[список моделей]` | `test_props()` | `tests/test_core.c` | 412–450 | 13 |
| `[геометрия мира]` | `test_world_geometry()` | `tests/test_core.c` | 456–594 | 21 |
| `[карты TrenchBroom]` | `test_qmap()` | `tests/test_map.c` | 10–273 | 31 |
| `[шейдеры]` | `test_shaders()` | `tests/test_core.c` | 597–647 | 11 |
| `[камера: пиксели лица]` | `test_cctv()` | `tests/test_cctv.c` | 10–476 | 76 |
| `[взаимодействие]` | `test_interact()` | `tests/test_interact.c` | 10–1002 | 187 |
| `[задания]` | `test_quests()` | `tests/test_story.c` | 10–71 | 23 |
| `[диалоги]` | `test_dialogs()` | `tests/test_story.c` | 74–335 | 73 |
| `[файл диалогов]` | `test_dialogs_file()` | `tests/test_story.c` | 342–408 | 4 |
| `[сумка]` | `test_inventory()` | `tests/test_items.c` | 10–104 | 40 |
| `[здоровье и раны]` | `test_health()` | `tests/test_items.c` | 107–203 | 30 |
| `[крафт]` | `test_craft()` | `tests/test_items.c` | 206–360 | 49 |
| `[травы скопом: квест не ломается]` | `test_groups()` | `tests/test_items.c` | 363–440 | 21 |
| `[торговля]` | `test_trade()` | `tests/test_items.c` | 443–606 | 62 |
| `[звук]` | `test_audio()` | `tests/test_audio.c` | 10–2132 | 421 |
| `[шаги: набор вариантов]` | `test_audio_step_set()` | `tests/test_sndmap.c` | 542–680 | 19 |
| `[карта звуков: роль → файл]` | `test_sndmap()` | `tests/test_sndmap.c` | 15–432 | 78 |
| `[добыча: кирка и жила]` | `test_mine()` | `tests/test_mine.c` | 13–193 | 40 |
| `[добыча через рамку: E по жиле]` | `test_mine_interact()` | `tests/test_mine.c` | 199–372 | 52 |
| `[карта: до каждой вещи можно дойти]` | `test_map_reachable()` | `tests/test_map.c` | 293–564 | 10 |
| `[окно персонажа: карточка]` | `test_char_window()` | `tests/test_char.c` | 16–237 | 44 |
| `[свои текстуры: custom/ важнее]` | `test_textures_custom()` | `tests/test_sndmap.c` | 440–535 | 15 |
| `[смерть: ввод заблокирован]` | `test_death_locks_world()` | `tests/test_frame.c` | 9–211 | 47 |
| `[рамка: панель и укрытие]` | `test_frame_panel()` | `tests/test_frame.c` | 228–1118 | 130 |
| `[рамка: захват цели]` | `test_frame_lock()` | `tests/test_frame.c` | 1134–1220 | 19 |
| `[интерфейс: геометрия окна 95-й]` | `test_ui_window()` | `tests/test_ui.c` | 23–78 | 18 |
| `[интерфейс: кнопка 95-й]` | `test_ui_button()` | `tests/test_ui.c` | 140–159 | 6 |
| `[интерфейс: подсказка у курсора]` | `test_ui_tooltip()` | `tests/test_ui.c` | 85–132 | 18 |
| `[движок: запуск и кадры]` | `test_engine_boot()` | `tests/test_boot.c` | 9–16 | 1 |

Самый большой раздел — `[звук]` (421 проверок).

## 4. Шейдеры (`src/t_shaders.c`)

| константа | вид | строка |
|---|---|---:|
| `TR_WORLD_VS` | вершинный | 16 |
| `TR_WORLD_FS` | фрагментный | 86 |
| `TR_SPRITE_VS` | вершинный | 210 |
| `TR_SPRITE_FS` | фрагментный | 229 |

GLSL — только ASCII. Кириллица в шейдере превращается в чёрный экран
без сообщения; это проверяет `test_shaders()`.

## 5. Данные

| что | файлов | вес | где |
|---|---:|---:|---|
| модели | 2 | 3.1 МБ | `assets/models/` |
| текстуры | 33 | 153 КБ | `assets/textures/` |
| спрайты-листы | 7 | 23 КБ | `assets/textures/` |
| карты | 2 | 22 КБ | `assets/levels/` |
| списки моделей | 1 | 2 КБ | `assets/` |
| диалоги | 1 | 8 КБ | `assets/dialogs/` |
| шрифты | 2 | 339 КБ | `assets/fonts/` |
| звук | 5563 | 954.0 МБ | `assets/audio/custom/` |

Уровень — `assets/levels/level1.map` (TrenchBroom), запасной —
`level1.txt`. Список моделей в сцене — `assets/level1.props`.
Настройки — `config.ini` (ключи и значения по умолчанию — в
`src/t_config.c`, `tconfig_set_defaults`).
