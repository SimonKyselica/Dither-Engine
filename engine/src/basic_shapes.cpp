#include "engine/basic_shapes.h"

namespace engine {

void LoadBasicShapes(Renderer& renderer) {
    MeshData cube;
    AddBox(cube, {}, {1, 1, 1}, 0.5f, 1.0f);
    renderer.SetMesh(Asset("basic/cube"), cube);

    // Few triangles, because PS1 games had few to spend.
    MeshData sphere;
    AddSphere(sphere, {}, 0.5f, 12, 8);
    renderer.SetMesh(Asset("basic/sphere"), sphere);

    MeshData cylinder;
    AddCylinder(cylinder, {}, 0.5f, 1.0f, 12);
    renderer.SetMesh(Asset("basic/cylinder"), cylinder);

    MeshData plane;
    AddQuad(plane, {-5, 0, 5}, {10, 0, 0}, {0, 0, -10}, 10, 10, {10, 10});
    renderer.SetMesh(Asset("basic/plane"), plane);
}

} // namespace engine
