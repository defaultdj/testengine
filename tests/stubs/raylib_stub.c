// =============================================================================
//  tests/stubs/raylib_stub.c — реализация заглушки
// =============================================================================
//  Всё, что рисует, — пустые функции. Всё, что выделяет память (меши, картинки),
//  делает это по-настоящему: так мы проверяем, что движок не течёт и не падает.
// =============================================================================
#include "raylib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <stdarg.h>
#include <math.h>

const Color WHITE = { 255, 255, 255, 255 };
const Color BLACK = { 0, 0, 0, 255 };
const Color BLANK = { 0, 0, 0, 0 };
const Color RED   = { 230, 41, 55, 255 };
const Color GOLD  = { 255, 203, 0, 255 };

// --- Управление "сессией" ----------------------------------------------------
static int g_frame_limit = 3;
static int g_frame_count = 0;
static float g_last_dt = 1.0f/60.0f;

// Счётчики вызовов: нужны тестам, чтобы убедиться, что кадр реально прошёл
#define MAX_COUNTERS 32
static struct { char name[32]; int count; } g_counters[MAX_COUNTERS];
static int g_counter_count = 0;

static void bump(const char *name)
{
    for (int i = 0; i < g_counter_count; i++)
    {
        if (!strcmp(g_counters[i].name, name)) { g_counters[i].count++; return; }
    }
    if (g_counter_count < MAX_COUNTERS)
    {
        snprintf(g_counters[g_counter_count].name, sizeof(g_counters[0].name), "%s", name);
        g_counters[g_counter_count].count = 1;
        g_counter_count++;
    }
}

int StubCallCount(const char *name)
{
    for (int i = 0; i < g_counter_count; i++)
        if (!strcmp(g_counters[i].name, name)) return g_counters[i].count;
    return 0;
}

int  StubFrameLimit(void) { return g_frame_limit; }
void StubSetFrameLimit(int frames) { g_frame_limit = frames; }
int  StubFrameCount(void) { return g_frame_count; }

// --- Окно --------------------------------------------------------------------
void InitWindow(int w, int h, const char *title)
{
    bump("InitWindow");
    (void)w; (void)h; (void)title;
}

void CloseWindow(void) { bump("CloseWindow"); }
bool WindowShouldClose(void) { return g_frame_count >= g_frame_limit; }
void SetConfigFlags(unsigned int flags) { (void)flags; }
void SetTargetFPS(int fps) { (void)fps; }
float GetFrameTime(void) { return g_last_dt; }
int GetFPS(void) { return 60; }
int GetScreenWidth(void) { return 1280; }
int GetScreenHeight(void) { return 720; }
int GetMonitorRefreshRate(int monitor) { (void)monitor; return 60; }
void SetWindowMinSize(int w, int h) { (void)w; (void)h; }
void SetWindowTitle(const char *title) { (void)title; }
void SetExitKey(int key) { (void)key; }
void ToggleFullscreen(void) { bump("ToggleFullscreen"); }
bool IsWindowResized(void) { return false; }

// --- Рисование ---------------------------------------------------------------
void BeginDrawing(void) { bump("BeginDrawing"); }
void EndDrawing(void) { bump("EndDrawing"); g_frame_count++; }
void ClearBackground(Color color) { (void)color; }
void BeginMode3D(Camera3D camera) { bump("BeginMode3D"); (void)camera; }
void EndMode3D(void) { bump("EndMode3D"); }
void BeginBlendMode(int mode) { (void)mode; }
void EndBlendMode(void) { }
void DrawMesh(Mesh mesh, Material material, Matrix transform)
{
    bump("DrawMesh");
    (void)mesh; (void)material; (void)transform;
}
void DrawModel(Model model, Vector3 position, float scale, Color tint)
{
    bump("DrawModel");
    (void)model; (void)position; (void)scale; (void)tint;
}
void DrawBillboardRec(Camera3D camera, Texture2D texture, Rectangle source,
                      Vector3 position, Vector2 size, Color tint)
{
    bump("DrawBillboardRec");
    (void)camera; (void)texture; (void)source; (void)position; (void)size; (void)tint;
}
void DrawGrid(int slices, float spacing) { (void)slices; (void)spacing; }
void DrawCube(Vector3 position, float width, float height, float depth, Color color)
{ bump("DrawCube"); (void)position; (void)width; (void)height; (void)depth; (void)color; }
void DrawCubeWires(Vector3 position, float width, float height, float depth, Color color)
{ (void)position; (void)width; (void)height; (void)depth; (void)color; }
void DrawText(const char *text, int x, int y, int size, Color color)
{
    bump("DrawText");
    (void)text; (void)x; (void)y; (void)size; (void)color;
}
void DrawTextPro(Font font, const char *text, Vector2 position, Vector2 origin,
                 float rotation, float fontSize, float spacing, Color tint)
{
    bump("DrawTextPro");
    (void)font; (void)text; (void)position; (void)origin;
    (void)rotation; (void)fontSize; (void)spacing; (void)tint;
}

void DrawTextEx(Font font, const char *text, Vector2 position, float fontSize,
                float spacing, Color tint)
{
    bump("DrawTextEx");
    (void)font; (void)text; (void)position; (void)fontSize; (void)spacing; (void)tint;
}
Vector2 MeasureTextEx(Font font, const char *text, float fontSize, float spacing)
{
    (void)font; (void)spacing;
    // Грубая оценка ширины — для раскладки HUD в тесте этого достаточно
    return (Vector2){ (float)strlen(text)*fontSize*0.55f, fontSize };
}
void DrawRectangle(int x, int y, int w, int h, Color color) { (void)x;(void)y;(void)w;(void)h;(void)color; }
void DrawRectangleLines(int x, int y, int w, int h, Color color) { (void)x;(void)y;(void)w;(void)h;(void)color; }
void DrawTriangle3D(Vector3 a, Vector3 b, Vector3 c, Color col)
{ (void)a; (void)b; (void)c; (void)col; }

void DrawLine3D(Vector3 a, Vector3 b, Color c) { (void)a;(void)b;(void)c; }
void DrawLineEx(Vector2 a, Vector2 b, float thick, Color color)
{ (void)a; (void)b; (void)thick; (void)color; }

void DrawTexturePro(Texture2D t, Rectangle s, Rectangle d, Vector2 o, float rot, Color tint)
{ (void)t; (void)s; (void)d; (void)o; (void)rot; (void)tint; }

void DrawRing(Vector2 c, float ri, float ro, float a0, float a1, int seg, Color color)
{ (void)c; (void)ri; (void)ro; (void)a0; (void)a1; (void)seg; (void)color; }

void rlSetTexture(unsigned int id) { (void)id; }
void rlBegin(int mode) { (void)mode; }
void rlEnd(void) {}
void rlVertex3f(float x, float y, float z) { (void)x; (void)y; (void)z; }
void rlTexCoord2f(float x, float y) { (void)x; (void)y; }
void rlColor4ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{ (void)r; (void)g; (void)b; (void)a; }
void rlNormal3f(float x, float y, float z) { (void)x; (void)y; (void)z; }

void rlPushMatrix(void) {}
void rlPopMatrix(void) {}
void rlTranslatef(float x, float y, float z) { (void)x; (void)y; (void)z; }
void rlRotatef(float angle, float x, float y, float z) { (void)angle; (void)x; (void)y; (void)z; }

void rlDisableBackfaceCulling(void) { bump("rlDisableBackfaceCulling"); }
void rlEnableBackfaceCulling(void) { bump("rlEnableBackfaceCulling"); }

// --- rlgl: меши -------------------------------------------------------------
// Настоящий OpenGL просто запоминает байты в видеопамяти. Заглушка делает то же
// самое, но в обычной памяти — чтобы тест мог потом проверить геометрию
// (намотку, длины рёбер). t_mesh.c зовёт функции в таком порядке:
//     rlLoadVertexArray
//     rlLoadVertexBuffer(позиции)  -> rlSetVertexAttribute(0, ...)
//     rlLoadVertexBuffer(uv)       -> rlSetVertexAttribute(1, ...)
//     rlLoadVertexBuffer(нормали)  -> rlSetVertexAttribute(2, ...)
//     rlLoadVertexBufferElement(индексы)
//     rlDisableVertexArray          <- здесь меш "готов", сохраняем его
// Значит "последний загруженный буфер" — это ровно тот атрибут, которому
// сейчас назначают параметры.
static unsigned int g_next_gl_id = 100;

static void *g_last_buf = NULL;
static int   g_last_buf_bytes = 0;

// Последняя заливка rlUpdateVertexBuffer (см. ниже): по ней автотест
// проверяет, что затенение вершин реально пересчитано.
static void *g_last_update = NULL;
static int   g_last_update_bytes = 0;
static int   g_last_update_count = 0;

static void *g_pending_pos = NULL;
static void *g_pending_nrm = NULL;
static void *g_pending_uv  = NULL;
static void *g_pending_col = NULL;
static int   g_pending_pos_bytes = 0;
static int   g_pending_nrm_bytes = 0;
static int   g_pending_uv_bytes  = 0;
static int   g_pending_col_bytes = 0;
static unsigned short *g_pending_idx = NULL;
static int   g_pending_idx_count = 0;

// Определена ниже, после списка сохранённых мешей.
static void stub_commit_pending(void);

static void pending_clear(void)
{
    free(g_last_buf);    g_last_buf = NULL;    g_last_buf_bytes = 0;
    free(g_pending_pos); g_pending_pos = NULL; g_pending_pos_bytes = 0;
    free(g_pending_nrm); g_pending_nrm = NULL; g_pending_nrm_bytes = 0;
    free(g_pending_uv);  g_pending_uv = NULL;  g_pending_uv_bytes = 0;
    free(g_pending_idx); g_pending_idx = NULL; g_pending_idx_count = 0;
    free(g_pending_col); g_pending_col = NULL; g_pending_col_bytes = 0;
}

unsigned int rlLoadVertexArray(void) { pending_clear(); return g_next_gl_id++; }
bool rlEnableVertexArray(unsigned int vaoId) { (void)vaoId; return true; }
void rlUnloadVertexArray(unsigned int vaoId) { (void)vaoId; }

unsigned int rlLoadVertexBuffer(const void *buffer, int size, bool dynamic)
{
    (void)dynamic;
    free(g_last_buf);
    g_last_buf = NULL; g_last_buf_bytes = 0;
    if (buffer && size > 0)
    {
        g_last_buf = malloc((size_t)size);
        if (g_last_buf) { memcpy(g_last_buf, buffer, (size_t)size); g_last_buf_bytes = size; }
    }
    return g_next_gl_id++;
}

unsigned int rlLoadVertexBufferElement(const void *buffer, int size, bool dynamic)
{
    (void)dynamic;
    free(g_pending_idx);
    g_pending_idx = NULL; g_pending_idx_count = 0;
    if (buffer && size > 0)
    {
        g_pending_idx = (unsigned short *)malloc((size_t)size);
        if (g_pending_idx)
        {
            memcpy(g_pending_idx, buffer, (size_t)size);
            g_pending_idx_count = size/(int)sizeof(unsigned short);
        }
    }
    return g_next_gl_id++;
}

void rlEnableVertexBufferElement(unsigned int id) { (void)id; }
void rlDisableVertexBufferElement(void) { }
void rlUpdateVertexBuffer(unsigned int bufferId, const void *data, int dataSize, int offset)
{
    (void)bufferId;
    (void)offset;

    // Раньше здесь было «проглотить и забыть», и проверить пересчёт
    // затенения (tworld_update_shadows) было нельзя: tmesh_set_colors
    // «отрабатывал» в пустоту, а тест ставил CHECK(1).
    //  Теперь запоминаем последнюю заливку: по ней видно, считались ли
    //  цвета вообще и есть ли в них разброс (тень/свет), а не ровный тон.
    if (!data || dataSize <= 0) return;

    free(g_last_update);
    g_last_update = malloc((size_t)dataSize);
    if (g_last_update)
    {
        memcpy(g_last_update, data, (size_t)dataSize);
        g_last_update_bytes = dataSize;
        g_last_update_count++;
    }
}
void rlUnloadVertexBuffer(unsigned int vboId) { (void)vboId; }

// Здесь заглушка узнаёт, какому атрибуту принадлежит последний загруженный буфер.
void rlSetVertexAttribute(unsigned int index, int compSize, int type, bool normalized, int stride, int offset)
{
    (void)type; (void)normalized; (void)stride; (void)offset;
    if (!g_last_buf) return;

    void **dst = NULL;
    int  *dst_bytes = NULL;
    if (index == 0 && compSize == 3)      { dst = &g_pending_pos; dst_bytes = &g_pending_pos_bytes; }
    else if (index == 1 && compSize == 2) { dst = &g_pending_uv;  dst_bytes = &g_pending_uv_bytes;  }
    else if (index == 2 && compSize == 3) { dst = &g_pending_nrm; dst_bytes = &g_pending_nrm_bytes; }
    else if (index == 3 && compSize == 4) { dst = &g_pending_col; dst_bytes = &g_pending_col_bytes; }
    if (!dst) return;

    free(*dst);
    *dst = g_last_buf;
    *dst_bytes = g_last_buf_bytes;

    g_last_buf = NULL;    // владение передано — второй раз не освобождаем
    g_last_buf_bytes = 0;
}

// Конец описания меша: сохраняем его, как раньше делал UploadMesh.
void rlDisableVertexArray(void) { stub_commit_pending(); }

void rlEnableVertexAttribute(unsigned int index) { (void)index; }
void rlDisableVertexAttribute(unsigned int index) { (void)index; }
void rlSetVertexAttributeDefault(int locIndex, const void *value, int attribType, int count)
{ (void)locIndex; (void)value; (void)attribType; (void)count; }
static int g_non_indexed_draws = 0;

void StubResetDrawCounters(void) { g_non_indexed_draws = 0; }
int  StubNonIndexedDraws(void) { return g_non_indexed_draws; }

void rlDrawVertexArray(int offset, int count)
{
    bump("rlDrawVertexArray");
    g_non_indexed_draws++;
    (void)offset; (void)count;
}

void rlDrawVertexArrayElements(int offset, int count, const void *buffer)
{
    bump("rlDrawVertexArrayElements");
    (void)offset; (void)count; (void)buffer;
}
void rlEnableShader(unsigned int id) { (void)id; }
void rlDisableShader(void) { }
void rlSetUniform(int locIndex, const void *value, int uniformType, int count)
{ (void)locIndex; (void)value; (void)uniformType; (void)count; }
void rlSetUniformMatrix(int locIndex, Matrix mat) { (void)locIndex; (void)mat; }
Matrix rlGetMatrixTransform(void) { return MatrixIdentity(); }
Matrix rlGetMatrixModelview(void) { return MatrixIdentity(); }
Matrix rlGetMatrixProjection(void) { return MatrixIdentity(); }
void rlActiveTextureSlot(int slot) { (void)slot; }
void rlEnableTexture(unsigned int id) { (void)id; }
void rlDisableTexture(void) { }

// --- Шейдеры -----------------------------------------------------------------
// id != 0 и locs != NULL -> IsShaderValid() вернёт true
Shader LoadShaderFromMemory(const char *vsCode, const char *fsCode)
{
    bump("LoadShaderFromMemory");

    Shader s = { 0 };
    if (!vsCode || !fsCode) return s;

    // Проверяем минимальные признаки корректного GLSL: версия и main()
    if (!strstr(vsCode, "#version") || !strstr(vsCode, "main") ||
        !strstr(fsCode, "#version") || !strstr(fsCode, "main"))
    {
        return s;
    }

    s.id = 1;
    s.locs = (int *)calloc(64, sizeof(int));
    for (int i = 0; i < 64; i++) s.locs[i] = 0;
    return s;
}

bool IsShaderValid(Shader shader) { return shader.id > 0 && shader.locs != NULL; }

void UnloadShader(Shader shader)
{
    free(shader.locs);
}

int GetShaderLocation(Shader shader, const char *name)
{
    (void)shader;
    // "Нет такой переменной" -> -1, как в настоящем raylib
    if (name && !strcmp(name, "nonexistent")) return -1;
    return 1;
}

void SetShaderValue(Shader shader, int loc, const void *value, int type)
{
    bump("SetShaderValue");
    (void)shader; (void)loc; (void)value; (void)type;
}

int GetShaderLocationAttrib(Shader shader, const char *name) { (void)shader; (void)name; return 0; }

Material LoadMaterialDefault(void)
{
    // Как в настоящем raylib: locs у материала по умолчанию — ОДИН общий
    // массив на всех, поэтому его нельзя освобождать вместе с материалом.
    static int shared_locs[64];

    Material m = { 0 };
    m.maps = (MaterialMap *)calloc(8, sizeof(MaterialMap));
    m.shader.id = 1;
    m.shader.locs = shared_locs;

    for (int i = 0; i < 8; i++)
    {
        m.maps[i].color = WHITE;
        m.maps[i].value = 1.0f;
    }
    return m;
}

void UnloadMaterial(Material material)
{
    // Ведут себя как raylib: материал по умолчанию не освобождает шейдер
    free(material.maps);
}

void SetMaterialTexture(Material *material, int mapType, Texture2D texture)
{
    if (material && material->maps && mapType >= 0 && mapType < 8)
        material->maps[mapType].texture = texture;
}

// --- Текстуры и картинки -----------------------------------------------------
static unsigned int g_next_texture_id = 1;

Texture2D LoadTexture(const char *fileName)
{
    Texture2D t = { 0 };

    FILE *f = fopen(fileName, "rb");
    if (!f) return t;
    fclose(f);

    t.id = g_next_texture_id++;
    t.width = 64;
    t.height = 64;
    t.mipmaps = 1;
    t.format = 7;
    return t;
}

Texture2D LoadTextureFromImage(Image image)
{
    Texture2D t = { 0 };
    if (!image.data) return t;

    t.id = g_next_texture_id++;
    t.width = image.width;
    t.height = image.height;
    t.mipmaps = 1;
    t.format = image.format;
    return t;
}

void UnloadTexture(Texture2D texture) { (void)texture; }
bool IsTextureReady(Texture2D texture) { return texture.id > 0; }
void GenTextureMipmaps(Texture2D *texture) { if (texture) texture->mipmaps = 2; }
void SetTextureFilter(Texture2D texture, int filter) { (void)texture; (void)filter; }
void SetTextureWrap(Texture2D texture, int wrap) { (void)texture; (void)wrap; }

Image GenImageColor(int width, int height, Color color)
{
    Image img = { 0 };
    img.width = width;
    img.height = height;
    img.mipmaps = 1;
    img.format = 7;   // PIXELFORMAT_UNCOMPRESSED_R8G8B8A8

    size_t bytes = (size_t)width*(size_t)height*4;
    img.data = malloc(bytes);
    if (img.data)
    {
        unsigned char *p = (unsigned char *)img.data;
        for (size_t i = 0; i < bytes; i += 4)
        {
            p[i + 0] = color.r;
            p[i + 1] = color.g;
            p[i + 2] = color.b;
            p[i + 3] = color.a;
        }
    }
    return img;
}

void UnloadImage(Image image) { free(image.data); }
bool IsImageValid(Image image) { return image.data != NULL; }

void ImageDrawPixel(Image *dst, int x, int y, Color color)
{
    if (!dst || !dst->data || x < 0 || y < 0 || x >= dst->width || y >= dst->height) return;
    unsigned char *p = (unsigned char *)dst->data;
    size_t idx = ((size_t)y*dst->width + (size_t)x)*4;
    p[idx+0] = color.r; p[idx+1] = color.g; p[idx+2] = color.b; p[idx+3] = color.a;
}

void ImageDrawRectangle(Image *dst, int x, int y, int w, int h, Color color)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            ImageDrawPixel(dst, x + i, y + j, color);
}

void ImageFormat(Image *image, int newFormat) { if (image) image->format = newFormat; }

// --- Меши --------------------------------------------------------------------
Mesh GenMeshCube(float width, float height, float depth)
{
    Mesh m = { 0 };
    m.vertexCount = 8;
    m.triangleCount = 12;
    m.vertices = (float *)calloc(8*3, sizeof(float));
    m.normals = (float *)calloc(8*3, sizeof(float));
    m.texcoords = (float *)calloc(8*2, sizeof(float));
    m.indices = (unsigned short *)calloc(36, sizeof(unsigned short));

    for (int i = 0; i < 8; i++)
    {
        m.vertices[i*3+0] = ((i & 1) ? width : -width)*0.5f;
        m.vertices[i*3+1] = ((i & 2) ? height : -height)*0.5f;
        m.vertices[i*3+2] = ((i & 4) ? depth : -depth)*0.5f;
    }
    return m;
}

Mesh GenMeshPlane(float width, float length, int resX, int resZ)
{
    Mesh m = { 0 };
    m.vertexCount = 4;
    m.triangleCount = 2;
    m.vertices = (float *)calloc(12, sizeof(float));
    m.normals = (float *)calloc(12, sizeof(float));
    m.texcoords = (float *)calloc(8, sizeof(float));
    m.indices = (unsigned short *)calloc(6, sizeof(unsigned short));
    (void)resX; (void)resZ;
    m.vertices[0] = -width*0.5f; m.vertices[2] = -length*0.5f;
    m.vertices[3] =  width*0.5f; m.vertices[5] = -length*0.5f;
    m.vertices[6] =  width*0.5f; m.vertices[8] =  length*0.5f;
    m.vertices[9] = -width*0.5f; m.vertices[11] = length*0.5f;
    return m;
}

// --- Сохранение последнего меша для проверки намотки -------------------------
// Храним ВСЕ загруженные меши: иначе проверка смотрит только последний
// (а баг может быть в любом — например, только в стенах).
#define STUB_MAX_MESHES 16
typedef struct { float *verts; float *normals; unsigned short *indices; int vcount; int icount;
                 unsigned char *colors; int colors_bytes;
                 float *uvs; int uvs_bytes; } KeepMesh;
static KeepMesh g_keep[STUB_MAX_MESHES];
static int g_keep_count = 0;

// Сохранить собранный t_mesh.c меш (позиции + нормали + индексы).
static void stub_commit_pending(void)
{
    if (!g_pending_pos || !g_pending_idx || g_keep_count >= STUB_MAX_MESHES)
    {
        pending_clear();
        return;
    }

    int vcount = g_pending_pos_bytes/(int)(3*sizeof(float));
    KeepMesh *k = &g_keep[g_keep_count];
    k->vcount = vcount;
    k->icount = g_pending_idx_count;
    k->verts   = (float *)malloc((size_t)g_pending_pos_bytes);
    k->normals = (float *)calloc((size_t)vcount*3, sizeof(float));
    k->indices = (unsigned short *)malloc((size_t)g_pending_idx_count*sizeof(unsigned short));
    // Цвета/затенение: если их не сохранить, тест не отличит «тени посчитаны»
    // от «в шейдер ушёл NULL и всё освещено одинаково» — ровно эту ошибку
    // (sizeof от указателя) и надо ловить.
    k->uvs = NULL;
    k->uvs_bytes = 0;
    if (g_pending_uv && g_pending_uv_bytes > 0)
    {
        k->uvs = (float *)malloc((size_t)g_pending_uv_bytes);
        if (k->uvs) { memcpy(k->uvs, g_pending_uv, (size_t)g_pending_uv_bytes); k->uvs_bytes = g_pending_uv_bytes; }
    }

    k->colors = NULL;
    k->colors_bytes = 0;
    if (g_pending_col && g_pending_col_bytes > 0)
    {
        k->colors = (unsigned char *)malloc((size_t)g_pending_col_bytes);
        if (k->colors) { memcpy(k->colors, g_pending_col, (size_t)g_pending_col_bytes); k->colors_bytes = g_pending_col_bytes; }
    }

    if (k->verts && k->normals && k->indices)
    {
        memcpy(k->verts, g_pending_pos, (size_t)g_pending_pos_bytes);
        if (g_pending_nrm && g_pending_nrm_bytes >= vcount*3*(int)sizeof(float))
            memcpy(k->normals, g_pending_nrm, (size_t)vcount*3*sizeof(float));
        memcpy(k->indices, g_pending_idx, (size_t)g_pending_idx_count*sizeof(unsigned short));
        g_keep_count++;
    }
    pending_clear();
}

static void keep_free_all(void)
{
    for (int i = 0; i < g_keep_count; i++)
    {
        free(g_keep[i].verts);
        free(g_keep[i].normals);
        free(g_keep[i].indices);
        free(g_keep[i].colors);
        free(g_keep[i].uvs);

        g_keep[i].verts = NULL;
        g_keep[i].normals = NULL;
        g_keep[i].indices = NULL;
        g_keep[i].colors = NULL;
        g_keep[i].uvs = NULL;
        g_keep[i].colors_bytes = 0;
        g_keep[i].uvs_bytes = 0;
    }
    g_keep_count = 0;
}

void StubResetWinding(void)
{
    keep_free_all();
}

// Освободить буферы «текущего» меша, которые заглушка ещё не успела
// превратить в сохранённый меш. Нужно в конце прогона: иначе ASan считает
// их утечкой самой заглушки.
void StubReleasePending(void)
{
    pending_clear();
}

// Сколько вершин в меше пришли С ЦВЕТОМ (затенением). 0 — в шейдер ушёл
// не цветной буфер, то есть затенение не считалось.
int StubMeshColorVertices(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return -1;
    const KeepMesh *k = &g_keep[mesh_index];
    if (!k->colors) return 0;
    return k->colors_bytes/4;
}

// Разброс затенения (альфа) в меше: максимум минус минимум, 0..255.
// Ноль означает «все вершины одинаково освещены» — тени не работают.
int StubMeshShadeSpread(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return -1;
    const KeepMesh *k = &g_keep[mesh_index];
    if (!k->colors || k->colors_bytes < 4) return -1;

    int lo = 255, hi = 0;
    for (int v = 0; v < k->colors_bytes/4; v++)
    {
        int a = k->colors[v*4 + 3];
        if (a < lo) lo = a;
        if (a > hi) hi = a;
    }
    return hi - lo;
}

double StubTriangleMaxEdge(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return -1.0;
    const KeepMesh *k = &g_keep[mesh_index];
    if (!k->verts || !k->indices) return -1.0;

    double worst = 0.0;
    for (int i = 0; i + 2 < k->icount; i += 3)
    {
        int idx[3] = { k->indices[i], k->indices[i+1], k->indices[i+2] };
        for (int e = 0; e < 3; e++)
        {
            int a = idx[e], b = idx[(e+1)%3];
            double dx = k->verts[a*3]   - k->verts[b*3];
            double dy = k->verts[a*3+1] - k->verts[b*3+1];
            double dz = k->verts[a*3+2] - k->verts[b*3+2];
            double len = sqrt(dx*dx + dy*dy + dz*dz);
            if (len > worst) worst = len;
        }
    }
    return worst;
}

// UV сохранённого меша: по ним видно, во сколько раз повторяется текстура.
const float *StubMeshUVs(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return NULL;
    return g_keep[mesh_index].uvs;
}

const float *StubMeshVerts(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return NULL;
    return g_keep[mesh_index].verts;
}

const unsigned short *StubMeshIndices(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return NULL;
    return g_keep[mesh_index].indices;
}

int StubMeshVertCount(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return 0;
    return g_keep[mesh_index].vcount;
}

int StubMeshTriCount(int mesh_index)
{
    if (mesh_index < 0 || mesh_index >= g_keep_count) return 0;
    return g_keep[mesh_index].icount/3;
}

int StubLoadedMeshCount(void)
{
    int n = 0;
    for (int i = 0; i < g_keep_count; i++) if (g_keep[i].verts) n++;
    return n;
}

int StubCheckWinding(void)
{
    int bad = 0;

    for (int m = 0; m < g_keep_count; m++)
    {
        const KeepMesh *k = &g_keep[m];
        if (!k->verts || !k->normals || !k->indices) continue;

        for (int i = 0; i + 2 < k->icount; i += 3)
        {
            int i0 = k->indices[i], i1 = k->indices[i+1], i2 = k->indices[i+2];

            Vector3 a = { k->verts[i0*3], k->verts[i0*3+1], k->verts[i0*3+2] };
            Vector3 b = { k->verts[i1*3], k->verts[i1*3+1], k->verts[i1*3+2] };
            Vector3 c = { k->verts[i2*3], k->verts[i2*3+1], k->verts[i2*3+2] };

            Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
            Vector3 declared = { k->normals[i0*3], k->normals[i0*3+1], k->normals[i0*3+2] };

            if (Vector3DotProduct(n, declared) <= 0.0f) bad++;
        }
    }
    return bad;
}

void UploadMesh(Mesh *mesh, bool dynamic)
{
    bump("UploadMesh");
    (void)dynamic;
    if (!mesh) return;

    mesh->vaoId = g_next_texture_id++;

    // Сохраняем копию вершин/индексов: настоящий raylib их освобождает,
    // а тесту нужно проверить геометрию после сборки.
    if (!mesh->vertices || !mesh->indices || !mesh->normals) return;
    if (g_keep_count >= STUB_MAX_MESHES) return;

    KeepMesh *k = &g_keep[g_keep_count];
    k->vcount = mesh->vertexCount;
    k->icount = mesh->triangleCount*3;

    k->verts   = (float *)malloc(sizeof(float)*(size_t)k->vcount*3);
    k->normals = (float *)malloc(sizeof(float)*(size_t)k->vcount*3);
    k->indices = (unsigned short *)malloc(sizeof(unsigned short)*(size_t)k->icount);

    if (k->verts && k->normals && k->indices)
    {
        memcpy(k->verts,   mesh->vertices, sizeof(float)*(size_t)k->vcount*3);
        memcpy(k->normals, mesh->normals,  sizeof(float)*(size_t)k->vcount*3);
        memcpy(k->indices, mesh->indices,  sizeof(unsigned short)*(size_t)k->icount);
        g_keep_count++;
    }
}

void UnloadMesh(Mesh mesh)
{
    free(mesh.vertices);
    free(mesh.normals);
    free(mesh.texcoords);
    free(mesh.texcoords2);
    free(mesh.tangents);
    free(mesh.colors);
    free(mesh.indices);
}

Model LoadModel(const char *fileName)
{
    Model m = { 0 };
    FILE *f = fopen(fileName, "rb");
    if (!f) return m;
    fclose(f);

    // Заглушка не умеет разбирать glTF: возвращаем "пустую" модель,
    // чтобы движок ушёл на процедурную заглушку.
    m.meshCount = 0;
    return m;
}

// --- Скелетная анимация: в тестах «анимаций нет» ---------------------------
// Это честно: заглушка не разбирает glTF. Проверяем мы не картинку, а логику
// NPC (рост, поворот, посадка на пол), и она от анимаций не зависит.
ModelAnimation *LoadModelAnimations(const char *fileName, int *animCount)
{
    bump("LoadModelAnimations");
    (void)fileName;
    if (animCount) *animCount = 0;
    return NULL;
}

void UpdateModelAnimation(Model model, ModelAnimation anim, float frame)
{
    bump("UpdateModelAnimation");
    (void)model; (void)anim; (void)frame;
}

void UnloadModelAnimations(ModelAnimation *animations, int animCount)
{
    (void)animations; (void)animCount;
}

Model LoadModelFromMesh(Mesh mesh)
{
    Model m = { 0 };
    m.meshCount = 1;
    m.materialCount = 1;
    m.meshes = (Mesh *)calloc(1, sizeof(Mesh));
    m.materials = (Material *)calloc(1, sizeof(Material));
    m.meshMaterial = (int *)calloc(1, sizeof(int));
    m.meshes[0] = mesh;
    m.materials[0] = LoadMaterialDefault();
    m.transform = MatrixIdentity();
    return m;
}

void UnloadModel(Model model)
{
    free(model.meshes);
    for (int i = 0; i < model.materialCount; i++) UnloadMaterial(model.materials[i]);
    free(model.materials);
    free(model.meshMaterial);
}

BoundingBox GetModelBoundingBox(Model model)
{
    BoundingBox b = { { -0.5f, 0.0f, -0.5f }, { 0.5f, 1.2f, 0.5f } };
    (void)model;
    return b;
}

// --- Шрифты ------------------------------------------------------------------
Font LoadFontEx(const char *fileName, int fontSize, int *codepoints, int codepointCount)
{
    Font f = { 0 };
    (void)codepoints; (void)codepointCount;

    FILE *file = fopen(fileName, "rb");
    if (!file) return f;
    fclose(file);

    f.baseSize = fontSize;
    f.glyphCount = 0;
    f.texture.id = g_next_texture_id++;
    f.texture.width = 256;
    f.texture.height = 256;
    return f;
}

Font GetFontDefault(void)
{
    static Font def = { 0 };
    if (def.texture.id == 0) { def.texture.id = 9999; def.baseSize = 10; }
    return def;
}

void UnloadFont(Font font) { (void)font; }
void SetTextLineSpacing(int spacing) { (void)spacing; }

// --- Ввод --------------------------------------------------------------------
bool IsKeyDown(int key) { (void)key; return false; }
bool IsKeyPressed(int key) { (void)key; return false; }
bool IsKeyReleased(int key) { (void)key; return false; }
// Управляемая мышь для тестов: позиция и кнопки. По умолчанию — как раньше,
// «мышь в центре, ничего не нажато», поэтому старые тесты не меняются.
static Vector2 g_mouse_pos = { 640.0f, 360.0f };
static bool    g_mouse_down[3] = { false, false, false };
static bool    g_mouse_pressed[3] = { false, false, false };
static bool    g_mouse_released[3] = { false, false, false };

void stub_mouse_set(float x, float y) { g_mouse_pos = (Vector2){ x, y }; }
void stub_mouse_button(int button, bool down)
{
    if (button < 0 || button > 2) return;

    if (down && !g_mouse_down[button]) g_mouse_pressed[button] = true;
    if (!down && g_mouse_down[button]) g_mouse_released[button] = true;

    g_mouse_down[button] = down;
}

// Вызывается тестовым каркасом в конце кадра: снимает «нажали/отпустили».
void stub_mouse_end_frame(void)
{
    for (int i = 0; i < 3; i++) { g_mouse_pressed[i] = false; g_mouse_released[i] = false; }
}

bool IsMouseButtonDown(int button)
{
    if (button < 0 || button > 2) return false;
    return g_mouse_down[button];
}

bool IsMouseButtonPressed(int button)
{
    if (button < 0 || button > 2) return false;
    return g_mouse_pressed[button];
}

void DrawCircle(int centerX, int centerY, float radius, Color color)
{
    (void)centerX; (void)centerY; (void)radius; (void)color;
}

void DrawCircleLines(int centerX, int centerY, float radius, Color color)
{
    (void)centerX; (void)centerY; (void)radius; (void)color;
}

void DrawTriangle(Vector2 v1, Vector2 v2, Vector2 v3, Color color)
{
    (void)v1; (void)v2; (void)v3; (void)color;
}

void DrawRectangleRec(Rectangle rec, Color color)
{
    DrawRectangle((int)rec.x, (int)rec.y, (int)rec.width, (int)rec.height, color);
}

void DrawRectangleLinesEx(Rectangle rec, float thick, Color color)
{
    (void)thick;
    DrawRectangleLines((int)rec.x, (int)rec.y, (int)rec.width, (int)rec.height, color);
}

// --- звук ---------------------------------------------------------------------
//  Заглушка изображает рабочее аудио: устройство открыто, любой Sound валиден,
//  воспроизведение «происходит» мгновенно. Так логика звука проверяется без
//  настоящей звуковой карты (в песочнице её нет).
void InitAudioDevice(void) { }
void CloseAudioDevice(void) { }
void SetMasterVolume(float volume) { (void)volume; }
bool IsAudioDeviceReady(void) { return true; }

void UpdateTexture(Texture2D texture, const void *pixels) { (void)texture; (void)pixels; }

// Заглушка: «читаем» PNG так же, как настоящий raylib — 4 байта на пиксель.
// Размер берём из заголовка PNG, чтобы тест видел правдоподобную картинку.
Image LoadImage(const char *fileName)
{
    Image img = { 0 };
    FILE *f = fopen(fileName, "rb");
    if (!f) return img;

    unsigned char head[33] = { 0 };
    size_t got = fread(head, 1, sizeof(head), f);
    fclose(f);

    if (got < 24) return img;

    int w = (head[16] << 24) | (head[17] << 16) | (head[18] << 8) | head[19];
    int h = (head[20] << 24) | (head[21] << 16) | (head[22] << 8) | head[23];

    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return img;

    img.width = w;
    img.height = h;
    img.format = 7;          // RGBA8
    img.mipmaps = 1;
    img.data = calloc((size_t)w*(size_t)h*4, 1);

    // Края непрозрачные, середина прозрачная — чтобы тест видел реальную
    // альфу, а не просто нули.
    if (img.data)
    {
        unsigned char *px = (unsigned char *)img.data;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                size_t o = ((size_t)y*w + x)*4;
                px[o+0] = 90; px[o+1] = 140; px[o+2] = 60;
                px[o+3] = (x == 0 || y == 0) ? 255 : 0;
            }
    }

    return img;
}

Sound LoadSoundFromWave(Wave wave)
{
    Sound s = { 0 };
    s.frameCount = wave.frameCount;
    s.sampleRate = wave.sampleRate;
    s.sampleSize = wave.sampleSize;
    s.channels = wave.channels;
    s.stream = (void *)0x1;      // «есть данные»
    return s;
}

Sound LoadSound(const char *fileName) { (void)fileName; Sound s = { 0 }; s.stream = (void *)0x1; s.frameCount = 1; return s; }

bool IsSoundValid(Sound sound) { return sound.stream != NULL; }
void PlaySound(Sound sound) { (void)sound; }
void StopSound(Sound sound) { (void)sound; }
void SetSoundVolume(Sound sound, float volume) { (void)sound; (void)volume; }
void SetSoundPitch(Sound sound, float pitch) { (void)sound; (void)pitch; }
void UnloadSound(Sound sound) { (void)sound; }
bool IsSoundPlaying(Sound sound) { (void)sound; return false; }

bool CheckCollisionPointRec(Vector2 point, Rectangle rec)
{
    return point.x >= rec.x && point.y >= rec.y
        && point.x < rec.x + rec.width && point.y < rec.y + rec.height;
}
bool IsMouseButtonReleased(int button)
{
    if (button < 0 || button > 2) return false;
    return g_mouse_released[button];
}

// Настоящая перспективная проекция: та же математика, что в raylib,
// только без GL. Нужна тестам прицела — раньше здесь был грубый
// коэффициент 400, и «попадание в экран» считалось неверно.
Vector2 GetWorldToScreen(Vector3 position, Camera3D camera)
{
    Vector3 fwd = { camera.target.x - camera.position.x,
                    camera.target.y - camera.position.y,
                    camera.target.z - camera.position.z };

    float flen = sqrtf(fwd.x*fwd.x + fwd.y*fwd.y + fwd.z*fwd.z);
    if (flen < 1e-5f) return (Vector2){ -99999.0f, -99999.0f };
    fwd.x /= flen; fwd.y /= flen; fwd.z /= flen;

    // right = normalize(cross(fwd, up))
    Vector3 up = camera.up;
    Vector3 right = { fwd.y*up.z - fwd.z*up.y,
                      fwd.z*up.x - fwd.x*up.z,
                      fwd.x*up.y - fwd.y*up.x };

    float rlen = sqrtf(right.x*right.x + right.y*right.y + right.z*right.z);
    if (rlen < 1e-5f) return (Vector2){ -99999.0f, -99999.0f };
    right.x /= rlen; right.y /= rlen; right.z /= rlen;

    // up2 = cross(right, fwd)
    Vector3 up2 = { right.y*fwd.z - right.z*fwd.y,
                    right.z*fwd.x - right.x*fwd.z,
                    right.x*fwd.y - right.y*fwd.x };

    Vector3 d = { position.x - camera.position.x,
                  position.y - camera.position.y,
                  position.z - camera.position.z };

    float depth = d.x*fwd.x + d.y*fwd.y + d.z*fwd.z;
    if (depth <= 0.05f) return (Vector2){ -99999.0f, -99999.0f };

    float side = d.x*right.x + d.y*right.y + d.z*right.z;
    float vert = d.x*up2.x + d.y*up2.y + d.z*up2.z;

    float sh = (float)GetScreenHeight();
    float fovy = (camera.fovy > 1.0f) ? camera.fovy : 60.0f;
    float focal = (sh*0.5f) / tanf(fovy*0.5f*3.14159265f/180.0f);

    float sx = (float)GetScreenWidth()*0.5f + (side/depth)*focal;
    float sy = sh*0.5f - (vert/depth)*focal;

    return (Vector2){ sx, sy };
}

Vector2 GetMousePosition(void) { return g_mouse_pos; }
Vector2 GetMouseDelta(void) { return (Vector2){ 0.0f, 0.0f }; }
void SetMousePosition(int x, int y) { (void)x; (void)y; }
void DisableCursor(void) { bump("DisableCursor"); }
void EnableCursor(void) { bump("EnableCursor"); }
bool IsCursorHidden(void) { return true; }
float GetMouseWheelMove(void) { return 0.0f; }

// --- Файлы и утилиты ---------------------------------------------------------
bool FileExists(const char *fileName)
{
    if (!fileName) return false;
    FILE *f = fopen(fileName, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

bool DirectoryExists(const char *dirPath) { (void)dirPath; return true; }
int  MakeDirectory(const char *dirPath) { (void)dirPath; return 0; }

// Листинг каталога — НАСТОЯЩИЙ, через dirent. Это важно: так тест пака
// звуков проверяет реальную папку assets/audio/hl2like, а не выдумку.
// ВАЖНО: каждый вызов отдаёт СВОЙ список. Раньше здесь был общий буфер,
// и при вложенном обходе (папки внутри папки) внутренний вызов обнулял
// список внешнего — на этом и падало.
FilePathList LoadDirectoryFiles(const char *dirPath)
{
    FilePathList list = { 0 };

    DIR *d = opendir(dirPath);
    if (!d) return list;

    struct dirent *entry;
    unsigned int count = 0, cap = 16;
    char **paths = malloc(cap * sizeof(char *));
    if (!paths) { closedir(d); return list; }

    while ((entry = readdir(d)) != NULL)
    {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

        if (count + 1 >= cap)
        {
            cap *= 2;
            char **tmp = realloc(paths, cap * sizeof(char *));
            if (!tmp) break;
            paths = tmp;
        }

        size_t len = strlen(dirPath) + strlen(entry->d_name) + 2;
        char *full = malloc(len);
        if (!full) break;
        snprintf(full, len, "%s/%s", dirPath, entry->d_name);

        paths[count++] = full;
    }

    closedir(d);

    list.count = count;
    list.paths = paths;
    return list;
}

void UnloadDirectoryFiles(FilePathList files)
{
    if (!files.paths) return;
    for (unsigned int i = 0; i < files.count; i++) free(files.paths[i]);
    free(files.paths);
}

int GetDirectoryFileCount(const char *dirPath)
{
    FilePathList l = LoadDirectoryFiles(dirPath);
    int n = (int)l.count;
    UnloadDirectoryFiles(l);
    return n;
}
int TextCopy(char *dst, const char *src) { strcpy(dst, src); return (int)strlen(dst); }
int TextToInteger(const char *text) { return atoi(text); }
float TextToFloat(const char *text) { return (float)atof(text); }

const char *TextFormat(const char *fmt, ...)
{
    static char buffers[4][1024];
    static int idx = 0;
    char *buf = buffers[idx];
    idx = (idx + 1) % 4;

    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buffers[0]), fmt, args);
    va_end(args);
    return buf;
}

Color Fade(Color color, float alpha)
{
    Color c = color;
    c.a = (unsigned char)((float)color.a*alpha);
    return c;
}

void SetTraceLogLevel(int level) { (void)level; }
void TraceLog(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void TakeScreenshot(const char *fileName) { (void)fileName; }
int GetRandomValue(int min, int max)
{
    if (max <= min) return min;
    return min + (rand() % (max - min + 1));
}
void SetRandomSeed(unsigned int seed) { srand(seed); }
const char *GetWorkingDirectory(void) { return "."; }

// --- Render-texture -----------------------------------------------------------
// Заглушка: объект существует, id выдан, но ничего не рисуется. Этого
// достаточно: логика (когда снимать, куда рисовать пятно) проверяется
// числами, а не пикселями.
RenderTexture2D LoadRenderTexture(int width, int height)
{
    RenderTexture2D rt = { 0 };
    rt.id = g_next_texture_id++;
    rt.texture.id = g_next_texture_id++;
    rt.texture.width = width;
    rt.texture.height = height;
    rt.texture.mipmaps = 1;
    rt.texture.format = 7;
    return rt;
}

void UnloadRenderTexture(RenderTexture2D target) { (void)target; }
void BeginTextureMode(RenderTexture2D target) { (void)target; }
void EndTextureMode(void) { }

// --- Наблюдение за rlUpdateVertexBuffer --------------------------------------
// Сколько раз в буферы вообще что-то заливали.
int StubVertexUpdateCount(void)
{
    return g_last_update_count;
}

// Размер последней заливки в байтах (0 — заливок не было).
int StubLastUpdateBytes(void)
{
    return g_last_update_bytes;
}

// Разброс альфы (затенения) в последней заливке: 0 — цвет ровный,
// то есть тени НЕ считались. -1 — заливки не было.
int StubLastUpdateShadeSpread(void)
{
    if (!g_last_update || g_last_update_bytes < 4) return -1;

    int lo = 255, hi = 0;
    for (int v = 0; v < g_last_update_bytes/4; v++)
    {
        int a = ((unsigned char *)g_last_update)[v*4 + 3];
        if (a < lo) lo = a;
        if (a > hi) hi = a;
    }
    return hi - lo;
}

// Максимальная альфа (затенение) в последней заливке: 255 — полностью
// освещено, 0 — черно. -1 — заливки не было.
int StubLastUpdateShadeMax(void)
{
    if (!g_last_update || g_last_update_bytes < 4) return -1;

    int hi = 0;
    for (int v = 0; v < g_last_update_bytes/4; v++)
    {
        int a = ((unsigned char *)g_last_update)[v*4 + 3];
        if (a > hi) hi = a;
    }
    return hi;
}

void StubResetVertexUpdates(void)
{
    free(g_last_update);
    g_last_update = NULL;
    g_last_update_bytes = 0;
    g_last_update_count = 0;
}
