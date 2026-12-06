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
#include <stdarg.h>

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
void DrawText(const char *text, int x, int y, int size, Color color)
{
    bump("DrawText");
    (void)text; (void)x; (void)y; (void)size; (void)color;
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
void DrawLine3D(Vector3 a, Vector3 b, Color c) { (void)a;(void)b;(void)c; }
void rlDisableBackfaceCulling(void) { bump("rlDisableBackfaceCulling"); }
void rlEnableBackfaceCulling(void) { bump("rlEnableBackfaceCulling"); }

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
typedef struct { float *verts; float *normals; unsigned short *indices; int vcount; int icount; } KeepMesh;
static KeepMesh g_keep[STUB_MAX_MESHES];
static int g_keep_count = 0;

static void keep_free_all(void)
{
    for (int i = 0; i < g_keep_count; i++)
    {
        free(g_keep[i].verts);
        free(g_keep[i].normals);
        free(g_keep[i].indices);
        g_keep[i].verts = NULL;
        g_keep[i].normals = NULL;
        g_keep[i].indices = NULL;
    }
    g_keep_count = 0;
}

void StubResetWinding(void)
{
    keep_free_all();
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
bool IsMouseButtonDown(int button) { (void)button; return false; }
Vector2 GetMousePosition(void) { return (Vector2){ 640.0f, 360.0f }; }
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
