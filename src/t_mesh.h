// =============================================================================
//  t_mesh.h — свой загрузчик статических мешей в GPU
// =============================================================================
//  Почему не DrawMesh из raylib (это была реальная причина "растянутых
//  треугольников" на экране):
//
//  DrawMesh выбирает способ рисования по указателю mesh.indices:
//
//      if (mesh.indices != NULL) rlDrawVertexArrayElements(...);  // по индексам
//      else                      rlDrawVertexArray(...);          // вершины подряд
//
//  Мы после загрузки на GPU освобождали CPU-копии и обнуляли указатели —
//  в том числе mesh.indices. raylib видел NULL и молча рисовал вершины
//  подряд как треугольники: каждый треугольник склеивался из вершин разных
//  стен. Отсюда длинные диагональные полосы вместо квадратных плиток.
//
//  Здесь мы сами владеем VAO и EBO и всегда рисуем по индексам.
//  Плюс: не зависим от внутренних констант raylib (vboId[6] из 7 и т.п.)
//  и не отдаём raylib владение нашими массивами (иначе двойное free).
//
//  Всё прозрачно: три VBO (позиции, UV, нормали) + один EBO + VAO.
// =============================================================================
#ifndef T_MESH_H
#define T_MESH_H

#include "t_common.h"

typedef struct TMesh {
    unsigned int vao;
    unsigned int vbo_pos;
    unsigned int vbo_uv;
    unsigned int vbo_nrm;
    unsigned int vbo_col;      // цвет+затенение вершин (тот же буфер, что vbo_nrm)
    unsigned int ebo;

    int vertex_count;
    int triangle_count;

    // Копии в обычной памяти: по ним считается затенение вершин.
    // Занимают немного (весь уровень — десятки килобайт).
    float *cpu_pos;
    float *cpu_nrm;
} TMesh;

// Загрузить статический меш. После вызова CPU-массивы можно освобождать:
// копия уже в видеопамяти.
// colors — необязательный массив RGBA (4 байта на вершину): альфа хранит
// затенение (255 = свет, ~77 = тень). Так тени считаются один раз на вершину,
// а не на каждый пиксель — это и вернуло FPS.
TMesh tmesh_upload(const float *positions, const float *uvs, const float *normals,
                   const unsigned char *colors,
                   int vertex_count, const unsigned short *indices, int index_count);

// Нарисовать меш с материалом (шейдер материала должен быть уже настроен
// так же, как для DrawMesh: mvp/matModel/matNormal/colDiffuse и т.д.).
void tmesh_draw(const TMesh *mesh, Material material, Matrix transform);

void tmesh_unload(TMesh *mesh);

// Залить новый цвет/затенение вершин в уже загруженный меш.
void tmesh_set_colors(TMesh *mesh, const unsigned char *colors);

#endif // T_MESH_H
