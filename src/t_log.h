// =============================================================================
//  t_log.h — маленький логгер
// =============================================================================
//  Зачем свой, если raylib тоже логирует: raylib всё пишет в stdout, а нам
//  нужен единый вид, метки времени и запись в файл (logs/engine.log),
//  чтобы после падения можно было посмотреть, что произошло.
// =============================================================================
#ifndef T_LOG_H
#define T_LOG_H

#include "t_common.h"

// Чем выше значение — тем серьёзнее сообщение.
// Уровень вывода (tlog_set_level) отсекает всё, что "легче" него.
typedef enum {
    TLOG_DEBUG = 0,   // подробности для отладки
    TLOG_INFO,        // обычная работа
    TLOG_WARN,        // что-то подозрительное, но не смертельное
    TLOG_ERROR,       // ошибка
} TLogLevel;

// Открыть лог-файл (создаёт папку при необходимости). Если не удалось —
// работаем только в консоль, это не фатально.
void tlog_open_file(const char *path);
void tlog_close(void);
void tlog_set_level(TLogLevel min_level);

// Сколько миллисекунд прошло с открытия лога (то есть примерно с запуска).
// Нужно, чтобы измерять загрузку: «текстуры 640 мс, звук 210 мс».
double tlog_ms_since_start(void);

// Отметка шага загрузки: пишет в лог строку «загрузка: <что> — <сколько>»
// и возвращает время ЭТОГО шага в миллисекундах. Зовите подряд:
//   double t0 = tlog_ms_since_start();
//   ...загрузка текстур...
//   tlog_mark("текстуры", t0);
double tlog_mark(const char *what, double started_at_ms);

// Когда включено, каждое сообщение дублируется в HUD-консоль (см. t_hud.h).
typedef void (*TLogSink)(const char *line);
void tlog_set_hud_sink(TLogSink sink);

void tlog_msg(TLogLevel level, const char *fmt, ...) T_PRINTF(2, 3);

#define TLOG_INFO(...)  tlog_msg(TLOG_INFO,  __VA_ARGS__)
#define TLOG_WARN(...)  tlog_msg(TLOG_WARN,  __VA_ARGS__)
#define TLOG_ERROR(...) tlog_msg(TLOG_ERROR, __VA_ARGS__)
#define TLOG_DEBUG(...) tlog_msg(TLOG_DEBUG, __VA_ARGS__)

#endif // T_LOG_H
