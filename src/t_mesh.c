// =============================================================================
//  t_mesh.c — загрузка и отрисовка статических мешей
// =============================================================================
//  Главное: рисуем ТОЛЬКО по индексам (rlDrawVertexArrayElements).
//  Почему — подробно в t_mesh.h. Коротко: raylib'овский DrawMesh при
//  mesh.indices == NULL рисует вершины подряд, и стены превращаются в
//  длинные диагональные полосы. Именно это и было на скриншоте.
// =============================================================================
#include "t_mesh.h"
#include "t_log.h"

#include "rlgl.h"

// Атрибуты нашего шейдера (t_shaders.c). Значения совпадают с raylib,
// но здесь они заданы явно — чтобы не зависеть от внутренних констант.
#define ATTR_POSITION 0
#define ATTR_TEXCOORD 1
#define ATTR_NORMAL   2
#define ATTR_COLOR    3

TMesh tmesh_upload(const float *positions, const float *uvs, const float *normals,
                   const unsigned char *colors,
                   int vertex_count, const unsigned short *indices, int index_count)
{
    TMesh m = { 0 };

    if (!positions || vertex_count <= 0 || !indices || index_count <= 0)
    {
        TLOG_ERROR("tmesh_upload: пустые данные");
        return m;
    }

    m.vertex_count = vertex_count;
    m.triangle_count = index_count/3;

    // Копии для расчёта теней
    m.cpu_pos = (float *)malloc((size_t)vertex_count*3*sizeof(float));
    m.cpu_nrm = (float *)malloc((size_t)vertex_count*3*sizeof(float));
    if (m.cpu_pos) memcpy(m.cpu_pos, positions, (size_t)vertex_count*3*sizeof(float));
    if (m.cpu_nrm) memcpy(m.cpu_nrm, normals ? normals : positions, (size_t)vertex_count*3*sizeof(float));

    // VAO запоминает, какие атрибуты включены и в какие VBO они смотрят.
    m.vao = rlLoadVertexArray();
    rlEnableVertexArray(m.vao);

    // --- Позиции -------------------------------------------------------------
    m.vbo_pos = rlLoadVertexBuffer(positions, vertex_count*3*(int)sizeof(float), false);
    rlSetVertexAttribute(ATTR_POSITION, 3, RL_FLOAT, 0, 0, 0);
    rlEnableVertexAttribute(ATTR_POSITION);

    // --- UV ------------------------------------------------------------------
    if (uvs)
    {
        m.vbo_uv = rlLoadVertexBuffer(uvs, vertex_count*2*(int)sizeof(float), false);
        rlSetVertexAttribute(ATTR_TEXCOORD, 2, RL_FLOAT, 0, 0, 0);
        rlEnableVertexAttribute(ATTR_TEXCOORD);
    }
    else
    {
        float zero[2] = { 0.0f, 0.0f };
        rlSetVertexAttributeDefault(ATTR_TEXCOORD, zero, SHADER_ATTRIB_VEC2, 2);
        rlDisableVertexAttribute(ATTR_TEXCOORD);
    }

    // --- Нормали -------------------------------------------------------------
    if (normals)
    {
        m.vbo_nrm = rlLoadVertexBuffer(normals, vertex_count*3*(int)sizeof(float), false);
        rlSetVertexAttribute(ATTR_NORMAL, 3, RL_FLOAT, 0, 0, 0);
        rlEnableVertexAttribute(ATTR_NORMAL);
    }
    else
    {
        float up[3] = { 0.0f, 1.0f, 0.0f };
        rlSetVertexAttributeDefault(ATTR_NORMAL, up, SHADER_ATTRIB_VEC3, 3);
        rlDisableVertexAttribute(ATTR_NORMAL);
    }

    // --- Цвет/затенение вершин ----------------------------------------------
    if (colors)
    {
        m.vbo_col = rlLoadVertexBuffer(colors, vertex_count*4*(int)sizeof(unsigned char), false);
        rlSetVertexAttribute(ATTR_COLOR, 4, RL_UNSIGNED_BYTE, 1, 0, 0);
        rlEnableVertexAttribute(ATTR_COLOR);
    }
    else
    {
        // Белый = «затенения нет»: 255 в альфе означает «полностью освещено»
        float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        rlSetVertexAttributeDefault(ATTR_COLOR, white, SHADER_ATTRIB_VEC4, 4);
        rlDisableVertexAttribute(ATTR_COLOR);
    }

    // --- Индексы -------------------------------------------------------------
    // Отдельный EBO. Именно его отсутствие в raylib-пути (индекс 6 в массиве
    // из 7) давало мусорные треугольники.
    m.ebo = rlLoadVertexBufferElement(indices, index_count*(int)sizeof(unsigned short), false);

    rlDisableVertexArray();

    TLOG_DEBUG("меш загружен: %d вершин, %d треугольников (vao=%u, ebo=%u)",
               vertex_count, m.triangle_count, m.vao, m.ebo);

    return m;
}

void tmesh_draw(const TMesh *mesh, Material material, Matrix transform)
{
    if (!mesh || mesh->vao == 0 || mesh->vertex_count == 0) return;

    // Те же матрицы и цвет, что передаёт raylib в DrawMesh:
    // без них шейдер нарисует меш в начале координат или без текстуры.
    Matrix matModel = MatrixMultiply(transform, rlGetMatrixTransform());
    Matrix matView = rlGetMatrixModelview();
    Matrix matProjection = rlGetMatrixProjection();

    Matrix matModelView = MatrixMultiply(matModel, matView);
    Matrix mvp = MatrixMultiply(matModelView, matProjection);

    rlEnableShader(material.shader.id);

    if (material.shader.locs)
    {
        if (material.shader.locs[SHADER_LOC_MATRIX_MVP] != -1)
            rlSetUniformMatrix(material.shader.locs[SHADER_LOC_MATRIX_MVP], mvp);

        if (material.shader.locs[SHADER_LOC_MATRIX_MODEL] != -1)
            rlSetUniformMatrix(material.shader.locs[SHADER_LOC_MATRIX_MODEL], matModel);

        if (material.shader.locs[SHADER_LOC_MATRIX_NORMAL] != -1)
            rlSetUniformMatrix(material.shader.locs[SHADER_LOC_MATRIX_NORMAL],
                               MatrixTranspose(MatrixInvert(matModel)));

        if (material.shader.locs[SHADER_LOC_COLOR_DIFFUSE] != -1)
        {
            Color c = material.maps ? material.maps[MATERIAL_MAP_DIFFUSE].color : WHITE;
            float col[4] = { c.r/255.0f, c.g/255.0f, c.b/255.0f, c.a/255.0f };
            rlSetUniform(material.shader.locs[SHADER_LOC_COLOR_DIFFUSE], col, SHADER_UNIFORM_VEC4, 1);
        }

        // Текстура в слот 0 + сообщаем шейдеру, что texture0 = слот 0
        if (material.maps)
        {
            Texture2D tex = material.maps[MATERIAL_MAP_DIFFUSE].texture;
            if (tex.id > 0)
            {
                rlActiveTextureSlot(0);
                rlEnableTexture(tex.id);
            }
            if (material.shader.locs[SHADER_LOC_MAP_DIFFUSE] != -1)
                rlSetUniform(material.shader.locs[SHADER_LOC_MAP_DIFFUSE], &(int){ 0 }, SHADER_UNIFORM_INT, 1);
        }
    }

    rlEnableVertexArray(mesh->vao);
    rlEnableVertexBufferElement(mesh->ebo);

    // Вот главное отличие от старого кода: рисуем ИМЕННО по индексам.
    // Раньше raylib видел mesh.indices == NULL (мы сами освободили массив)
    // и рисовал вершины подряд как треугольники — отсюда были растянутые
    // "полосы" вместо стен.
    rlDrawVertexArrayElements(0, mesh->triangle_count*3, 0);

    rlDisableVertexArray();
    rlDisableVertexBufferElement();

    if (material.maps && material.maps[MATERIAL_MAP_DIFFUSE].texture.id > 0) rlDisableTexture();

    // Вернуть rlgl в исходное состояние (как в конце DrawMesh),
    // иначе следующий вызов (например, спрайт факела) унаследует наш шейдер.
    rlDisableShader();
}

void tmesh_set_colors(TMesh *mesh, const unsigned char *colors)
{
    if (!mesh || !colors || mesh->vertex_count <= 0) return;

    int bytes = mesh->vertex_count*4;

    // Первый раз буфера цвета может не быть — создаём
    if (mesh->vbo_col == 0)
    {
        rlEnableVertexArray(mesh->vao);
        mesh->vbo_col = rlLoadVertexBuffer(colors, bytes, true);
        rlSetVertexAttribute(ATTR_COLOR, 4, RL_UNSIGNED_BYTE, 1, 0, 0);
        rlEnableVertexAttribute(ATTR_COLOR);
        rlDisableVertexArray();
    }
    else
    {
        rlUpdateVertexBuffer(mesh->vbo_col, colors, bytes, 0);
    }
}

void tmesh_unload(TMesh *mesh)
{
    if (!mesh) return;

    if (mesh->vao) rlUnloadVertexArray(mesh->vao);
    if (mesh->vbo_pos) rlUnloadVertexBuffer(mesh->vbo_pos);
    if (mesh->vbo_uv) rlUnloadVertexBuffer(mesh->vbo_uv);
    if (mesh->vbo_nrm) rlUnloadVertexBuffer(mesh->vbo_nrm);
    if (mesh->vbo_col) rlUnloadVertexBuffer(mesh->vbo_col);
    if (mesh->ebo) rlUnloadVertexBuffer(mesh->ebo);

    free(mesh->cpu_pos);
    free(mesh->cpu_nrm);

    memset(mesh, 0, sizeof(*mesh));
}
