// =============================================================================
//  t_log.c
// =============================================================================
// POSIX: localtime_r, clock_gettime, mkdir
#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
    #define _POSIX_C_SOURCE 200809L
#endif

#include "t_log.h"

#include <stdarg.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>

// Метка времени ОТ СТАРТА ПРОЦЕССА.
//
//  Зачем: иначе загрузку не измерить. Абсолютные часы в логе есть, но по ним
//  приходится вычитать вручную, и на древнем винчестере разница между
//  «щелчок» и «четыре секунды» ищется глазами по файлу.
//
//  Нужна именно для загрузки: строка «[ 1.842] шаг: ...» говорит, что к этой
//  секунде мы уже там, и видно, какой шаг виноват.
static struct timespec g_start;
static bool g_start_valid = false;

static double since_start_ms(void)
{
    if (!g_start_valid) return 0.0;

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    double a = (double)g_start.tv_sec*1000.0 + (double)g_start.tv_nsec/1.0e6;
    double b = (double)now.tv_sec*1000.0 + (double)now.tv_nsec/1.0e6;

    return b - a;
}

static FILE *g_log_file = NULL;
static TLogLevel g_min_level = TLOG_INFO;
static TLogSink g_hud_sink = NULL;

static const char *level_name(TLogLevel l)
{
    switch (l)
    {
        case TLOG_INFO:  return "INFO ";
        case TLOG_WARN:  return "WARN ";
        case TLOG_ERROR: return "ERROR";
        case TLOG_DEBUG: return "DEBUG";
        default:         return "?????";
    }
}

// mkdir -p для пути к файлу: logs/engine.log -> создаём "logs"
static void ensure_parent_dir(const char *path)
{
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", path);

    for (char *p = buf + 1; *p; p++)
    {
        if (*p == '/')
        {
            *p = '\0';
            mkdir(buf, 0755);
            *p = '/';
        }
    }
}

double tlog_ms_since_start(void)
{
    return since_start_ms();
}

void tlog_open_file(const char *path)
{
    // Старт отсчёта — вот прямо сейчас, до всего остального. Дальше все
    // записи в лог идут с меткой «сколько прошло с запуска».
    clock_gettime(CLOCK_MONOTONIC, &g_start);
    g_start_valid = true;

    ensure_parent_dir(path);

    g_log_file = fopen(path, "a");
    if (!g_log_file)
    {
        fprintf(stderr, "[log] не смог открыть '%s', пишу только в консоль\n", path);
        return;
    }

    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    fprintf(g_log_file, "\n===== запуск %04d-%02d-%02d %02d:%02d:%02d =====\n",
            tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
            tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    fflush(g_log_file);
}

void tlog_close(void)
{
    if (g_log_file)
    {
        fclose(g_log_file);
        g_log_file = NULL;
    }
}

void tlog_set_level(TLogLevel min_level)
{
    g_min_level = min_level;
}

void tlog_set_hud_sink(TLogSink sink)
{
    g_hud_sink = sink;
}

void tlog_msg(TLogLevel level, const char *fmt, ...)
{
    if (level < g_min_level) return;

    char text[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);

    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv;
    localtime_r(&ts.tv_sec, &tmv);

    char stamp[32];
    snprintf(stamp, sizeof(stamp), "%02d:%02d:%02d.%03ld",
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, ts.tv_nsec/1000000L);

    // В консоль: цветной уровень для быстрого поиска ошибок глазами
    const char *color = "";
    const char *reset = "";
    if (level == TLOG_ERROR) { color = "\033[31m"; reset = "\033[0m"; }
    else if (level == TLOG_WARN) { color = "\033[33m"; reset = "\033[0m"; }

    // Две метки: настенные часы (когда) и время от запуска (сколько ждали).
    // Вторая — главная при разборе «игра долго грузится».
    fprintf(stdout, "[%s %7.3f] %s%s%s %s\n", stamp, since_start_ms()/1000.0,
            color, level_name(level), reset, text);
    fflush(stdout);

    if (g_log_file)
    {
        fprintf(g_log_file, "[%s %7.3f] %s %s\n", stamp, since_start_ms()/1000.0,
                level_name(level), text);
        fflush(g_log_file);
    }

    if (g_hud_sink) g_hud_sink(text);
}

double tlog_mark(const char *what, double started_at_ms)
{
    double spent = since_start_ms() - started_at_ms;

    tlog_msg(TLOG_INFO, "загрузка: %-22s %6.1f мс", what ? what : "?", spent);

    return since_start_ms();
}
