#include "check.h"
#include "meshes.h"

#include "ubeconv.h"

using namespace ubeconv;

TEST(GridMesh_HeightAndWinding) {
    const auto m = GridMesh(3, 1.0f, [](float, float) { return 2.0f; });
    CHECK(m.verts.size() == 9);
    for (const auto& v : m.verts) CHECK_NEAR(v.z, 2.0f, 1e-6f);
    CHECK(m.tris.size() == 8);
    const auto& t = m.tris[0];
    const Vector3 n = (m.verts[t.p2] - m.verts[t.p1]).cross(m.verts[t.p3] - m.verts[t.p1]);
    CHECK(n.z > 0.0f);
}
