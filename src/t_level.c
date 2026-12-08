// =============================================================================
//  t_level.c
// =============================================================================
#include "t_level.h"
#include "t_log.h"

void tlevel_clear(TLevel *lvl, const char *name)
{
    memset(lvl, 0, sizeof(*lvl));
    lvl->width = 0;
    lvl->height = 0;
    snprintf(lvl->name, sizeof(lvl->name), "%s", name ? name : "untitled");
    lvl->start_yaw = 0.0f;
    lvl->start_position = (Vector3){ 0.0f, 0.0f, 0.0f };

    for (int y = 0; y < TLEVEL_MAX_H; y++)
        for (int x = 0; x < TLEVEL_MAX_W; x++)
            lvl->cells[y][x] = TCELL_WALL;
}

// Символ -> тип клетки. '\0' если символ неизвестен.
static int char_to_cell(char c)
{
    switch (c)
    {
        case '#': return TCELL_WALL;
        case '.': return TCELL_FLOOR;
        case ',': return TCELL_CARPET;
        case 'T': return TCELL_TORCH;
        case 'S': return TCELL_START;
        case 'M': return TCELL_PROP;
        default:  return -1;
    }
}

bool tlevel_parse(TLevel *lvl, const char *text, int start_x, int start_y,
                  char *err, int err_cap)
{
    if (err && err_cap > 0) err[0] = '\0';

    tlevel_clear(lvl, "level");

    if (!text) { if (err) snprintf(err, err_cap, "пустой текст уровня"); return false; }

    const char *p = text;

    // Строки карты собираем во временный буфер фиксированной ширины,
    // а потом переносим в cells — это позволяет обрабатывать разную длину строк.
    int rows = 0;
    int max_w = 0;
    int start_found_x = -1, start_found_y = -1;

    static unsigned char row_buf[TLEVEL_MAX_W];
    static unsigned char rows_buf[TLEVEL_MAX_H][TLEVEL_MAX_W];

    while (*p && rows < TLEVEL_MAX_H)
    {
        // Пропускаем перевод строки
        int w = 0;
        bool has_cells = false;

        while (*p && *p != '\n' && *p != '\r')
        {
            int cell = char_to_cell(*p);
            if (cell >= 0)
            {
                if (w < TLEVEL_MAX_W)
                {
                    row_buf[w] = (unsigned char)cell;
                    if (cell == TCELL_START)
                    {
                        if (start_found_x < 0) { start_found_x = w; start_found_y = rows; }
                    }
                    w++;
                    has_cells = true;
                }
            }
            else if (*p == ' ' || *p == '\t')
            {
                // пробелы между символами допускаем (удобно рисовать карту)
            }
            else
            {
                if (err) snprintf(err, err_cap, "неизвестный символ '%c' в строке %d", *p, rows + 1);
                return false;
            }
            p++;
        }

        if (*p == '\r') p++;
        if (*p == '\n') p++;

        if (!has_cells) continue;   // пустая строка — не часть карты

        if (w > max_w) max_w = w;
        memcpy(rows_buf[rows], row_buf, (size_t)w);
        // Добиваем строку стенами, чтобы прямоугольник был ровным
        for (int i = w; i < TLEVEL_MAX_W; i++) rows_buf[rows][i] = TCELL_WALL;
        rows++;
    }

    if (rows == 0 || max_w == 0)
    {
        if (err) snprintf(err, err_cap, "в карте нет ни одной клетки");
        return false;
    }

    lvl->width = max_w;
    lvl->height = rows;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < TLEVEL_MAX_W; x++)
            lvl->cells[y][x] = rows_buf[y][x];

    // Считаем факелы и пропы, определяем старт
    lvl->torch_count = 0;
    lvl->prop_count = 0;

    for (int y = 0; y < lvl->height; y++)
    {
        for (int x = 0; x < lvl->width; x++)
        {
            if (lvl->cells[y][x] == TCELL_TORCH) lvl->torch_count++;
            if (lvl->cells[y][x] == TCELL_PROP)  lvl->prop_count++;
        }
    }

    if (start_found_x >= 0)
    {
        lvl->start_position = tlevel_cell_to_world(start_found_x, start_found_y);
    }
    else
    {
        if (start_x < 0) start_x = lvl->width/2;
        if (start_y < 0) start_y = lvl->height/2;
        lvl->start_position = tlevel_cell_to_world(start_x, start_y);
    }

    // Смотрим на север (в -Z) — в комнате это обычно "в стену", зато
    // предсказуемо; в конкретных уровнях угол задаётся в коде.
    lvl->start_yaw = 0.0f;

    TLOG_INFO("уровень '%s': %dx%d, факелов %d, пропов %d, старт (%.1f, %.1f)",
              lvl->name, lvl->width, lvl->height, lvl->torch_count,
              lvl->prop_count, lvl->start_position.x, lvl->start_position.z);
    return true;
}

int tlevel_to_text(const TLevel *lvl, char *buf, int cap)
{
    int n = 0;
    for (int y = 0; y < lvl->height; y++)
    {
        for (int x = 0; x < lvl->width; x++)
        {
            char c = '#';
            switch (lvl->cells[y][x])
            {
                case TCELL_WALL:   c = '#'; break;
                case TCELL_FLOOR:  c = '.'; break;
                case TCELL_CARPET: c = ','; break;
                case TCELL_TORCH:  c = 'T'; break;
                case TCELL_START:  c = 'S'; break;
                case TCELL_PROP:   c = 'M'; break;
                default: break;
            }
            if (n + 1 >= cap) { if (cap > 0) buf[cap - 1] = '\0'; return -1; }
            buf[n++] = c;
        }
        if (n + 1 >= cap) { if (cap > 0) buf[cap - 1] = '\0'; return -1; }
        buf[n++] = '\n';
    }
    buf[n] = '\0';
    return n;
}

Vector3 tlevel_cell_to_world(int cx, int cy)
{
    return (Vector3){
        ((float)cx + 0.5f)*T_TILE_SIZE,
        0.0f,
        ((float)cy + 0.5f)*T_TILE_SIZE
    };
}

void tlevel_world_to_cell(Vector3 pos, int *cx, int *cy)
{
    if (cx) *cx = (int)floorf(pos.x/T_TILE_SIZE);
    if (cy) *cy = (int)floorf(pos.z/T_TILE_SIZE);
}

TCellType tlevel_cell(const TLevel *lvl, int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= lvl->width || cy >= lvl->height) return TCELL_WALL;
    return (TCellType)lvl->cells[cy][cx];
}

bool tlevel_is_walkable(const TLevel *lvl, int cx, int cy)
{
    TCellType c = tlevel_cell(lvl, cx, cy);
    return c == TCELL_FLOOR || c == TCELL_CARPET || c == TCELL_TORCH ||
           c == TCELL_START || c == TCELL_PROP;
}

uint32_t tlevel_hash(const TLevel *lvl)
{
    uint32_t h = 2166136261u;
    h ^= (uint32_t)lvl->width;  h *= 16777619u;
    h ^= (uint32_t)lvl->height; h *= 16777619u;

    for (int y = 0; y < lvl->height; y++)
    {
        for (int x = 0; x < lvl->width; x++)
        {
            h ^= (uint32_t)lvl->cells[y][x];
            h *= 16777619u;
        }
    }
    return h;
}
