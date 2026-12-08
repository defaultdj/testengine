// =============================================================================
//  t_audio.c — синтез звуков «в духе 2004 года»
// =============================================================================
//  Идея: нам не нужен архив чужих сэмплов. Нужен набор коротких звуков,
//  которые узнаются на слух и не стоят ничего по лицензии — поэтому они
//  СЧИТАЮТСЯ математикой при запуске.
//
//  Все звуки — 22050 Гц, 16 бит, моно. Это ровно тот «тёплый, чуть грязный»
//  звук, который был в играх эпохи Source: не чище, чем нужно.
//
//  Приёмы простые:
//    * шум с фильтром (шаги, удары, капли);
//    * затухающая синусоида (монеты, «нашли предмет»);
//    * скользящая частота (скрип, вздох);
//    * медленный гул из двух почти совпадающих синусов (подземелье).
// =============================================================================
#include "t_audio.h"
#include "t_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define AUDIO_RATE 22050

// -----------------------------------------------------------------------------
//  Генерация: общие помощники
// -----------------------------------------------------------------------------
//  Простой линейный конгруэнтный генератор: одинаковый на всех машинах,
//  чтобы звук не «прыгал» между запусками.
static unsigned int g_seed = 12345u;

static float frand(void)
{
    g_seed = g_seed*1664525u + 1013904223u;
    return (float)((g_seed >> 8) & 0xFFFF)/32768.0f - 1.0f;   // -1..1
}

static float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : (v > hi ? hi : v);
}

// Буфер для сборки звука перед отправкой в raylib
typedef struct TBuf {
    short *data;
    int    count;
    int    cap;
} TBuf;

static bool buf_alloc(TBuf *b, int frames)
{
    b->data = (short *)calloc((size_t)frames, sizeof(short));
    b->count = 0;
    b->cap = frames;
    return b->data != NULL;
}

static void buf_free(TBuf *b)
{
    free(b->data);
    b->data = NULL;
    b->count = 0;
    b->cap = 0;
}

static Wave buf_to_wave(TBuf *b)
{
    Wave w = { 0 };
    w.frameCount = (unsigned int)b->count;
    w.sampleRate = AUDIO_RATE;
    w.sampleSize = 16;
    w.channels = 1;
    w.data = b->data;
    return w;
}

// -----------------------------------------------------------------------------
//  Голоса
// -----------------------------------------------------------------------------

// Шаг: короткий шумовой «шлёпок» с фильтром, затухает за 0.09 с
static void synth_step(TBuf *b, float tone)
{
    int frames = (int)(AUDIO_RATE*0.09f);
    float lp = 0.0f;

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = (1.0f - t)*(1.0f - t);

        // Шум, сглаженный — получается «мягкий камень», а не «щелчок»
        lp += (frand() - lp)*0.35f;

        float s = lp*env*0.55f;

        // Чуть-чуть низкого тона — тело шага
        s += sinf(2.0f*PI*(70.0f*tone)*t)*env*0.18f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Приземление: тяжелее и ниже шага
static void synth_land(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.22f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = (1.0f - t);
        env *= env;

        float thump = sinf(2.0f*PI*(55.0f - 18.0f*t)*t);
        float noise = frand()*0.25f;

        float s = (thump*0.8f + noise)*env*0.7f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Взял предмет: две ноты вверх, коротко
static void synth_pickup(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.14f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = (t < 0.04f) ? (t/0.04f) : (1.0f - (t - 0.04f)/0.96f);

        float freq = (t < 0.5f) ? 620.0f : 930.0f;
        float s = sinf(2.0f*PI*freq*t)*env*0.30f;
        s += sinf(2.0f*PI*freq*2.0f*t)*env*0.08f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Монеты: дребезг из трёх высоких частот с быстрым затуханием
static void synth_coin(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.30f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-9.0f*t);

        float s = sinf(2.0f*PI*1780.0f*t)*0.30f
                + sinf(2.0f*PI*2410.0f*t)*0.20f
                + sinf(2.0f*PI*3120.0f*t)*0.12f;

        // Дребезг: медленная амплитудная модуляция
        s *= (0.75f + 0.25f*sinf(2.0f*PI*38.0f*t))*env;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Скрип: узкий шум с «качающейся» частотой — дерево о дерево
static void synth_creak(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.55f);
    float y1 = 0.0f, y2 = 0.0f;

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = sinf(PI*t);            // плавно нарастает и гаснет

        // Узкополосный шум через два полюса
        float n = frand();
        float coef = 0.88f + 0.06f*sinf(2.0f*PI*3.0f*t);
        y1 = y1*coef + n*(1.0f - coef);
        y2 = y2*coef + y1*(1.0f - coef);

        float s = y2*env*1.7f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Капля: резкий «пик» с водянистым послезвучием
static void synth_drip(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.35f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-12.0f*t);

        float freq = 900.0f + 1400.0f*t;      // скольжение вверх
        float s = sinf(2.0f*PI*freq*t)*env*0.35f;

        // Капля чуть «плюхает»
        if (t < 0.02f) s += frand()*0.15f*(1.0f - t/0.02f);

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Урон: короткий глухой удар + шум
static void synth_hurt(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.25f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-6.0f*t);

        float s = sinf(2.0f*PI*(150.0f - 90.0f*t)*t)*env*0.55f;
        s += frand()*env*0.25f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Вздох: шум через «дыхательный» фильтр, две фазы
static void synth_breath(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.9f);
    float lp = 0.0f;

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;

        // вдох (0..0.45) и выдох (0.55..1), между ними тишина
        float env = 0.0f;
        if (t < 0.45f)      env = sinf(PI*t/0.45f);
        else if (t > 0.55f) env = sinf(PI*(t - 0.55f)/0.45f)*0.8f;

        lp += (frand() - lp)*(0.10f + 0.06f*sinf(2.0f*PI*2.0f*t));

        float s = lp*env*0.55f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Крафт: три ноты вверх, «сделал вещь»
static void synth_craft(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.35f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-3.0f*t);

        float step = (t < 0.33f) ? 0.0f : (t < 0.66f ? 1.0f : 2.0f);
        float freq = 392.0f*powf(1.26f, step);

        float s = sinf(2.0f*PI*freq*t)*env*0.28f;
        s += sinf(2.0f*PI*freq*1.5f*t)*env*0.10f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Отказ: короткий низкий «буп»
static void synth_deny(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.16f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-7.0f*t);

        float s = sinf(2.0f*PI*(190.0f - 40.0f*t)*t)*env*0.40f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Гул подземелья: две почти совпадающие низкие синусоиды дают «биения»
static void synth_hum(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*3.0f);      // три секунды, играем в петлю

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)AUDIO_RATE;

        float s = sinf(2.0f*PI*48.0f*t)*0.20f
                + sinf(2.0f*PI*48.7f*t)*0.16f
                + sinf(2.0f*PI*96.5f*t)*0.05f;

        // Плавный вход-выход, чтобы петля не «щёлкала» на стыке
        float edge = 1.0f;
        float tedge = 0.15f;
        if (t < tedge) edge = t/tedge;
        float left = (float)(frames - i)/(float)AUDIO_RATE;
        if (left < tedge) edge = (edge < left/tedge) ? edge : left/tedge;

        b->data[b->count++] = (short)(clampf(s*edge, -1.0f, 1.0f)*30000.0f);
    }
}

// -----------------------------------------------------------------------------
//  Загрузка
// -----------------------------------------------------------------------------
typedef void (*TSynth)(TBuf *, float);

static bool make_sound(Sound *out, TSynth fn, float arg)
{
    TBuf buf;
    int frames = (int)(AUDIO_RATE*1.0f);

    // Запас на самый длинный звук
    if (!buf_alloc(&buf, frames*4)) return false;

    if (fn) fn(&buf, arg);

    Wave w = buf_to_wave(&buf);
    Sound s = LoadSoundFromWave(w);

    // Данные уже скопированы в звук — буфер можно освобождать
    buf_free(&buf);

    if (!IsSoundValid(s)) return false;

    *out = s;
    return true;
}

// Обёртки под сигнатуру «одна функция — один звук»
static void s_step(TBuf *b, float tone)  { synth_step(b, tone > 0.0f ? tone : 1.0f); }
static void s_land(TBuf *b, float a)     { (void)a; synth_land(b); }
static void s_pickup(TBuf *b, float a)   { (void)a; synth_pickup(b); }
static void s_coin(TBuf *b, float a)     { (void)a; synth_coin(b); }
static void s_creak(TBuf *b, float a)    { (void)a; synth_creak(b); }
static void s_drip(TBuf *b, float a)     { (void)a; synth_drip(b); }
static void s_hurt(TBuf *b, float a)     { (void)a; synth_hurt(b); }
static void s_breath(TBuf *b, float a)   { (void)a; synth_breath(b); }
static void s_craft(TBuf *b, float a)    { (void)a; synth_craft(b); }
static void s_deny(TBuf *b, float a)     { (void)a; synth_deny(b); }
static void s_hum(TBuf *b, float a)      { (void)a; synth_hum(b); }

// -----------------------------------------------------------------------------
//  Паки звуков
// -----------------------------------------------------------------------------
//  Обходим папку пака: файлы и подпапки. Имя звука = «подпапка/файл» без расширения.
//  Так структура повторяет Source (physics/, ambient/, buttons/, npc/, ui/).
//  Форматы: .wav и .ogg — raylib читает оба.
static const char *sound_ext(const char *base)
{
    static const char *exts[] = { ".wav", ".ogg", ".flac", ".mp3" };
    size_t blen = strlen(base);

    for (int i = 0; i < (int)(sizeof(exts)/sizeof(exts[0])); i++)
    {
        size_t elen = strlen(exts[i]);
        if (blen > elen && tstr_ieq(base + blen - elen, exts[i])) return exts[i];
    }

    return NULL;
}

static int scan_pack_dir(TAudio *a, const char *dir, const char *prefix, int depth)
{
    if (!a || depth > 3) return 0;

    FilePathList files = LoadDirectoryFiles(dir);

    int added = 0;

    for (unsigned int i = 0; i < files.count; i++)
    {
        const char *path = files.paths[i];

        // Имя файла без каталога
        const char *base = path;
        for (const char *p = path; *p; p++)
            if (*p == '/') base = p + 1;

        // Папка? Тогда заходим внутрь с префиксом.
        // DirectoryExists() есть не везде (и в тестовой заглушке ведёт себя
        // иначе), поэтому проверяем по расширению: ведём себя предсказуемо.
        const char *ext = sound_ext(base);

        if (!ext)
        {
            char sub_prefix[TAUDIO_NAME_MAX*2];
            if (prefix[0]) snprintf(sub_prefix, sizeof(sub_prefix), "%s/%s", prefix, base);
            else           snprintf(sub_prefix, sizeof(sub_prefix), "%s", base);

            added += scan_pack_dir(a, path, sub_prefix, depth + 1);
            continue;
        }

        size_t len = strlen(base);
        size_t ext_len = strlen(ext);
        if (len <= ext_len) continue;

        if (a->pack_count >= TAUDIO_MAX)
        {
            TLOG_WARN("пак звуков полон: %d файлов", TAUDIO_MAX);
            break;
        }

        Sound snd = LoadSound(path);
        if (!IsSoundValid(snd))
        {
            TLOG_WARN("звук не загрузился: %s", path);
            continue;
        }

        TSample *sm = &a->pack[a->pack_count++];

        char stem[TAUDIO_NAME_MAX];
        int copy = (int)(len - ext_len);
        if (copy > (int)sizeof(stem) - 1) copy = (int)sizeof(stem) - 1;
        memcpy(stem, base, (size_t)copy);
        stem[copy] = '\0';

        if (prefix[0]) snprintf(sm->name, sizeof(sm->name), "%s/%s", prefix, stem);
        else           snprintf(sm->name, sizeof(sm->name), "%s", stem);

        sm->sound = snd;
        added++;
    }

    UnloadDirectoryFiles(files);
    return added;
}

int taudio_load_pack(TAudio *a, const char *assets_dir, const char *pack)
{
    if (!a || !assets_dir || !pack || !pack[0]) return 0;

    char dir[700];
    snprintf(dir, sizeof(dir), "%s/audio/%s", assets_dir, pack);

    if (!DirectoryExists(dir))
    {
        TLOG_INFO("пака звуков «%s» нет — работаем на встроенных", pack);
        return 0;
    }

    int before = a->pack_count;
    int n = scan_pack_dir(a, dir, "", 0);

    // Ничего не «сбрасываем»: счётчик уже вырос внутри обхода. Раньше здесь
    // pack_count обнулялся, и пак терялся целиком.
    if (n <= 0)
    {
        a->pack_count = before;
        return 0;
    }

    snprintf(a->pack_name, sizeof(a->pack_name), "%s", pack);

    if (!strcmp(pack, "custom"))
        TLOG_INFO("свои звуки: %d файлов (перекрывают пак «hl2like»)", n);
    else
        TLOG_INFO("пак звуков «%s»: %d файлов", pack, n);
    return n;
}

int taudio_pack_count(const TAudio *a) { return a ? a->pack_count : 0; }

// Файл — вариант шага? ОДИН признак: он лежит в папке steps/.
//
// Имя внутри папки любое (concrete1.wav, камень-мокрый-1.wav) — человек
// приносит готовые записи и переименовывать их не станет.
//
// Почему НЕ «имя начинается с step_»: так назывались наши ui/step_stone_*,
// и это правило смешивало их с чужими файлами в один набор. Игрок сказал
// прямо: нужны только его звуки, а не смесь с репозиторием. Наши шаги
// удалены из пака вовсе, а правило осталось одно — папка.
static bool is_step_variant(const char *name)
{
    if (!name || !name[0]) return false;

    if (!strncmp(name, "steps/", 6)) return true;
    if (strstr(name, "/steps/")) return true;

    return false;
}

int taudio_collect_steps(const TAudio *a, const char **names, int max)
{
    if (!a) return 0;

    int found = 0;

    // Идём С КОНЦА — тем же правилом, что pack_find: если звук с одним и тем
    // же именем лежит и в hl2like/, и в custom/, играть должен custom.
    // Поэтому варианты в списке идут в порядке «свой важнее встроенного».
    for (int i = a->pack_count - 1; i >= 0; i--)
    {
        const char *name = a->pack[i].name;
        if (!is_step_variant(name)) continue;

        // Один и тот же файл может лежать и в hl2like/, и в custom/ — имя у
        // них общее. Без этой проверки такой вариант попадал бы в список
        // дважды и звучал вдвое чаще остальных. Играет всё равно последний
        // (его и найдёт pack_find), поэтому повтор просто пропускаем.
        if (names)
        {
            bool dup = false;
            for (int j = 0; j < found && j < max; j++)
                if (!strcmp(names[j], name)) { dup = true; break; }

            if (dup) continue;
        }

        if (names && found < max) names[found] = name;
        found++;
    }

    return (names && found > max) ? max : found;
}

const char *taudio_pack_name(const TAudio *a) { return a ? a->pack_name : ""; }

// Ищем с конца: паки грузятся по очереди, и последний важнее — так
// папка custom/ может перекрыть любой звук из hl2like/, не трогая его.
static int pack_find(const TAudio *a, const char *name)
{
    if (!a || !name || !name[0]) return -1;

    for (int i = a->pack_count - 1; i >= 0; i--)
        if (!strcmp(a->pack[i].name, name)) return i;

    return -1;
}

// Есть ли такой звук в паке. Нужно тестам: имя с папкой («physics/...»)
// или без неё — ошибка в строке не видна до запуска, а звук просто молчит.
bool taudio_has_named(const TAudio *a, const char *name)
{
    return pack_find(a, name) >= 0;
}

bool taudio_play_named(TAudio *a, const char *name, float pitch, float volume)
{
    if (!a || !a->ready) return false;

    int i = pack_find(a, name);
    if (i < 0) return false;   // нет такого — вызывающий сыграет запасной

    if (pitch <= 0.0f) pitch = 1.0f;
    if (volume <= 0.0f) volume = 1.0f;

    SetSoundVolume(a->pack[i].sound, a->volume*volume);
    SetSoundPitch(a->pack[i].sound, clampf(pitch, 0.5f, 2.0f));
    PlaySound(a->pack[i].sound);

    a->played++;
    return true;
}

// Петля: раньше мы просто звали PlaySound раз в начале игры, и гул
// обрывался через 3 секунды. Теперь помним, что играем петлёй, и в
// taudio_update перезапускаем, когда файл доиграл.
bool taudio_play_named_loop(TAudio *a, const char *name, float volume)
{
    if (!a || !a->ready) return false;
    if (volume <= 0.0f) volume = 1.0f;

    // Уже играет эта же петля — только подкручиваем громкость
    if (a->pack_loop >= 0 && a->pack_loop < a->pack_count &&
        !strcmp(a->pack[a->pack_loop].name, name ? name : ""))
    {
        a->pack_loop_volume = volume;
        SetSoundVolume(a->pack[a->pack_loop].sound, a->volume*volume);
        return true;
    }

    int i = pack_find(a, name);
    if (i < 0) return false;

    taudio_stop_named_loop(a);

    SetSoundVolume(a->pack[i].sound, a->volume*volume);
    SetSoundPitch(a->pack[i].sound, 1.0f);
    PlaySound(a->pack[i].sound);

    a->pack_loop = i;
    a->pack_loop_volume = volume;
    a->played++;
    return true;
}

void taudio_stop_named_loop(TAudio *a)
{
    if (!a) return;

    if (a->pack_loop >= 0 && a->pack_loop < a->pack_count)
        StopSound(a->pack[a->pack_loop].sound);

    a->pack_loop = -1;
}

// Зовётся каждый кадр: петля кончилась — начинаем снова.
void taudio_update(TAudio *a)
{
    if (!a) return;
    if (a->pack_loop < 0 || a->pack_loop >= a->pack_count) return;

    Sound s = a->pack[a->pack_loop].sound;

    if (!IsSoundPlaying(s))
    {
        SetSoundVolume(s, a->volume*a->pack_loop_volume);
        SetSoundPitch(s, 1.0f);
        PlaySound(s);
    }
}

bool taudio_init(TAudio *a, const char *assets_dir)
{
    if (!a) return false;
    memset(a, 0, sizeof(*a));
    a->volume = 0.7f;
    a->pack_loop = -1;
    a->last_step = -1;   // «ещё ничего не играли», а не «сыграл нулевой»

    InitAudioDevice();

    struct { TSoundId id; TSynth fn; float arg; const char *name; } table[] = {
        { TSND_STEP,   s_step,   1.0f, "step"   },
        { TSND_LAND,   s_land,   0.0f, "land"   },
        { TSND_PICKUP, s_pickup, 0.0f, "pickup" },
        { TSND_COIN,   s_coin,   0.0f, "coin"   },
        { TSND_CREAK,  s_creak,  0.0f, "creak"  },
        { TSND_DRIP,   s_drip,   0.0f, "drip"   },
        { TSND_HURT,   s_hurt,   0.0f, "hurt"   },
        { TSND_BREATH, s_breath, 0.0f, "breath" },
        { TSND_CRAFT,  s_craft,  0.0f, "craft"  },
        { TSND_DENY,   s_deny,   0.0f, "deny"   },
        { TSND_HUM,    s_hum,    0.0f, "hum"    },
    };

    int loaded = 0;

    for (int i = 0; i < (int)(sizeof(table)/sizeof(table[0])); i++)
    {
        Sound snd = { 0 };
        if (make_sound(&snd, table[i].fn, table[i].arg))
        {
            a->sounds[table[i].id] = snd;
            loaded++;
        }
        else
        {
            TLOG_WARN("звук «%s» не собрался", table[i].name);
        }
    }

    // Если рядом с игрой лежит свой .wav/.ogg — он важнее синтезированного.
    // Так можно заменить любой звук, не трогая код.
    {
        const char *names[TSND_COUNT] = {
            "step", "land", "pickup", "coin", "creak", "drip",
            "hurt", "breath", "craft", "deny", "hum"
        };

        for (int i = 0; i < TSND_COUNT; i++)
        {
            char path[600];
            const char *exts[2] = { "wav", "ogg" };
            bool found = false;

            for (int e = 0; e < 2 && !found; e++)
            {
                snprintf(path, sizeof(path), "%s/audio/%s.%s", assets_dir, names[i], exts[e]);
                if (!FileExists(path)) continue;

                Sound custom = LoadSound(path);
                if (!IsSoundValid(custom)) continue;

                if (IsSoundValid(a->sounds[i])) UnloadSound(a->sounds[i]);
                a->sounds[i] = custom;
                found = true;
            }

            if (!found) continue;

            TLOG_INFO("звук «%s» взят из файла: %s", names[i], path);
        }
    }

    a->ready = (loaded > 0);
    SetMasterVolume(a->volume);

    TLOG_INFO("звук: собрано %d из %d", loaded, (int)TSND_COUNT);

    // Пак с диска (если есть) — он расширяет набор, а не заменяет:
    // встроенные всегда работают, даже если папки нет.
    taudio_load_pack(a, assets_dir, "hl2like");

    // Личные звуки игрока. Грузим вторыми, поэтому они перекрывают пак:
    // положил assets/audio/custom/ui/coin.wav — услышишь его, а не наш.
    taudio_load_pack(a, assets_dir, "custom");

    return a->ready;
}

void taudio_shutdown(TAudio *a)
{
    if (!a) return;

    taudio_stop_named_loop(a);

    for (int i = 0; i < TSND_COUNT; i++)
        if (IsSoundValid(a->sounds[i])) UnloadSound(a->sounds[i]);

    for (int i = 0; i < a->pack_count; i++)
        if (IsSoundValid(a->pack[i].sound)) UnloadSound(a->pack[i].sound);

    memset(a, 0, sizeof(*a));

    CloseAudioDevice();
}

void taudio_play(TAudio *a, TSoundId id, float pitch)
{
    if (!a || !a->ready) return;
    if (id < 0 || id >= TSND_COUNT) return;
    if (!IsSoundValid(a->sounds[id])) return;

    if (pitch <= 0.0f) pitch = 1.0f;
    pitch = clampf(pitch, 0.5f, 2.0f);

    SetSoundVolume(a->sounds[id], a->volume);
    SetSoundPitch(a->sounds[id], pitch);
    PlaySound(a->sounds[id]);

    a->played++;
}

void taudio_step(TAudio *a, float speed01)
{
    if (!a || !a->ready) return;

    // Чем быстрее идёшь, тем выше и «чаще» шаг. Небольшой разброс тона —
    // чтобы шаги не звучали как метроном (это была частая жалоба в 2004-м).
    float base = 0.92f + speed01*0.22f;
    float jitter = 0.96f + ((float)(g_seed % 1000)/1000.0f)*0.08f;

    // Набор шагов — ТОЛЬКО свои файлы из custom/steps/. В паке hl2like
    // шагов больше нет (их удалили по просьбе игрока): смесь «мои + наши»
    // звучала как чужие шаги между его записями.
    //
    // Нет своих файлов — играет встроенный синтез ниже. Это не заглушка
    // «вместо», а обычный звук движка: игра не должна оставаться без шага.
    const char *names[TAUDIO_STEP_VARIANTS];
    int n = taudio_collect_steps(a, names, TAUDIO_STEP_VARIANTS);

    if (n > 0)
    {
        // Выбор — из своего ГСЧ, а не rand(): тот зависит от вызовов в других
        // местах кадра, и «случайный» шаг начинал повторяться. Плюс запрет
        // двух одинаковых подряд — иначе на слух всё равно «один звук».
        int pick = (int)((g_seed >> 16) % (unsigned)n);
        g_seed = g_seed*1664525u + 1013904223u;

        if (n > 1 && pick == a->last_step) pick = (pick + 1) % n;
        a->last_step = pick;

        if (taudio_play_named(a, names[pick], base*jitter, 1.0f)) return;
    }

    taudio_play(a, TSND_STEP, base*jitter);
}

void taudio_start_hum(TAudio *a)
{
    if (!a || !a->ready) return;
    if (!IsSoundValid(a->sounds[TSND_HUM])) return;

    SetSoundVolume(a->sounds[TSND_HUM], a->volume*0.55f);
    SetSoundPitch(a->sounds[TSND_HUM], 1.0f);
    PlaySound(a->sounds[TSND_HUM]);
}
