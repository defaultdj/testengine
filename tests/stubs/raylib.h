// =============================================================================
//  tests/stubs/raylib.h — заглушка raylib для прогона БЕЗ GPU
// =============================================================================
//  Зачем: в песочнице нет ни X11, ни OpenGL, поэтому настоящее окно не поднять.
//  Но проверить логику движка (инициализация, кадры, сохранения, консоль)
//  всё равно надо. Эта заглушка повторяет API raylib 6.2, который мы
//  используем, и «играет роль» GPU: текстуры получают id, шейдер считается
//  собравшимся, картинки выделяют настоящую память.
//
//  Математика (raymath.h) при этом НАСТОЯЩАЯ — из third_party.
// =============================================================================
#ifndef STUB_RAYLIB_H
#define STUB_RAYLIB_H

// Признак «мы собраны с заглушкой, OpenGL тут нет». Нужен коду, который
// обычно лезет в GL напрямую (например, рисует скелетную анимацию вручную):
// в заглушке таких полей у Mesh просто не существует.
#define TENGINE_STUB_GL 1

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
// Настоящий raymath. Важно задать RAYMATH_STATIC_INLINE ДО включения:
// иначе функции объявятся как external, и заглушка не слинкуется.
#define RAYMATH_STATIC_INLINE
#include "raymath.h"    // настоящий raymath: Vector2/3/4, Matrix

typedef struct Color { unsigned char r, g, b, a; } Color;
typedef struct Rectangle { float x, y, width, height; } Rectangle;
typedef struct BoundingBox { Vector3 min, max; } BoundingBox;
typedef struct Ray { Vector3 position, direction; } Ray;

typedef struct FilePathList {
    unsigned int count;
    char **paths;
} FilePathList;

typedef struct Wave {
    unsigned int frameCount;
    unsigned int sampleRate;
    unsigned int sampleSize;
    unsigned int channels;
    void *data;
} Wave;

typedef struct Sound {
    unsigned int frameCount;
    unsigned int sampleRate;
    unsigned int sampleSize;
    unsigned int channels;
    void *stream;       // в заглушке не используется
} Sound;

typedef struct Texture2D {
    unsigned int id;
    int width, height, mipmaps, format;
} Texture2D;

typedef struct Image {
    void *data;
    int width, height, mipmaps, format;
} Image;

typedef struct RenderTexture2D {
    unsigned int id;
    Texture2D texture, depth;
} RenderTexture2D;

// Render-texture: в заглушке достаточно того, что объект «есть» и что
// Begin/End не падают. Пиксели не рисуются — GL тут нет.
RenderTexture2D LoadRenderTexture(int width, int height);
void UnloadRenderTexture(RenderTexture2D target);
void BeginTextureMode(RenderTexture2D target);
void EndTextureMode(void);

typedef struct Shader { unsigned int id; int *locs; } Shader;

typedef struct MaterialMap {
    Texture2D texture;
    Color color;
    float value;
} MaterialMap;

typedef struct Material {
    Shader shader;
    MaterialMap *maps;
    float params[4];
} Material;

typedef struct Mesh {
    int vertexCount, triangleCount;
    float *vertices, *texcoords, *texcoords2, *normals, *tangents;
    unsigned char *colors;
    unsigned short *indices;
    int boneCount;
    unsigned char *boneIndices;
    float *boneWeights;
    float *animVertices, *animNormals;
    unsigned int vaoId;
    unsigned int *vboId;
} Mesh;

// Скелет: те же поля, что в настоящем raylib. Нужны, чтобы контент
// (поиск кости головы в t_cctv.c) собирался под заглушкой.
typedef struct Transform {
    Vector3 translation;
    Quaternion rotation;
    Vector3 scale;
} Transform;

typedef Transform *ModelAnimPose;

typedef struct BoneInfo {
    char name[32];
    int parent;
} BoneInfo;

typedef struct ModelSkeleton {
    unsigned int boneCount;
    BoneInfo *bones;
    ModelAnimPose bindPose;
} ModelSkeleton;

typedef struct Model {
    Matrix transform;
    int meshCount, materialCount;
    Mesh *meshes;
    Material *materials;
    int *meshMaterial;
    ModelSkeleton skeleton;
    ModelAnimPose currentPose;
    Matrix *boneMatrices;
} Model;

typedef struct Camera3D {
    Vector3 position, target, up;
    float fovy;
    int projection;
} Camera3D;

typedef struct Font {
    int baseSize, glyphCount, glyphPadding;
    Texture2D texture;
    Rectangle *recs;
    void *glyphs;
} Font;

typedef enum { CAMERA_PERSPECTIVE = 0, CAMERA_ORTHOGRAPHIC } CameraProjection;

// --- Константы (значения как в raylib 6.2) ---
#define MATERIAL_MAP_ALBEDO 0
#define MATERIAL_MAP_DIFFUSE MATERIAL_MAP_ALBEDO
#define MATERIAL_MAP_SPECULAR 1
#define MATERIAL_MAP_NORMAL 2
#define MATERIAL_MAP_EMISSION 5

#define TEXTURE_FILTER_POINT 0
#define TEXTURE_FILTER_BILINEAR 1
#define TEXTURE_FILTER_TRILINEAR 2
#define TEXTURE_WRAP_REPEAT 0
#define TEXTURE_WRAP_CLAMP 1

#define FLAG_MSAA_4X_HINT 0x20
#define FLAG_VSYNC_HINT 0x40
#define FLAG_WINDOW_RESIZABLE 0x4

#define BLEND_ALPHA 0
#define BLEND_ADDITIVE 1

#define KEY_NULL 0
#define KEY_ESCAPE 256
#define KEY_ENTER 257
#define KEY_TAB 258
#define KEY_BACKSPACE 259
#define KEY_DELETE 261
#define KEY_F1 290
#define KEY_F2 291
#define KEY_F3 292
#define KEY_F4 293
#define KEY_F5 294
#define KEY_F6 295
#define KEY_F7 296
#define KEY_F9 298
#define KEY_F10 299
#define KEY_F11 300
#define KEY_F12 301
#define KEY_MINUS 45
#define KEY_EQUAL 61
#define KEY_KP_SUBTRACT 333
#define KEY_KP_ADD 334
#define KEY_SPACE 32
#define KEY_ZERO 48
#define KEY_ONE 49
#define KEY_TWO 50
#define KEY_THREE 51
#define KEY_FOUR 52
#define KEY_FIVE 53
#define KEY_SIX 54
#define KEY_SEVEN 55
#define KEY_EIGHT 56
#define KEY_NINE 57
#define KEY_E 69
#define KEY_I 73
#define KEY_C 67
#define KEY_Q 81
#define KEY_R 82
#define KEY_F 70
#define KEY_COMMA 44
#define KEY_PERIOD 46

#define MOUSE_BUTTON_LEFT   0
#define MOUSE_BUTTON_RIGHT  1
#define MOUSE_BUTTON_MIDDLE 2
#define KEY_W 87
#define KEY_A 65
#define KEY_S 83
#define KEY_D 68
#define KEY_LEFT_SHIFT 340
#define KEY_LEFT_CONTROL 341
#define KEY_UP 265
#define KEY_DOWN 264
#define KEY_LEFT 263
#define KEY_RIGHT 262

#define SHADER_UNIFORM_FLOAT 0
#define SHADER_UNIFORM_VEC2 1
#define SHADER_UNIFORM_VEC3 2
#define SHADER_UNIFORM_VEC4 3
#define SHADER_UNIFORM_INT 4

#define LOG_INFO 3
#define LOG_WARNING 4
#define LOG_ERROR 5

// --- Палитра ---
extern const Color WHITE;
extern const Color BLACK;
extern const Color BLANK;
extern const Color RED;
extern const Color GOLD;

// --- Окно ---
void InitWindow(int w, int h, const char *title);
void CloseWindow(void);
bool WindowShouldClose(void);
void SetConfigFlags(unsigned int flags);
void SetTargetFPS(int fps);
float GetFrameTime(void);
int GetFPS(void);
int GetScreenWidth(void);
int GetScreenHeight(void);
int GetMonitorRefreshRate(int monitor);
void SetWindowMinSize(int w, int h);
void SetWindowTitle(const char *title);
void SetExitKey(int key);
void ToggleFullscreen(void);
bool IsWindowResized(void);

// --- Рисование ---
void BeginDrawing(void);
void EndDrawing(void);
void ClearBackground(Color color);
void BeginMode3D(Camera3D camera);
void EndMode3D(void);
void BeginBlendMode(int mode);
void EndBlendMode(void);
void DrawMesh(Mesh mesh, Material material, Matrix transform);
void DrawModel(Model model, Vector3 position, float scale, Color tint);
void DrawBillboardRec(Camera3D camera, Texture2D texture, Rectangle source,
                      Vector3 position, Vector2 size, Color tint);
void DrawGrid(int slices, float spacing);
void DrawText(const char *text, int x, int y, int size, Color color);
void DrawTextPro(Font font, const char *text, Vector2 position, Vector2 origin,
                 float rotation, float fontSize, float spacing, Color tint);
void DrawTextEx(Font font, const char *text, Vector2 position, float fontSize,
                float spacing, Color tint);
Vector2 MeasureTextEx(Font font, const char *text, float fontSize, float spacing);
void DrawRectangle(int x, int y, int w, int h, Color color);
void DrawRectangleLines(int x, int y, int w, int h, Color color);
void DrawRectangleRec(Rectangle rec, Color color);
void DrawCircle(int centerX, int centerY, float radius, Color color);
void DrawCircleLines(int centerX, int centerY, float radius, Color color);
void DrawTriangle(Vector2 v1, Vector2 v2, Vector2 v3, Color color);
void DrawRectangleLinesEx(Rectangle rec, float thick, Color color);
void DrawLine3D(Vector3 a, Vector3 b, Color c);
void DrawTriangle3D(Vector3 a, Vector3 b, Vector3 c, Color col);
void DrawCube(Vector3 position, float width, float height, float depth, Color color);
void DrawCubeWires(Vector3 position, float width, float height, float depth, Color color);
void DrawLineEx(Vector2 startPos, Vector2 endPos, float thick, Color color);
void DrawTexturePro(Texture2D texture, Rectangle source, Rectangle dest,
                    Vector2 origin, float rotation, Color tint);
void DrawRing(Vector2 center, float innerRadius, float outerRadius,
              float startAngle, float endAngle, int segments, Color color);

// rlgl: отсечение задних граней (используется в t_world.c)
void rlDisableBackfaceCulling(void);
void rlEnableBackfaceCulling(void);

// rlgl: матрицы (используются в t_interact.c для крышки сундука)
void rlPushMatrix(void);
void rlPopMatrix(void);
void rlTranslatef(float x, float y, float z);
void rlRotatef(float angle, float x, float y, float z);
void rlSetTexture(unsigned int id);
void rlBegin(int mode);
void rlEnd(void);
void rlVertex3f(float x, float y, float z);
void rlTexCoord2f(float x, float y);
void rlColor4ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a);
void rlNormal3f(float x, float y, float z);
// RL_QUADS здесь НЕ объявляем. Настоящий rlgl.h подключается в тех же
// единицах трансляции (t_cctv.c, t_herb.c и др.) и определяет его сам,
// а порядок включения разный: где первым шёл rlgl.h, где заглушка — и
// любая наша копия давала 14 предупреждений «RL_QUADS redefined» за сборку.
// Ни одна строка движка эту константу через заглушку не использует,
// поэтому определение просто убрано.

// rlgl: загрузка мешей (используется в t_mesh.c).
// ЗАЧЕМ СВОЙ СПИСОК: подключать настоящую rlgl.h в заглушку нельзя — она
// тянет GL/gl.h (нет в песочнице) и объявляет bool иначе, из-за чего
// разваливается весь заголовок. Поэтому прототипы переписаны вручную,
// строка в строку по rlgl.h 6.2.
// Настоящие enum-ы и константы берём из raylib.h (см. ниже).
// Значения локаций/типов шейдера — порядок как в raylib.h 6.2 (важно: значения
// совпадают, иначе тесты будут смотреть не в те слоты).
typedef enum {
    SHADER_LOC_VERTEX_POSITION = 0,
    SHADER_LOC_VERTEX_TEXCOORD01,
    SHADER_LOC_VERTEX_TEXCOORD02,
    SHADER_LOC_VERTEX_NORMAL,
    SHADER_LOC_VERTEX_TANGENT,
    SHADER_LOC_VERTEX_COLOR,
    SHADER_LOC_MATRIX_MVP,
    SHADER_LOC_MATRIX_VIEW,
    SHADER_LOC_MATRIX_PROJECTION,
    SHADER_LOC_MATRIX_MODEL,
    SHADER_LOC_MATRIX_NORMAL,
    SHADER_LOC_VECTOR_VIEW,
    SHADER_LOC_COLOR_DIFFUSE,
    SHADER_LOC_COLOR_SPECULAR,
    SHADER_LOC_COLOR_AMBIENT,
    SHADER_LOC_MAP_ALBEDO,
    SHADER_LOC_MAP_METALNESS,
    SHADER_LOC_MAP_NORMAL,
    SHADER_LOC_MAP_ROUGHNESS,
    SHADER_LOC_MAP_OCCLUSION,
    SHADER_LOC_MAP_EMISSION,
    SHADER_LOC_MAP_HEIGHT,
    SHADER_LOC_MAP_CUBEMAP,
    SHADER_LOC_MAP_IRRADIANCE,
    SHADER_LOC_MAP_PREFILTER,
    SHADER_LOC_MAP_BRDF,
    SHADER_LOC_MAP_DIFFUSE = SHADER_LOC_MAP_ALBEDO,
    SHADER_LOC_MAP_SPECULAR = SHADER_LOC_MAP_METALNESS,
    SHADER_LOC_COLOR_ALBEDO = SHADER_LOC_COLOR_DIFFUSE,
    SHADER_LOC_MAP_COLOR = SHADER_LOC_MAP_ALBEDO,
    SHADER_LOC_MAP_IRRADIANCE_HDR = SHADER_LOC_MAP_IRRADIANCE
} ShaderLocationIndex;

#define RL_UNSIGNED_BYTE 0x1401

typedef enum ShaderAttributeDataType {
    SHADER_ATTRIB_FLOAT = 0,
    SHADER_ATTRIB_VEC2,
    SHADER_ATTRIB_VEC3,
    SHADER_ATTRIB_VEC4
} ShaderAttributeDataType;

unsigned int rlLoadVertexArray(void);
bool         rlEnableVertexArray(unsigned int vaoId);
void         rlDisableVertexArray(void);
void         rlUnloadVertexArray(unsigned int vaoId);
unsigned int rlLoadVertexBuffer(const void *buffer, int size, bool dynamic);
unsigned int rlLoadVertexBufferElement(const void *buffer, int size, bool dynamic);
void         rlEnableVertexBufferElement(unsigned int id);
void         rlDisableVertexBufferElement(void);
void         rlUpdateVertexBuffer(unsigned int bufferId, const void *data, int dataSize, int offset);
void         rlUnloadVertexBuffer(unsigned int vboId);
void         rlSetVertexAttribute(unsigned int index, int compSize, int type, bool normalized, int stride, int offset);
void         rlEnableVertexAttribute(unsigned int index);
void         rlDisableVertexAttribute(unsigned int index);
void         rlSetVertexAttributeDefault(int locIndex, const void *value, int attribType, int count);
void         rlDrawVertexArray(int offset, int count);
void         rlDrawVertexArrayElements(int offset, int count, const void *buffer);
void         rlEnableShader(unsigned int id);
void         rlDisableShader(void);
void         rlSetUniform(int locIndex, const void *value, int uniformType, int count);
void         rlSetUniformMatrix(int locIndex, Matrix mat);
Matrix       rlGetMatrixTransform(void);
Matrix       rlGetMatrixModelview(void);
Matrix       rlGetMatrixProjection(void);
void         rlActiveTextureSlot(int slot);
void         rlEnableTexture(unsigned int id);
void         rlDisableTexture(void);

// --- Шейдеры и материалы ---
Shader LoadShaderFromMemory(const char *vsCode, const char *fsCode);
bool IsShaderValid(Shader shader);
void UnloadShader(Shader shader);
int GetShaderLocation(Shader shader, const char *name);
void SetShaderValue(Shader shader, int loc, const void *value, int type);
int GetShaderLocationAttrib(Shader shader, const char *name);
Material LoadMaterialDefault(void);
void UnloadMaterial(Material material);
void SetMaterialTexture(Material *material, int mapType, Texture2D texture);

// --- Текстуры и картинки ---
Texture2D LoadTexture(const char *fileName);
Texture2D LoadTextureFromImage(Image image);
void UpdateTexture(Texture2D texture, const void *pixels);
Image LoadImage(const char *fileName);
#define PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 7
void UnloadTexture(Texture2D texture);
bool IsTextureReady(Texture2D texture);
void GenTextureMipmaps(Texture2D *texture);
void SetTextureFilter(Texture2D texture, int filter);
void SetTextureWrap(Texture2D texture, int wrap);
Image GenImageColor(int width, int height, Color color);
void UnloadImage(Image image);
bool IsImageValid(Image image);
void ImageDrawPixel(Image *dst, int x, int y, Color color);
void ImageDrawRectangle(Image *dst, int x, int y, int w, int h, Color color);
void ImageFormat(Image *image, int newFormat);

// --- Меши и модели ---
Mesh GenMeshCube(float width, float height, float depth);
Mesh GenMeshPlane(float width, float length, int resX, int resZ);
void UploadMesh(Mesh *mesh, bool dynamic);
void UnloadMesh(Mesh mesh);
Model LoadModel(const char *fileName);
Model LoadModelFromMesh(Mesh mesh);
void UnloadModel(Model model);
BoundingBox GetModelBoundingBox(Model model);

// --- Скелетная анимация моделей (glTF) ---
// Нужны для NPC: у моделей из CC0-набора есть анимация «idle», и человек
// должен дышать, а не стоять статуей. У настоящего raylib эти функции
// объявлены в raylib.h; в заглушке они просто возвращают «нечего играть»,
// и NPC рисуется статично — на то и заглушка.
typedef struct ModelAnimation {
    char name[32];          // как в настоящем raylib
    unsigned int boneCount;
    int keyframeCount;      // как в настоящем raylib: не frameCount
    ModelAnimPose *keyframePoses;   // кадр -> поза каждой кости
} ModelAnimation;

ModelAnimation *LoadModelAnimations(const char *fileName, int *animCount);
void UpdateModelAnimation(Model model, ModelAnimation anim, float frame);
void UnloadModelAnimations(ModelAnimation *animations, int animCount);

// --- Шрифты ---
Font LoadFontEx(const char *fileName, int fontSize, int *codepoints, int codepointCount);
Font GetFontDefault(void);
void UnloadFont(Font font);
void SetTextLineSpacing(int spacing);

// --- Ввод ---
bool IsKeyDown(int key);
bool IsKeyPressed(int key);
bool IsKeyReleased(int key);
bool IsMouseButtonDown(int button);
Vector2 GetWorldToScreen(Vector3 position, Camera3D camera);
Vector2 GetMousePosition(void);

// ---- Управляемая мышь для тестов -------------------------------------------
// Настоящий raylib такого не умеет: это только для заглушки. Тесты ставят
// курсор в точку и «нажимают» кнопку, чтобы проверить интерфейс.
void stub_mouse_set(float x, float y);
void stub_mouse_button(int button, bool down);
void stub_mouse_end_frame(void);
bool IsMouseButtonPressed(int button);
bool CheckCollisionPointRec(Vector2 point, Rectangle rec);

// --- звук (в заглушке: устройство «открывается», звуки валидны) --------------
void  InitAudioDevice(void);
void  CloseAudioDevice(void);
void  SetMasterVolume(float volume);
bool  IsAudioDeviceReady(void);
Sound LoadSoundFromWave(Wave wave);
Sound LoadSound(const char *fileName);
bool  IsSoundValid(Sound sound);
void  PlaySound(Sound sound);
void  StopSound(Sound sound);
void  SetSoundVolume(Sound sound, float volume);
void  SetSoundPitch(Sound sound, float pitch);
void  UnloadSound(Sound sound);
bool  IsSoundPlaying(Sound sound);
bool IsMouseButtonDown(int button);
bool IsMouseButtonReleased(int button);
Vector2 GetMouseDelta(void);
void SetMousePosition(int x, int y);
void DisableCursor(void);
void EnableCursor(void);
bool IsCursorHidden(void);
float GetMouseWheelMove(void);

// --- Файлы и утилиты ---
bool FileExists(const char *fileName);
bool DirectoryExists(const char *dirPath);
int  MakeDirectory(const char *dirPath);
FilePathList LoadDirectoryFiles(const char *dirPath);
void UnloadDirectoryFiles(FilePathList files);
int  GetDirectoryFileCount(const char *dirPath);
int TextCopy(char *dst, const char *src);
int TextToInteger(const char *text);
float TextToFloat(const char *text);
const char *TextFormat(const char *fmt, ...);
Color Fade(Color color, float alpha);
void SetTraceLogLevel(int level);
void TraceLog(int level, const char *fmt, ...);
void TakeScreenshot(const char *fileName);
int GetRandomValue(int min, int max);
void SetRandomSeed(unsigned int seed);
const char *GetWorkingDirectory(void);

// Для тестов геометрии: заглушка сохраняет последний загруженный меш,
// чтобы можно было проверить намотку граней (нормаль против обхода).
int  StubCheckWinding(void);
void StubResetWinding(void);
void StubReleasePending(void);
int  StubLoadedMeshCount(void);

// Сколько раз мир рисовался БЕЗ индексов (rlDrawVertexArray).
// Это и есть баг "растянутые треугольники": индексы выбросили, и raylib
// рисует вершины подряд. Норма — 0.
int  StubNonIndexedDraws(void);
void StubResetDrawCounters(void);

// Затенение вершин (альфа в буфере цветов) по сохранённым мешам.
// Нужны, чтобы поймать «тени не считаются»: если в шейдер ушёл NULL,
// StubMeshColorVertices вернёт 0.
int StubMeshColorVertices(int mesh_index);

// Наблюдение за rlUpdateVertexBuffer: пересчиталось ли затенение вершин.
// Spread == 0 значит «все вершины одинаково освещены», то есть тени нет.
int  StubVertexUpdateCount(void);
int  StubLastUpdateBytes(void);
int  StubLastUpdateShadeSpread(void);
int  StubLastUpdateShadeMax(void);
void StubResetVertexUpdates(void);
int StubMeshShadeSpread(int mesh_index);

// Диагностика геометрии: максимальное ребро треугольника в меше (в метрах).
// Если треугольник "растянут" между разными стенами, ребро будет огромным.
double StubTriangleMaxEdge(int mesh_index);
int    StubMeshVertCount(int mesh_index);
int    StubMeshTriCount(int mesh_index);
const float *StubMeshVerts(int mesh_index);

// UV сохранённого меша (2 float на вершину) или NULL.
const float *StubMeshUVs(int mesh_index);
const unsigned short *StubMeshIndices(int mesh_index);

// Для теста: счётчик кадров, чтобы main() сам завершился
int  StubFrameLimit(void);
void StubSetFrameLimit(int frames);
int  StubFrameCount(void);

// Сколько раз вызывались конкретные функции — для проверок в тестах
int  StubCallCount(const char *name);

#endif // STUB_RAYLIB_H
