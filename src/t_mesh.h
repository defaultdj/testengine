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
    unsigned int ebo;

    int vertex_count;
    int triangle_count;
} TMesh;

// Загрузить статический меш. После вызова CPU-массивы можно освобождать:
// копия уже в видеопамяти.
TMesh tmesh_upload(const float *positions, const float *uvs, const float *normals,
                   int vertex_count, const unsigned short *indices, int index_count);

// Нарисовать меш с материалом (шейдер материала должен быть уже настроен
// так же, как для DrawMesh: mvp/matModel/matNormal/colDiffuse и т.д.).
void tmesh_draw(const TMesh *mesh, Material material, Matrix transform);

void tmesh_unload(TMesh *mesh);

#endif // T_MESH_H
