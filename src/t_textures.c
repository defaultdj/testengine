// =============================================================================
//  t_textures.c — процедурная генерация + загрузка PNG
// =============================================================================
#include "t_textures.h"
#include "t_math.h"
#include "t_log.h"

// --- Вспомогательное ---------------------------------------------------------

static void putpix(Image *img, int x, int y, Color c)
{
    if (x < 0 || y < 0 || x >= img->width || y >= img->height) return;

    unsigned char *p = (unsigned char *)img->data;
    size_t idx = ((size_t)y*img->width + (size_t)x)*4;
    p[idx + 0] = c.r;
    p[idx + 1] = c.g;
    p[idx + 2] = c.b;
    p[idx + 3] = c.a;
}

static Color shade(Color c, float mul)
{
    return (Color){
        (unsigned char)tm_clampf((float)c.r*mul, 0.0f, 255.0f),
        (unsigned char)tm_clampf((float)c.g*mul, 0.0f, 255.0f),
        (unsigned char)tm_clampf((float)c.b*mul, 0.0f, 255.0f),
        c.a
    };
}

// Добавить "зерно" (шум) — главный приём старых текстур
static Color grain(Color c, TMRng *rng, float amount)
{
    float k = 1.0f + (tm_rng_float(rng) - 0.5f)*2.0f*amount;
    return shade(c, k);
}

// Делает из массива Image готовую текстуру с мипмапами и повтором.
// Важно: для "как в 2000-х" ставим трилинейную фильтрацию, но без анизотропии.
static Texture2D finish(Image img)
{
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(t, TEXTURE_WRAP_REPEAT);
    return t;
}

// --- Генераторы --------------------------------------------------------------

// Каменный пол: плиты с раствором, трещины, пятна
static Image gen_stone(int size, uint32_t seed, bool floor)
{
    Image img = GenImageColor(size, size, (Color){ 70, 68, 66, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    const int tiles = 4;
    const int tile = size/tiles;
    const int grout = (int)(size*0.012f) + 1;

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            int tx = x/tile, ty = y/tile;
            int lx = x%tile, ly = y%tile;
            bool gap = (lx < grout || ly < grout);

            // У каждой плиты свой оттенок — иначе стена выглядит "обоями"
            float tint = 0.82f + 0.36f*tm_hash2(tx, ty, seed);

            Color c;
            if (gap)
            {
                c = (Color){ 34, 32, 31, 255 };   // тёмный раствор
            }
            else
            {
                c = (Color){ 118, 114, 106, 255 };
                float n = tm_fbm2((float)x*0.09f, (float)y*0.09f, 4, seed);
                c = shade(c, tint*(0.72f + 0.5f*n));

                // трещинки: тонкие тёмные линии
                float crack = tm_fbm2((float)x*0.05f + 100.0f, (float)y*0.05f, 3, seed + 7);
                if (crack > 0.72f) c = shade(c, 0.55f);

                // выщерблены по краям плит — старая кладка
                if (lx < grout*3 || ly < grout*3) c = shade(c, 0.9f);
            }

            c = grain(c, &rng, 0.05f);
            putpix(&img, x, y, c);
        }
    }

    // Пол и стена отличаются "слоем": пол темнее по краям, стена — с кладкой
    if (floor)
    {
        for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            float d = tm_fbm2((float)x*0.02f, (float)y*0.02f, 3, seed + 40);
            if (d > 0.62f) putpix(&img, x, y, (Color){ 40, 38, 36, 255 }); // тёмная сырость
        }
    }

    return img;
}

// Ковёр/гобелен: тёмно-бордовый с ромбами
static Image gen_carpet(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 88, 22, 26, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            int cx = x*4/size, cy = y*4/size;
            int dx = abs((cx%4) - 2), dy = abs((cy%4) - 2);
            bool diamond = (dx + dy) <= 1;

            Color c = diamond ? (Color){ 150, 62, 40, 255 } : (Color){ 78, 20, 24, 255 };
            float n = tm_fbm2((float)x*0.12f, (float)y*0.12f, 3, seed);
            c = shade(c, 0.8f + 0.4f*n);
            c = grain(c, &rng, 0.07f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// Дерево: вертикальные волокна
static Image gen_wood(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 92, 62, 38, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            float grainv = tm_fbm2((float)x*0.25f, (float)y*0.01f, 4, seed);
            float knots = tm_fbm2((float)x*0.03f, (float)y*0.03f, 3, seed + 3);

            Color c = (Color){ 104, 70, 42, 255 };
            c = shade(c, 0.72f + 0.45f*grainv + 0.2f*knots);
            c = grain(c, &rng, 0.04f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// Металл: тёмный с царапинами
static Image gen_metal(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 128, 130, 138, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            float brushed = tm_fbm2((float)x*0.5f, (float)y*0.04f, 3, seed);
            Color c = shade((Color){ 134, 136, 142, 255 }, 0.78f + 0.4f*brushed);

            // редкие длинные царапины
            if (tm_hash2(x/1, y/3, seed + 11) > 0.985f) c = shade(c, 0.6f);
            c = grain(c, &rng, 0.03f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// Пламя: вертикальный градиент с рваным краем (используется на билборде)
static Image gen_fire(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, BLANK);
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        float ty = (float)y/size;                 // 0 — верх, 1 — низ
        for (int x = 0; x < size; x++)
        {
            float tx = (float)x/size;
            float dx = (tx - 0.5f)*2.0f;          // -1..1

            // Форма языка пламени: шире внизу, рвано вверху
            float width = 0.22f + 0.55f*ty;
            float n = tm_fbm2((float)x*0.08f, (float)y*0.05f - (float)size*0.02f, 3, seed);

            float alpha = 1.0f - fabsf(dx)/(width + n*0.35f);
            alpha = tm_clamp01(alpha*(1.15f - ty*0.4f));

            if (alpha <= 0.02f) continue;

            Color c;
            if (ty < 0.35f)      c = (Color){ 255, 240, 170, 255 };
            else if (ty < 0.65f) c = (Color){ 255, 170, 60, 255 };
            else                 c = (Color){ 220, 80, 20, 255 };

            c = grain(c, &rng, 0.06f);
            c.a = (unsigned char)(alpha*255.0f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// --- Загрузка с диска --------------------------------------------------------

// Пробует по очереди: <dir>/textures/custom/<name>_hd.png, custom/<name>.png,
// потом то же без custom/. Порядок и есть правило «своё важнее»: человек
// кладёт свою стену в custom/, и она перекрывает нашу CC0-заглушку, не
// заменяя и не удаляя её. Папка custom/ не попадает в git (см. .gitignore):
// чужие/личные текстуры в репозиторий не выкладываются.
static bool try_load_path(Texture2D *out, const char *path)
{
    if (!FileExists(path)) return false;

    *out = LoadTexture(path);
    return out->id > 0;
}

// Каким файлом закрылось бы это имя: свой из custom/ или наш из textures/.
//
// Вынесено наружу ради проверяемости: «какая картинка победила» — это
// единственное, что человек видит глазами, а тестам нужны числа и строки,
// а не GL. Возвращает NULL, если файла нет вовсе (будет процедурная).
static const char *pick_texture_path(char *buf, size_t cap, const char *asset_dir,
                                     const char *name, bool hi_def)
{
    static const char *dirs[] = { "custom/", "" };

    for (int d = 0; d < T_ARRAY_COUNT(dirs); d++)
    {
        if (hi_def)
        {
            snprintf(buf, cap, "%s/textures/%s%s_hd.png", asset_dir, dirs[d], name);
            if (FileExists(buf)) return buf;
        }

        snprintf(buf, cap, "%s/textures/%s%s.png", asset_dir, dirs[d], name);
        if (FileExists(buf)) return buf;
    }

    return NULL;
}

const char *ttex_which_file(const char *asset_dir, const char *name)
{
    static char buf[512];
    return pick_texture_path(buf, sizeof(buf), asset_dir, name, false);
}

static bool try_load_file(Texture2D *out, const char *asset_dir, const char *name, bool hi_def)
{
    char path[512];

    if (!pick_texture_path(path, sizeof(path), asset_dir, name, hi_def)) return false;
    return try_load_path(out, path);
}

void ttex_init(TTextureBank *bank, const char *asset_dir, bool hi_def)
{
    memset(bank, 0, sizeof(*bank));

    const char *names[TEX_INDEX_COUNT] = {
        "stone_floor", "stone_wall", "carpet", "wood", "metal", "torch_fire"
    };

    // Разрешение процедурных текстур: как в 2000-х, но с запасом на мипмапы
    const int gen_size[TEX_INDEX_COUNT] = { 256, 256, 256, 128, 128, 64 };

    for (int i = 0; i < TEX_INDEX_COUNT; i++)
    {
        snprintf(bank->name[i], sizeof(bank->name[i]), "%s", names[i]);

        if (try_load_file(&bank->tex[i], asset_dir, names[i], hi_def))
        {
            GenTextureMipmaps(&bank->tex[i]);
            SetTextureFilter(bank->tex[i], TEXTURE_FILTER_TRILINEAR);
            SetTextureWrap(bank->tex[i], TEXTURE_WRAP_REPEAT);
            bank->from_file[i] = true;
            TLOG_INFO("текстура '%s' взята из файла", names[i]);
            continue;
        }

        Image img = { 0 };
        switch ((TTextureIndex)i)
        {
            case TEX_INDEX_STONE_FLOOR: img = gen_stone(gen_size[i], 1234u, true);  break;
            case TEX_INDEX_STONE_WALL:  img = gen_stone(gen_size[i], 777u,  false); break;
            case TEX_INDEX_CARPET:      img = gen_carpet(gen_size[i], 4242u);       break;
            case TEX_INDEX_WOOD:        img = gen_wood(gen_size[i], 99u);           break;
            case TEX_INDEX_METAL:       img = gen_metal(gen_size[i], 5150u);        break;
            case TEX_INDEX_TORCH_FIRE:  img = gen_fire(gen_size[i], 31337u);        break;
            default: break;
        }

        bank->tex[i] = finish(img);
        bank->from_file[i] = false;
        TLOG_DEBUG("текстура '%s' сгенерирована процедурно", names[i]);
    }

    int from_files = 0;
    for (int i = 0; i < TEX_INDEX_COUNT; i++) if (bank->from_file[i]) from_files++;
    TLOG_INFO("текстуры готовы: %d из файлов, %d процедурных", from_files, TEX_INDEX_COUNT - from_files);
}


// --- Материалы из карты (TrenchBroom) ---------------------------------------
// В .map текстура записывается просто именем: "stone_wall", "brick_red".
// Здесь мы превращаем имя в настоящую текстуру:
//   1) assets/textures/<имя>[_hd].png — если такой файл есть;
//   2) иначе подбираем встроенную по смыслу слова (floor/пол, wall/стена,
//      carpet/ковёр, wood/дерево, metal/металл);
//   3) иначе — стена по умолчанию.
// Так карта из редактора выглядит осмысленно сразу, ещё до того,
// как нарисованы свои текстуры.

static int guess_builtin(const char *name)
{
    // Приводим к нижнему регистру для сравнения
    char low[64];
    int n = 0;
    for (const char *p = name; *p && n < (int)sizeof(low) - 1; p++)
        low[n++] = (char)((*p >= 'A' && *p <= 'Z') ? (*p - 'A' + 'a') : *p);
    low[n] = '\0';

    if (strstr(low, "carpet") || strstr(low, "rug") || strstr(low, "ков"))   return TEX_INDEX_CARPET;
    if (strstr(low, "wood")   || strstr(low, "plank") || strstr(low, "дерев")) return TEX_INDEX_WOOD;
    if (strstr(low, "metal")  || strstr(low, "iron")  || strstr(low, "steel")) return TEX_INDEX_METAL;
    if (strstr(low, "floor")  || strstr(low, "ground")|| strstr(low, "пол"))  return TEX_INDEX_STONE_FLOOR;
    if (strstr(low, "fire")   || strstr(low, "flame") || strstr(low, "torch_fire")) return TEX_INDEX_TORCH_FIRE;
    if (strstr(low, "wall")   || strstr(low, "brick") || strstr(low, "stone") || strstr(low, "стен"))
        return TEX_INDEX_STONE_WALL;

    return TEX_INDEX_STONE_WALL;
}

Texture2D ttex_get_by_name(TTextureBank *bank, const char *material,
                           const char *asset_dir, bool hi_def)
{
    if (!bank) return (Texture2D){ 0 };
    if (!material || !material[0]) return bank->tex[TEX_INDEX_STONE_WALL];

    // Уже загружали этот материал?
    for (int i = 0; i < bank->extra_count; i++)
        if (!strcmp(bank->extra_name[i], material)) return bank->extra[i];

    // Совпадает с одной из встроенных текстур по имени? (stone_wall и т.п.)
    for (int i = 0; i < TEX_INDEX_COUNT; i++)
        if (!strcmp(bank->name[i], material)) return bank->tex[i];

    // Пробуем файл
    Texture2D loaded = { 0 };
    if (try_load_file(&loaded, asset_dir, material, hi_def))
    {
        GenTextureMipmaps(&loaded);
        SetTextureFilter(loaded, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(loaded, TEXTURE_WRAP_REPEAT);

        if (bank->extra_count < TTEX_MAX_EXTRA)
        {
            int slot = bank->extra_count++;
            bank->extra[slot] = loaded;
            snprintf(bank->extra_name[slot], sizeof(bank->extra_name[slot]), "%s", material);
        }

        TLOG_INFO("материал '%s' взят из файла", material);
        return loaded;
    }

    // Файла нет — подставляем похожую встроенную и запоминаем решение,
    // чтобы не искать её каждый кадр и не засорять лог.
    int guess = guess_builtin(material);
    TLOG_DEBUG("материал '%s': файла нет, подставил '%s'", material, bank->name[guess]);
    return bank->tex[guess];
}

void ttex_shutdown(TTextureBank *bank)
{
    for (int i = 0; i < TEX_INDEX_COUNT; i++)
    {
        if (bank->tex[i].id > 0) UnloadTexture(bank->tex[i]);
    }

    for (int i = 0; i < bank->extra_count; i++)
    {
        if (bank->extra[i].id > 0) UnloadTexture(bank->extra[i]);
    }
    memset(bank, 0, sizeof(*bank));
}

// -----------------------------------------------------------------------------
//  Спрайты: трава «крестом»
// -----------------------------------------------------------------------------
//  Моделей нет, поэтому трава — это два плоских прямоугольника, поставленных
//  крест-накрест, с картинкой травы и прозрачным фоном. Приём ровно из
//  2004 года (так делали кусты и траву в Far Cry и Source).
//
//  Своя картинка: assets/textures/<имя>.png — например sprite_herb_1.png.
//  Нет файла — нарисуем пучок травы на прозрачном фоне кодом.
// -----------------------------------------------------------------------------
static Image gen_herb_sprite(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 0, 0, 0, 0 });

    TMRng rng;
    tm_rng_seed(&rng, seed);

    // 14 стеблей из одной точки у корней, каждый чуть наклонён
    for (int b = 0; b < 14; b++)
    {
        float bx = size*0.5f + (tm_rng_float(&rng)*2.0f - 1.0f)*size*0.16f;
        float by = size*0.97f;

        float lean = (tm_rng_float(&rng)*2.0f - 1.0f)*size*0.30f;
        float h = size*(0.45f + tm_rng_float(&rng)*0.50f);

        float tx = bx + lean;
        float ty = by - h;

        // стебель
        for (float k = 0.0f; k <= 1.0f; k += 0.02f)
        {
            int x = (int)(bx + (tx - bx)*k);
            int y = (int)(by + (ty - by)*k);

            Color c = { (unsigned char)(58 + 40*k), (unsigned char)(92 + 50*k), 46, 255 };

            int w = (k < 0.5f) ? 2 : 1;
            for (int d = -w; d <= w; d++)
                ImageDrawPixel(&img, x + d, y, c);
        }

        // листик у верхушки
        int lw = (int)(size*0.06f);
        for (int d = 0; d < lw; d++)
        {
            Color c = { 96, 140, 62, 255 };
            ImageDrawPixel(&img, (int)tx + d, (int)ty + d/2, c);
            ImageDrawPixel(&img, (int)tx - d, (int)ty + d/2, c);
        }
    }

    return img;
}

void tsprite_shutdown(TSpriteBank *bank)
{
    if (!bank) return;

    // Сгенерированные спрайты живут в атласе — отдельно их не выгружаем,
    // иначе одну и ту же текстуру выгрузили бы шесть раз.
    for (int i = 0; i < bank->count; i++)
    {
        const TSprite *sp = &bank->list[i];
        if (sp->segment > 0) continue;                 // это тайл атласа
        if (sp->tex.id > 0 && sp->tex.id != bank->atlas.id) UnloadTexture(sp->tex);
    }

    if (bank->atlas.id > 0) UnloadTexture(bank->atlas);

    free(bank->atlas_px);
    memset(bank, 0, sizeof(*bank));
}

// Номер сегмента в большом «листе» спрайтов. 0 — обычная текстура.
// Зачем: если рисовать разные большие текстуры подряд, raylib каждый раз
// заново привязывает текстуру — на 30 кустах это 30 переключений в кадре.
// Поэтому все спрайты живут в одном атласе 512x512, а номер сегмента
// говорит шейдеру, какой из 6 тайлов 170x170 брать.
static int sprite_segment_of(const TSpriteBank *bank, Texture2D tex)
{
    for (int i = 0; i < bank->count; i++)
        if (bank->list[i].tex.id == tex.id) return bank->list[i].segment;

    return 0;
}

// Создать пустой атлас (все пиксели прозрачные) и положить в него картинку
// в тайл slot. Пиксели копятся в обычной памяти (atlas_px), на GPU уходят
// один раз — так что порядок загрузки спрайтов не важен.
static bool sprite_atlas_put(TSpriteBank *bank, const Image *src, int slot)
{
    if (!bank || !src || slot < 0 || slot >= TSPRITE_SEGMENTS) return false;
    if (!src->data || src->width <= 0 || src->height <= 0) return false;

    if (!bank->atlas_ready)
    {
        // Пустой атлас: прозрачный, формат RGBA8 (4 байта на пиксель).
        Image empty = GenImageColor(TSPRITE_ATLAS, TSPRITE_ATLAS, (Color){ 0, 0, 0, 0 });

        // Копируем пиксели себе: Image владеет своим буфером, и после
        // UnloadImage() указатель стал бы висячим. Размер мал (1 МБ).
        size_t bytes = (size_t)TSPRITE_ATLAS*TSPRITE_ATLAS*4;
        bank->atlas_px = (unsigned char *)malloc(bytes);
        if (bank->atlas_px && empty.data) memcpy(bank->atlas_px, empty.data, bytes);

        bank->atlas = LoadTextureFromImage(empty);
        UnloadImage(empty);
        bank->atlas.width  = TSPRITE_ATLAS;
        bank->atlas.height = TSPRITE_ATLAS;

        if (bank->atlas.id == 0 || !bank->atlas_px)
        {
            free(bank->atlas_px);
            bank->atlas_px = NULL;
            return false;
        }

        // Без мипмапов: атлас, иначе мипмапы соседних тайлов «протекают»
        // друг в друга и на краях появляется чужая трава.
        SetTextureFilter(bank->atlas, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(bank->atlas, TEXTURE_WRAP_CLAMP);

        bank->atlas_ready = true;
    }

    int col = slot % TSPRITE_COLS;
    int row = slot / TSPRITE_COLS;
    int ox = col*TSPRITE_TILE;
    int oy = row*TSPRITE_TILE;

    const unsigned char *srcpx = (const unsigned char *)src->data;

    // КАК КЛАДЁМ КАРТИНКУ В ТАЙЛ.
    //
    // Раньше цикл шёл до min(src->width, TSPRITE_TILE): картинка шире 170
    // просто обрезалась, а картинка уже 170 (а трава у нас 26-64 точки)
    // занимала лишь левый верхний угол тайла. Вся остальная площадь
    // оставалась прозрачной. В 3D это выглядело так, будто на земле лежит
    // маленький обрывок травы, а не куст.
    //
    // Теперь картинка ВПИСЫВАЕТСЯ в тайл целиком: масштаб по большей
    // стороне, по центру горизонтали, а по вертикали — по нижнему краю,
    // потому что игра ставит спрайт на землю корнями вниз. Пустое место
    // сверху законное: у низкой травы небо над ней прозрачное.
    // Вписываем не в целый тайл, а в «тайл минус поля» (см. TSPRITE_PAD):
    // кромка картинки не должна касаться кромки тайла, иначе сглаживание
    // подмешивает соседний тайл атласа и над иконкой появляется полоска
    // чужого спрайта.
    const int inner = TSPRITE_TILE - 2*TSPRITE_PAD;

    int sw = src->width, sh = src->height;
    int fit = (sw > sh) ? sw : sh;              // большая сторона -> тайл
    int dw = (sw*inner)/fit;
    int dh = (sh*inner)/fit;
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    if (dw > inner) dw = inner;
    if (dh > inner) dh = inner;

    int dx0 = (TSPRITE_TILE - dw)/2;            // по центру
    int dy0 = TSPRITE_TILE - TSPRITE_PAD - dh;  // корни у нижнего края (с полем)

    for (int y = 0; y < dh; y++)
    {
        for (int x = 0; x < dw; x++)
        {
            int sx = (x*sw)/dw;
            int sy = (y*sh)/dh;

            const unsigned char *p = srcpx + ((size_t)sy*sw + sx)*4;
            unsigned char *d = bank->atlas_px + ((size_t)(oy + dy0 + y)*TSPRITE_ATLAS + (ox + dx0 + x))*4;

            d[0] = p[0]; d[1] = p[1]; d[2] = p[2]; d[3] = p[3];
        }
    }

    // Обновляем всю текстуру: UpdateTexture умеет только целиком.
    UpdateTexture(bank->atlas, bank->atlas_px);

    return true;
}

int tsprite_segment(const TSpriteBank *bank, Texture2D tex)
{
    return sprite_segment_of(bank, tex);
}

// Искать тайл ПО ИМЕНИ спрайта.
//
// Зачем: все спрайты живут в одном атласе, поэтому у них у всех ОДИН id
// текстуры. Искать по id бессмысленно — вернётся первый попавшийся тайл,
// то есть тайл 0. Именно так «все иконки стали одним пучком травы», а до
// этого — «вся трава стала одним видом». Имя — единственный признак,
// который у спрайтов разный.
int tsprite_segment_by_name(const TSpriteBank *bank, const char *name)
{
    if (!bank || !name || !name[0]) return -1;

    for (int i = 0; i < bank->count; i++)
        if (!strcmp(bank->list[i].name, name)) return bank->list[i].segment;

    return -1;
}

Texture2D tsprite_get_named(TSpriteBank *bank, const char *name, const char *asset_dir,
                            int *out_segment)
{
    Texture2D tex = tsprite_get(bank, name, asset_dir);
    if (out_segment) *out_segment = tsprite_segment_by_name(bank, name);
    return tex;
}

// -----------------------------------------------------------------------------
//  Получить спрайт по имени
// -----------------------------------------------------------------------------
//  assets/textures/<имя>.png — берём файл (CC0-заглушки лежат там же);
//  нет файла — рисуем пучок кодом, чтобы игра не осталась без травы.
//
//  В ЛЮБОМ СЛУЧАЕ картинка кладётся в общий атлас 512x512 и масштабируется
//  под тайл 170x170. Зачем через атлас даже файлы:
//
//   * разный размер файлов не важен — всё приводится к одному тайлу;
//   * кустики разного размера на экране получаются одинаковыми по стилю;
//   * всегда RGBA8888, и прозрачность точно сохраняется (при загрузке PNG
//     растр может оказаться в формате без альфы — и спрайт становится
//     непрозрачным квадратом).
// -----------------------------------------------------------------------------
Texture2D tsprite_get(TSpriteBank *bank, const char *name, const char *asset_dir)
{
    Texture2D none = { 0 };
    if (!bank || !name || !name[0]) return none;

    for (int i = 0; i < bank->count; i++)
        if (!strcmp(bank->list[i].name, name)) return bank->list[i].tex;

    if (bank->count >= TSPRITE_MAX) return none;

    if (bank->count >= TSPRITE_SEGMENTS)
    {
        TLOG_WARN("спрайтов больше %d — атлас полон, '%s' не добавлен",
                  TSPRITE_SEGMENTS, name);
        return none;
    }

    // 1) своя картинка
    Image src = { 0 };
    bool from_file = false;

    if (asset_dir && asset_dir[0])
    {
        // Сначала своё: assets/textures/custom/<имя>.png перекрывает встроенную
        // картинку. Так свои спрайты и иконки лежат отдельно от наших
        // заглушек — и, что важнее, не попадают в git (см. .gitignore).
        char path[700];

        snprintf(path, sizeof(path), "%s/textures/custom/%s.png", asset_dir, name);
        if (!FileExists(path))
            snprintf(path, sizeof(path), "%s/textures/%s.png", asset_dir, name);

        if (FileExists(path))
        {
            src = LoadImage(path);
            from_file = IsImageValid(src);
            if (!from_file) TLOG_WARN("картинка '%s' не загрузилась", path);

            // Файл подхватился, но мельче тайла — скажем в лог один раз.
            // Аудит (make assets) говорит то же самое заранее, а это
            // сообщение ловит случай «файл переименовали в игру уже после
            // проверки». Не ошибка: растр растянется, но будет мягким.
            if (from_file && (src.width < TSPRITE_TILE || src.height < TSPRITE_TILE))
                TLOG_INFO("спрайт '%s' %dx%d меньше тайла %d — на экране будет мягким",
                          name, (int)src.width, (int)src.height, (int)TSPRITE_TILE);
        }
    }

    // 2) не нашли — рисуем пучок сами
    if (!from_file)
    {
        uint32_t seed = 0;
        for (const char *c = name; *c; c++) seed = seed*131u + (unsigned char)*c;
        src = gen_herb_sprite(TSPRITE_TILE, seed ? seed : 1u);
        from_file = false;
    }

    if (!IsImageValid(src)) return none;

    // Приводим к RGBA: у PNG с палитрой или grayscale альфы может не быть,
    // и тогда фон станет чёрным прямоугольником.
    if (src.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8)
        ImageFormat(&src, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

    int slot = bank->count;
    bool ok = sprite_atlas_put(bank, &src, slot);
    UnloadImage(src);

    if (!ok) return none;

    TSprite *sp = &bank->list[bank->count++];
    sp->tex = bank->atlas;
    sp->tex.width  = TSPRITE_TILE;
    sp->tex.height = TSPRITE_TILE;
    sp->segment = slot;
    sp->used = true;
    snprintf(sp->name, sizeof(sp->name), "%s", name);

    TLOG_INFO("спрайт '%s': %s, тайл %d", name,
              from_file ? "из файла" : "нарисован", slot);

    return sp->tex;
}
