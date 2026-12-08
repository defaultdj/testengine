// =============================================================================
//  t_herb.c — трава: крест из двух плоскостей, свой шейдер, свои тайлы
// =============================================================================
//  Вынесено из t_interact.c: там уже было всё — прицел, действие по E, сумка,
//  рамка, подписи. Трава — отдельная тема (сетка, атлас, покачивание) и
//  отдельный проход отрисовки, поэтому ей место в своём файле.
//
//  Логика не изменилась ни на строку: те же функции, те же числа, те же
//  грабли, которые уже были пройдены (см. ниже).
// =============================================================================
#include "t_herb.h"
#include "t_log.h"
#include "t_mesh.h"   // сетка куста — настоящий TMesh, как у стен
#include "t_math.h"
#include "rlgl.h"

extern const char *TR_SPRITE_VS;
extern const char *TR_SPRITE_FS;

// -----------------------------------------------------------------------------
//  Сетка куста и тайлы атласа
// -----------------------------------------------------------------------------
//  ПЕРВАЯ ВЕРСИЯ ДАЛА БЕЛЫЕ ЛОМАНЫЕ ПРОСТЫНИ НА ЭКРАНЕ. Причина: крест
//  рисовался «немедленным режимом» rlgl (rlBegin/rlVertex3f) без единой
//  матрицы и без правильных атрибутов — шейдер получал чужие данные, а
//  matModel вообще не применялся. Поэтому теперь трава — обычный TMesh,
//  как стены: фиксированная сетка + матрица модели. Никакой магии.
//
//  Ещё две беды, которые пришлось разобрать:
//
//  * «С одной стороны видно, с другой нет» — шейдер мира берёт затенение из
//    альфы ВЕРШИН (255 = свет). У плоскостей она была 0, свет умножался на
//    ноль. У травы свой простой шейдер: alpha = просто alpha.
//  * «Куст сзади закрывал куст спереди» — прозрачные пиксели писали в
//    буфер глубины. Теперь они отбрасываются (discard) в шейдере.
// -----------------------------------------------------------------------------
static Texture2D g_herb_atlas;
static int       g_herb_segment;
static bool      g_herb_tex_ready;

static Shader   g_herb_shader;
static bool     g_herb_shader_ready;
static Material g_herb_material;

static TMesh    g_herb_mesh;          // сетка 1x1 при y=0, низ на земле
static bool     g_herb_mesh_ready;

static int g_loc_herb_atlas = -1;
static int g_loc_herb_segment = -1;
static int g_loc_herb_ambient = -1;
static int g_loc_herb_alpha_cut = -1;
static int g_loc_herb_cell = -1;
static int g_loc_herb_cols = -1;
static int g_pluck_alpha_loc = -1;

static float g_herb_ambient = 0.55f;
static float g_herb_alpha_cut = 0.35f;

static int g_item_herb_seg = 0;   // тайл атласа для «пучка травы»
static int g_item_coin_seg = 0;   // тайл атласа для монет

// Спрайт предмета для полёта и для сумки: пучок травы / монета.
// Текстура та же, что у травы (атлас), поэтому лишних загрузок нет.
void therb_set_item_sprites(Texture2D atlas, int herb_segment, int coin_segment)
{
    g_herb_atlas = atlas;
    g_item_herb_seg = herb_segment;
    g_item_coin_seg = coin_segment;
}

Texture2D therb_item_texture(void) { return g_herb_atlas; }

// Какой тайл атласа рисовать для предмета с таким именем.
int therb_item_segment(const char *item)
{
    if (!item || !item[0]) return g_item_herb_seg;

    if (strstr(item, "монет") || strstr(item, "деньг")) return g_item_coin_seg;

    return g_item_herb_seg;
}

// Каждому виду травы — свой тайл атласа.
//
// Сначала вид выбирался по сумме букв названия (хеш % 6). Беда в том, что
// кириллица в UTF-8 даёт мало остатков: «трава», «крапива» и «белладонна»
// попадали в ОДИН тайл, а «полынь» с «мухомором» — в два других. В игре это
// и выглядело как «ты сломал траву, все кусты одинаковые».
//
// Теперь таблица «название травы -> номер её картинки» приходит из main.c,
// где известен порядок загрузки sprite_herb_1..6. Хеш остаётся запасным
// путём для незнакомых названий.
#define TINTER_HERB_NAMES 8

static int  g_herb_variants = 1;
static char g_herb_name[TINTER_HERB_NAMES][TSPRITE_NAME_MAX * 3];
static int  g_herb_name_count;

void therb_set_variants(int count)
{
    g_herb_variants = (count >= 1 && count <= TSPRITE_SEGMENTS_MAX) ? count : 1;
}

// Точное соответствие: names[i] — название травы, чья картинка лежит в
// тайле (первый_тайл_травы + i). Зовётся один раз из main.c после загрузки.
void therb_set_names(const char **names, int count)
{
    g_herb_name_count = 0;

    if (!names) return;

    if (count > TINTER_HERB_NAMES) count = TINTER_HERB_NAMES;

    for (int i = 0; i < count; i++)
    {
        if (!names[i] || !names[i][0]) continue;
        snprintf(g_herb_name[g_herb_name_count], sizeof(g_herb_name[0]),
                 "%s", names[i]);
        g_herb_name_count++;
    }
}

// Какая картинка у травы с таким названием. Вынесено из herb_variant_of,
// чтобы автотест мог проверить, что полынь, крапива и белладонна не
// слиплись в один тайл (именно это и случилось с хешем).
int therb_variant_of_name(const char *nm)
{
    if (g_herb_variants <= 1) return 0;
    if (!nm || !nm[0]) return 0;

    // 1) Точное имя из таблицы — самый надёжный путь.
    for (int i = 0; i < g_herb_name_count; i++)
        if (!strcmp(g_herb_name[i], nm) && i < g_herb_variants) return i;

    // 2) Незнакомая трава — раскидываем по хешу, как раньше.
    unsigned h = 0;
    for (const char *c = nm; *c; c++) h = h*131u + (unsigned char)*c;

    return (int)(h % (unsigned)g_herb_variants);
}

static int herb_variant_of(const TInterObject *o)
{
    return therb_variant_of_name(o->item[0] ? o->item : o->name);
}

// Сетка куста: КРЕСТ из двух плоскостей строго под 90°.
//
// До этого стояло три плоскости через 60° («звёздочка»). Выглядело это
// коряво: под углом 45° к обеим видно сразу три одинаковых силуэта со
// сдвигом, и куст превращается в мазню из наложенных картинок.
//
// Крест — то, как растительность делали в 2000-х: с любого угла видно ровно
// две картинки, они не наезжают друг на друга, а silhouette читается как
// объём. Дёшево (8 треугольников на куст), без прозрачной сортировки.
//
// Отличие от прежнего «просто креста»: вторая плоскость отражена по
// горизонтали и чуть темнее — иначе обе половины показывают одну и ту же
// картинку и видна симметрия.
static void herb_mesh_build(void)
{
    if (g_herb_mesh_ready) return;

    const float h = 0.5f;          // половина ширины плоскости
    const int   planes = 2;

    float pos[planes*4*3];
    float uv[planes*4*2];
    unsigned char col[planes*4*4];
    unsigned short idx[planes*4*3];
    int v = 0, i = 0;

    // КРЕСТ. Две ПЛОСКОСТИ, стоящие СТРОГО ВЕРТИКАЛЬНО, под 90° друг к другу.
    //
    // Угол 0° — плоскость в плоскости ZY (её ширина идёт вдоль Z),
    // угол 90° — плоскость в плоскости XY (ширина вдоль X).
    //
    // ВАЖНО, ГДЕ РАНЬШЕ БЫЛА ОШИБКА. Ширина плоскости считалась как
    // (cos a, 0, sin a). При a = 0 это (1, 0, 0) — нормально, плоскость
    // вертикальна. А при a = 45° это (0.707, 0, 0.707): низ идёт из угла
    // (-dx,0,-dz) в (dx,0,dz), то есть ПЛОСКОСТЬ ЛОЖИТСЯ НА 45° К ПОЛУ.
    // Трава и падала на бок «под 45 градусов» — ровно то, что на скриншоте.
    // Правильное направление ширины — (-sin a, 0, cos a): при a = 0 это
    // (0,0,1), при a = 90° это (-1,0,0). Оба раза Y у обеих нижних вершин
    // равен нулю, значит плоскость стоит вертикально.
    const float ang[2] = { 0.0f, 90.0f };

    for (int p = 0; p < planes; p++)
    {
        float a = ang[p] * 3.14159265f/180.0f;
        float dx = -sinf(a)*h;     // половина ширины вдоль плоскости
        float dz =  cosf(a)*h;     // (направление ширины, НЕ точка!)

        // Локальные оси плоскости: слева-направо и снизу-вверх.
        // Ширина идёт вдоль (dx, dz), высота — строго по Y. Ни одна нижняя
        // вершина не смещена вверх, поэтому куст стоит вертикально.
        //
        // ЗДЕСЬ БЫЛА ВТОРАЯ ПОЛОВИНА ТОЙ ЖЕ ОШИБКИ. Обход вершин идёт по
        // кругу: левый-низ, правый-низ, правый-верх, левый-верх. Значит по
        // КАЖДОЙ оси смещение идёт (-, +, +, -). У Z стояло (-, -, +, +):
        // два разных угла получались в одной точке, четырёхугольник
        // вырождался в отрезок, и плоскости не было видно вообще —
        // поэтому «второй половинки» и не было. При нулевом угле это ещё
        // совпадало (dz = 0), а при 90° пропадала вся вторая плоскость.
        float xs[4] = { -dx,  dx,  dx, -dx };
        float zs[4] = { -dz,  dz,  dz, -dz };
        float ys[4] = { 0.0f, 0.0f, 1.0f, 1.0f };

        int base = v;

        // Вторая плоскость чуть темнее. При одинаковой яркости две картинки
        // сливаются в одно плоское пятно — глаз не различает, какая ближе.
        unsigned char shade = (unsigned char)(p == 0 ? 255 : 232);

        for (int k = 0; k < 4; k++)
        {
            pos[v*3 + 0] = xs[k];
            pos[v*3 + 1] = ys[k];
            pos[v*3 + 2] = zs[k];

            // v=0 сверху картинки, v=1 у корней.
            // Вторую плоскость отражаем по горизонтали: иначе обе половины
            // креста показывают одну и ту же картинку и видна «симметрия».
            bool mirror = (p == 1);
            uv[v*2 + 0] = ((k == 1 || k == 2) ? 1.0f : 0.0f);
            if (mirror) uv[v*2 + 0] = 1.0f - uv[v*2 + 0];
            uv[v*2 + 1] = (k >= 2) ? 0.0f : 1.0f;

            col[v*4 + 0] = shade;
            col[v*4 + 1] = shade;
            col[v*4 + 2] = shade;
            col[v*4 + 3] = 255;

            v++;
        }

        // Обе стороны одной плоскости: куст виден с любой стороны.
        unsigned short tri[6]  = { (unsigned short)base,     (unsigned short)(base+1), (unsigned short)(base+2),
                                   (unsigned short)base,     (unsigned short)(base+2), (unsigned short)(base+3) };
        unsigned short tri2[6] = { (unsigned short)base,     (unsigned short)(base+2), (unsigned short)(base+1),
                                   (unsigned short)base,     (unsigned short)(base+3), (unsigned short)(base+2) };

        for (int k = 0; k < 6; k++) idx[i++] = tri[k];
        for (int k = 0; k < 6; k++) idx[i++] = tri2[k];
    }

    g_herb_mesh = tmesh_upload(pos, uv, NULL, col, v, idx, i);
    g_herb_mesh_ready = (g_herb_mesh.vao != 0);

    if (!g_herb_mesh_ready) TLOG_WARN("сетка травы не загрузилась");
}

void therb_set_texture(Texture2D tex, int segment)
{
    g_herb_atlas = tex;
    g_herb_segment = segment;
    g_herb_tex_ready = (tex.id > 0);

    // Один раз в лог — что именно пришло. Художнику это нужно без запуска
    // инструментов: «куст 44x44 на тайл 170» — значит исходник мелкий и на
    // экране будет мыло. Не ошибка, поэтому INFO, а не WARN.
    if (g_herb_tex_ready)
        TLOG_INFO("трава: атлас %dx%d, тайл %d, первый тайл травы %d",
                  (int)tex.width, (int)tex.height,
                  (int)TSPRITE_TILE, segment);

    if (!g_herb_tex_ready) return;

    if (!g_herb_shader_ready)
    {
        g_herb_shader = LoadShaderFromMemory(TR_SPRITE_VS, TR_SPRITE_FS);
        g_herb_shader_ready = (g_herb_shader.id > 0);

        if (g_herb_shader_ready)
        {
            g_loc_herb_atlas     = GetShaderLocation(g_herb_shader, "atlas");
            g_loc_herb_segment   = GetShaderLocation(g_herb_shader, "segment");
            g_loc_herb_ambient   = GetShaderLocation(g_herb_shader, "ambient");
            g_loc_herb_alpha_cut = GetShaderLocation(g_herb_shader, "alphaCut");
            g_loc_herb_cell      = GetShaderLocation(g_herb_shader, "atlasCell");
            g_loc_herb_cols      = GetShaderLocation(g_herb_shader, "atlasCols");
            g_pluck_alpha_loc    = GetShaderLocation(g_herb_shader, "pluckAlpha");

            g_herb_material = LoadMaterialDefault();
            g_herb_material.shader = g_herb_shader;
        }
        else
        {
            TLOG_WARN("шейдер травы не собрался — трава не рисуется");
        }
    }

    // Текстуру привязываем КАЖДЫЙ раз, а не только при первом создании
    // шейдера. Раньше эта строка лежала внутри if (!g_herb_shader_ready),
    // поэтому повторный therb_set_texture (перезагрузка атласа, тесты)
    // оставлял в материале старую — возможно, уже выгруженную — текстуру.
    if (g_herb_shader_ready && g_herb_material.maps)
    {
        g_herb_material.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
        g_herb_material.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    }

    herb_mesh_build();
}

// Какой атлас сейчас в материале травы. Нужно автотесту: проверить, что
// повторная установка текстуры действительно меняет то, чем трава рисуется.
Texture2D therb_texture(void)
{
    if (g_herb_material.maps)
        return g_herb_material.maps[MATERIAL_MAP_DIFFUSE].texture;

    return (Texture2D){ 0 };
}

// Освободить всё, что трава грузила сама: сетку креста, шейдер и материал.
//
//  Зачем отдельная функция: трава — единственный модуль, который грузит
//  шейдер и меш статически, без структуры-владельца. Без этого при выходе
//  оставались висеть VBO сетки, программа шейдера и массив карт материала
//  (в тестах это ловит ASan, в игре — просто «не красиво» в отчёте утечек).
void therb_shutdown(void)
{
    tmesh_unload(&g_herb_mesh);
    g_herb_mesh_ready = false;

    if (g_herb_material.maps) { free(g_herb_material.maps); g_herb_material.maps = NULL; }

    if (g_herb_shader_ready) UnloadShader(g_herb_shader);
    g_herb_shader = (Shader){ 0 };
    g_herb_shader_ready = false;

    g_herb_atlas = (Texture2D){ 0 };
    g_herb_tex_ready = false;
    g_herb_segment = 0;
}

// Для автотеста: сетка травы вообще создалась?
bool therb_mesh_ready(void) { return g_herb_mesh_ready; }
int  therb_mesh_triangles(void) { return g_herb_mesh.triangle_count; }

void therb_set_lighting(float ambient)
{
    g_herb_ambient = tm_clamp01(ambient);
}

// Матрица одного куста. Вынесена отдельно, чтобы автотест мог проверить:
// низ куста стоит ровно в точке объекта, верх — над ним. Ошибка в порядке
// умножения матриц уже один раз увела всю траву гулять по карте.
Matrix therb_matrix(Vector3 base, float w, float h, float sway_rad)
{
    return MatrixMultiply(MatrixScale(w, h, w),
             MatrixMultiply(MatrixRotateY(sway_rad),
               MatrixTranslate(base.x, base.y, base.z)));
}

// ---- Эффект срыва -----------------------------------------------------------
//
//  Что видит игрок за TINTER_PLUCK_SECONDS (0.55 с):
//
//   0.00–0.15  КУСТ ДЁРГАЕТСЯ ВНИЗ. Настоящая трава сначала упирается:
//              земля держит. Без этого рывка срыв читается как «исчез».
//   0.15–0.55  травинка ВЫХОДИТ: поднимается, наклоняется вбок и вверх
//              и растворяется (tanh-кривая: быстро в начале, мягко в конце).
//   всё время  куст РАСКАЧИВАЕТСЯ сильнее обычного — как будто его тянут.
//
//  Почему это делается матрицей, а не частицами: у травы уже есть меш и
//  свой шейдер, и «наклон» — это просто поворот вокруг точки на земле.
//  Частицы земли рисуются отдельно в therb_draw_pluck_dust.
TPluckLook therb_pluck_look(float t)
{
    TPluckLook r = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };

    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    //  РЫВОК (0.12 с): куст ВЫТЯГИВАЕТСЯ из земли. Первая версия его
    //  просаживала — «упирается, земля держит». По игре это читалось как
    //  «куст умер на месте», а не «его тянут»: рост вверх — это и есть
    //  направление тяги, и его требует сам жест (держать E).
    const float grip = 0.12f;

    if (t < grip)
    {
        float k = t/grip;                       // 0..1

        r.scale_y = 1.0f + 0.22f*sinf(k*3.14159f);   // тянется вверх
        r.lift    = 0.06f*sinf(k*3.14159f);           // корни уже поддались
        return r;
    }

    float u = (t - grip)/(1.0f - grip);          // 0..1 после рывка
    float e = tanhf(u*2.2f);                     // быстро тронулось, мягко встало

    //  После рывка куст не «сжимается обратно»: он уходит вверх и в сторону.
    //  Вытянутость плавно спадает, потому что дальше работает подъём, —
    //  иначе куст выглядел бы растянутой резинкой.
    r.scale_y = 1.0f + 0.22f*(1.0f - u);         // спад вытянутости
    r.lift    = 0.06f + 0.52f*e;                 // поднялся над землёй
    r.tilt    = 0.42f*e;                         // и наклонился вбок
    r.sway    = 0.30f*sinf(u*7.0f)*(1.0f - u);   // дрожь, гаснущая к концу
    r.alpha   = 1.0f - u*u*u;                    // растворяется, ближе к концу

    return r;
}

// Один куст: масштаб под размер объекта + покачивание вокруг Y.
//
//  pluck — прогресс эффекта срыва (0..1) или отрицательное, если этот куст
//  сейчас не срывают.
//
//  pull — насколько куст вытянут ЗАРЯДКОЙ (0..1, пока держат E): трава
//  выходит из земли постепенно, ещё до того, как её вырвали.
static void herb_draw_one(const TInterObject *o, float time, float pluck, float pull)
{
    if (!g_herb_mesh_ready || !g_herb_shader_ready) return;

    //  Сорванный куст не рисуется вовсе. Раньше он «сжимался до пенька»
    //  (grow = 0.2) — и на месте сорванной травы торчал крошечный спрайт,
    //  который ещё и ловился прицелом. Теперь там только еле заметная
    //  земля (therb_draw_pluck_scars), а сам куст исчезает.
    if (o->used && pluck <= 0.0f) return;

    //  Только что выросший куст выходит из земли: масштаб от поля роста.
    //  Без этого трава «щёлкала» в полный размер за спиной, и игрок видел
    //  готовый куст там, где секунду назад было пусто.
    float grow_k = 1.0f;

    if (pluck <= 0.0f)
    {
        grow_k = tinter_regrow_grow(o);
        if (grow_k <= 0.02f) return;             // ещё не показался
    }

    // Куст теперь занимает тайл целиком (раньше в тайле была лишь
    // четвертинка картинки), поэтому высоту плейна уменьшаем: иначе
    // кустик травы вырастает в человеческий рост.
    float h0 = o->size.y * 1.70f*grow_k;

    float w = o->size.x * 1.45f*grow_k;
    float h = h0;

    float sway = sinf(time*1.3f + o->base.x*0.7f) * 4.0f * 3.14159f/180.0f;

    // Эффект срыва поверх обычного покачивания.
    Vector3 base = o->base;
    float alpha = 1.0f;

    //  ЗАРЯДКА (держат E): куст выходит из земли, а не стоит и ждёт таймер.
    //  Растягиваем по высоте и приподнимаем — как будто его тянут вверх.
    //  Дрожь растёт вместе с натяжением: перед рывком трава «ходит ходуном».
    if (pull > 0.0f && !o->used)
    {
        h    *= 1.0f + 0.10f*pull;             // чуть вытянулся
        base.y += 0.16f*h0*pull;               // и вышел из земли
        sway += 0.05f*pull*sinf(time*34.0f);    // дрожь натяжения
    }

    if (pluck > 0.0f)
    {
        TPluckLook look = therb_pluck_look(pluck);

        // Подъём считается от НОРМАЛЬНОЙ высоты куста (h0), а не от уже
        // растянутой: иначе куст с вытянутым ry уезжал бы выше головы.
        h      = h0*look.scale_y;
        base.y = o->base.y + look.lift*h0;
        sway  += look.tilt + look.sway;
        alpha  = look.alpha;
    }

    // Альфа: шейдер травы уже умеет её — передаём через uniform, чтобы не
    // заводить второй материал ради 0.5 с.
    //
    //  ВАЖНО: шейдер должен быть включён ДО rlSetUniform. Раньше установка
    //  шла без rlEnableShader, и значение уходило в предыдущую программу —
    //  трава не исчезала вовсе (внешне «эффекта нет», а ошибки нет).
    if (g_pluck_alpha_loc != -1 && alpha < 0.999f)
    {
        rlEnableShader(g_herb_shader.id);
        rlSetUniform(g_pluck_alpha_loc, &alpha, SHADER_UNIFORM_FLOAT, 1);
        rlDisableShader();
    }

    // ВНИМАНИЕ НА ПОРЯДОК. В raymath MatrixMultiply(A, B) возвращает A*B,
    // а точка умножается справа: итог = A*B*v. Значит первым в списке идёт
    // то, что применяется ПОСЛЕДНИМ к вершине, то есть внешнее.
    //
    // Раньше было m = m*T, потом m = m*R, потом m = m*S — то есть
    // T*R*S: масштаб применялся к МИРОВЫМ координатам, и вместе с ним
    // поворот уводил куст по дуге вокруг начала координат. Отсюда «трава
    // ездит по полу» — она не качалась, а облетала центр карты.
    //
    // Правильно: масштаб в локальных осях, потом поворот, потом перенос.
    Matrix m = therb_matrix(base, w, h, sway);

    // Свой тайл для этого вида травы
    if (g_loc_herb_segment != -1)
    {
        int seg = g_herb_segment + herb_variant_of(o);
        if (seg >= TSPRITE_SEGMENTS_MAX) seg = g_herb_segment;

        rlEnableShader(g_herb_shader.id);
        rlSetUniform(g_loc_herb_segment, &seg, SHADER_UNIFORM_INT, 1);
    }

    tmesh_draw(&g_herb_mesh, g_herb_material, m);
}

// ---- Комья земли из-под сорванной травы -------------------------------------
//
//  Двенадцать точек, вылетающих из земли вниз и в стороны, с гравитацией.
//  Рисуются прямоугольниками в ЭКРАННЫХ координатах: ком земли — это 2-3
//  пикселя, на таком размере 3D-меш стоил бы дороже, чем даёт.
//
//  Позиции детерминированные (по номеру кома и координатам куста): без
//  этого при каждом кадре они прыгали бы, потому что функция зовётся заново.
//  Случайность здесь не нужна — нужна повторяемость, иначе тесты на неё
//  повесить нельзя.
#define HERB_DUST_COUNT 12

void therb_draw_pluck_dust(const TInteract *in, Camera3D cam)
{
    if (!in) return;

    int idx = tinter_pluck_index(in);
    if (idx < 0 || idx >= in->object_count) return;

    const TInterObject *o = &in->objects[idx];
    if (o->kind != THING_PLANT) return;

    float t = tinter_pluck_progress(in);
    if (t <= 0.14f || t >= 1.0f) return;      // до рывка и после — земли нет

    float u = (t - 0.14f)/(1.0f - 0.14f);     // 0..1

    // Центр куста на экране: земля летит от основания, а не от макушки.
    Vector3 ground = { o->base.x, o->base.y + 0.03f, o->base.z };
    Vector2 c = GetWorldToScreen(ground, cam);

    if (!isfinite(c.x) || !isfinite(c.y)) return;

    // Масштаб от расстояния: вблизи комья крупнее. Так же, как рамка.
    float dist = Vector3Distance(cam.position, ground);
    float px = 3.4f*(6.0f/(dist + 4.0f));
    if (px < 1.0f) px = 1.0f;
    if (px > 3.0f) px = 3.0f;

    unsigned char a = (unsigned char)(235.0f*(1.0f - u)*(1.0f - u));

    for (int i = 0; i < HERB_DUST_COUNT; i++)
    {
        // Свой угол и своя скорость у каждого кома — детерминированно.
        float ang = (float)i*0.5236f;                        // 30°
        float spd = 10.0f + 7.0f*(float)((i*7) % 5);
        float up  = 26.0f + 12.0f*(float)((i*3) % 4);

        // Полёт: вбок линейно, вверх — парабола (гравитация).
        float x = c.x + cosf(ang)*spd*u;
        float y = c.y - up*u + 120.0f*u*u;                   // в экране Y вниз

        // Ком земли темнеет, когда падает: земля, а не искры.
        Color dirt = { (unsigned char)(92 + 30*(1.0f - u)),
                       (unsigned char)(74 + 22*(1.0f - u)),
                       (unsigned char)(52 + 16*(1.0f - u)), a };

        DrawRectangle((int)roundf(x), (int)roundf(y),
                      (int)ceilf(px), (int)ceilf(px), dirt);
    }
}

// ---- Вырванная земля на месте сорванного куста ------------------------------
//
//  Еле заметное пятно на земле: 0.45 альфы сразу после срыва, к нулю за
//  пару игровых минут (TINTER_PLUCK_SCAR_SECONDS). Задумано именно как
//  «видно, если знать, куда смотреть»: пустой двор не должен выглядеть
//  одинаково, но и «лужа» из-под травы тоже не нужна.
//
//  Рисуется так же, как комья: прямоугольниками в экранных координатах.
//  Пятно на земле — 4-8 пикселей, 3D-диск на таком размере не отличить.
void therb_draw_pluck_scars(const TInteract *in, Camera3D cam)
{
    if (!in) return;

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];
        if (o->kind != THING_PLANT || !o->used) continue;

        float a = tinter_scar_alpha(o);
        if (a <= 0.004f) continue;

        //  Пятно «вдавлено» в землю: чуть отступаем назад и вниз по экрану,
        //  иначе оно висело бы на уровне корня и читалось как тень куста.
        Vector3 ground = { o->base.x, o->base.y + 0.01f, o->base.z };
        Vector2 c = GetWorldToScreen(ground, cam);

        if (!isfinite(c.x) || !isfinite(c.y)) continue;

        float dist = Vector3Distance(cam.position, ground);
        float w = 9.0f*(6.0f/(dist + 4.0f));
        float h = w*0.45f;                     // сплюснуто: это земля, а не шар

        if (w < 2.0f) w = 2.0f;
        if (w > 9.0f) w = 9.0f;
        h = w*0.45f;

        unsigned char al = (unsigned char)(255.0f*a);

        // Два слоя: тёмная середина и чуть более светлый край — так пятно
        // не выглядит ровным квадратом-заплаткой.
        Color edge = { 70, 58, 42, (unsigned char)(al*0.55f) };
        Color core = { 52, 42, 31, al };

        DrawRectangle((int)roundf(c.x - w*0.5f), (int)roundf(c.y - h*0.5f),
                      (int)ceilf(w), (int)ceilf(h), edge);

        DrawRectangle((int)roundf(c.x - w*0.32f), (int)roundf(c.y - h*0.32f),
                      (int)ceilf(w*0.64f), (int)ceilf(h*0.64f), core);

        // Пара комков земли, оставшихся у края: куст вырван, а не срезан.
        Color bit = { 64, 52, 38, (unsigned char)(al*0.8f) };
        DrawRectangle((int)roundf(c.x + w*0.42f), (int)roundf(c.y - 1.0f),
                      2, 2, bit);
        DrawRectangle((int)roundf(c.x - w*0.55f), (int)roundf(c.y + 1.0f),
                      2, 2, bit);
    }
}

// Отдельный проход отрисовки травы. Вызывать ВНУТРИ BeginMode3D, ПОСЛЕ
// мешей мира: буфер глубины уже заполнен стенами, и трава за стеной не
// прорисуется сквозь неё.
//
// Шейдер и матрицы выставляет tmesh_draw() — ровно так же, как для стен.
// Вручную привязывать шейдер здесь НЕ нужно и вредно: забытые uniform'ы
// (colDiffuse/matModel) как раз и давали белые простыни.
void therb_draw(const TInteract *in, float time)
{
    if (!in || !g_herb_tex_ready || !g_herb_mesh_ready || !g_herb_shader_ready) return;

    bool any = false;
    for (int i = 0; i < in->object_count; i++)
        if (in->objects[i].kind == THING_PLANT) { any = true; break; }

    if (!any) return;

    // Uniform'ы, которые tmesh_draw не знает.
    // Включаем шейдер на время установки, потом tmesh_draw включит его снова.
    rlEnableShader(g_herb_shader.id);

    if (g_loc_herb_segment != -1) rlSetUniform(g_loc_herb_segment, &g_herb_segment, SHADER_UNIFORM_INT, 1);
    if (g_loc_herb_ambient != -1) rlSetUniform(g_loc_herb_ambient, &g_herb_ambient, SHADER_UNIFORM_FLOAT, 1);
    if (g_loc_herb_alpha_cut != -1) rlSetUniform(g_loc_herb_alpha_cut, &g_herb_alpha_cut, SHADER_UNIFORM_FLOAT, 1);
    if (g_loc_herb_atlas != -1) rlSetUniform(g_loc_herb_atlas, &(int){ 0 }, SHADER_UNIFORM_INT, 1);

    // Размер тайла в долях атласа — считаем из чисел, а не «на глаз»:
    // 170/512 = 0.332, а не 0.333. Разница в 0.001 на тайле даёт сдвиг
    // примерно на пол-пикселя, а на глаз — «съехавший атлас».
    // Сколько тайлов в ряду атласа. Раньше это было «3» прямо в шейдере,
    // и после перехода на сетку 5x5 пришлось бы править GLSL. Теперь
    // число приходит из C — одна правка в одном месте.
    if (g_loc_herb_cols != -1)
    {
        int cols = TSPRITE_COLS;
        rlSetUniform(g_loc_herb_cols, &cols, SHADER_UNIFORM_INT, 1);
    }

    if (g_loc_herb_cell != -1)
    {
        float cell[2] = { (float)TSPRITE_TILE/(float)TSPRITE_ATLAS,
                          (float)TSPRITE_TILE/(float)TSPRITE_ATLAS };
        rlSetUniform(g_loc_herb_cell, cell, SHADER_UNIFORM_VEC2, 1);
    }

    if (g_pluck_alpha_loc != -1)
    {
        //  «Прозрачность срыва» — своя у каждого кадра, поэтому сбрасываем
        //  её здесь, а куст, который сейчас выдёргивают, выставит свою.
        float one = 1.0f;
        rlSetUniform(g_pluck_alpha_loc, &one, SHADER_UNIFORM_FLOAT, 1);
    }

    rlDisableShader();

    // Обе грани видны: плоскость с обратной стороны должна рисоваться,
    // иначе половинка куста исчезает при обходе вокруг. (В сетке есть
    // двойные треугольники, но отсечение всё равно выключаем — надёжнее.)
    rlDisableBackfaceCulling();

    for (int i = 0; i < in->object_count; i++)
    {
        const TInterObject *o = &in->objects[i];
        if (o->kind != THING_PLANT) continue;

        float pluck = (tinter_pluck_index(in) == i) ? tinter_pluck_progress(in) : -1.0f;

        //  Подъём от зарядки — только на том кусте, который заряжают.
        float pull = (in->hold_index == i) ? tinter_hold_pull(in) : 0.0f;

        herb_draw_one(o, time, pluck, pull);
    }

    rlEnableBackfaceCulling();

}
