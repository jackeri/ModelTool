#include "gtest/gtest.h"
#include "mesh_optimize.h"
#include "filesystem.h"
#include "morph_model.h"
#include "skeletal_model.h"
#include "skeletal_tools.h"

#include <array>
#include <filesystem>
#include <memory>

using namespace mt;
using namespace mt::model;

namespace {
	/**
	 * A flat grid of quads in the XY plane (z = height(x, y)) with two frames, the second moved by (0, 0, 10)
	 */
	morph::MorphModel grid(int size, const std::function<float(float, float)> &height)
	{
		morph::MorphModel out;
		out.frames.resize(2);
		morph::Mesh mesh;
		mesh.name = "grid";
		mesh.frames.resize(2);
		for (int y = 0; y <= size; y++)
		{
			for (int x = 0; x <= size; x++)
			{
				const glm::vec3 pos{float(x), float(y), height(float(x), float(y))};
				mesh.texCoords.emplace_back(float(x) / float(size), float(y) / float(size));
				mesh.frames[0].push_back({pos, {0, 0, 1}});
				mesh.frames[1].push_back({pos + glm::vec3(0, 0, 10), {0, 0, 1}});
			}
		}
		for (int y = 0; y < size; y++)
		{
			for (int x = 0; x < size; x++)
			{
				const int a = y * (size + 1) + x, b = a + 1, c = a + size + 1, d = c + 1;
				// Clockwise seen from +Z, like idTech
				mesh.tris.emplace_back(a, c, b);
				mesh.tris.emplace_back(b, c, d);
			}
		}
		mesh.collapseMap.assign(mesh.texCoords.size(), 0);
		out.meshes.push_back(mesh);
		return out;
	}

	std::unique_ptr<skeletal::SkeletalModel> mannequin()
	{
		mt::io::FileSystem disk;
		std::unique_ptr<Model> loaded(
			model::io::loadModel(disk.loadFile(std::filesystem::absolute("data/models/mdm/mannequin.mdm").string())));
		model::io::loadAnimation(loaded.get(), disk.loadFile(std::filesystem::absolute("data/models/mdm/mannequin.mdx").string()));
		return std::unique_ptr<skeletal::SkeletalModel>(dynamic_cast<skeletal::SkeletalModel *>(loaded.release()));
	}

	using Triangle = std::array<std::array<float, 3>, 3>;

	/*! The triangles as position triples, each turned to start at its smallest corner (keeps the winding), sorted */
	template<typename Position>
	std::vector<Triangle> triangleSet(const std::vector<glm::ivec3> &tris, const Position &position)
	{
		std::vector<Triangle> out;
		for (const auto &tri : tris)
		{
			Triangle corners;
			for (int i = 0; i < 3; i++)
			{
				const glm::vec3 p = position(tri[i]);
				corners[size_t(i)] = {p.x, p.y, p.z};
			}
			const auto smallest = size_t(std::min_element(corners.begin(), corners.end()) - corners.begin());
			std::rotate(corners.begin(), corners.begin() + long(smallest), corners.end());
			out.push_back(corners);
		}
		std::sort(out.begin(), out.end());
		return out;
	}

	std::vector<Triangle> triangleSet(const morph::Mesh &mesh, int frame)
	{
		return triangleSet(mesh.tris, [&](int v) { return mesh.frames[size_t(frame)][size_t(v)].pos; });
	}

	std::vector<Triangle> triangleSet(const skeletal::SkeletalModel &model, const skeletal::Mesh &mesh, int frame)
	{
		return triangleSet(mesh.tris, [&](int v) { return skeletal::posedVertex(model, mesh, mesh.vertices[size_t(v)], frame); });
	}

	void expectAllVerticesUsed(const std::vector<glm::ivec3> &tris, size_t vertices)
	{
		std::vector<bool> used(vertices, false);
		for (const auto &tri : tris)
		{
			for (int i = 0; i < 3; i++)
			{
				ASSERT_GE(tri[i], 0);
				ASSERT_LT(size_t(tri[i]), vertices);
				used[size_t(tri[i])] = true;
			}
		}
		EXPECT_TRUE(std::all_of(used.begin(), used.end(), [](bool value) { return value; }));
	}
}

TEST(MeshOptimizeTest, SimplifyFlatGrid)
{
	auto model = grid(20, [](float, float) { return 0.0f; });
	SimplifyOptions options;
	options.ratio = 0.1f;
	const auto result = simplifyMeshes(model, options);
	EXPECT_EQ(result.trianglesBefore, 800);
	EXPECT_EQ(result.verticesBefore, 441);
	EXPECT_LE(result.trianglesAfter, 80);
	EXPECT_GT(result.trianglesAfter, 0);

	// Every frame keeps the remaining vertices, the unused ones are gone
	const auto &mesh = model.meshes[0];
	EXPECT_EQ(mesh.tris.size(), result.trianglesAfter);
	EXPECT_EQ(mesh.texCoords.size(), result.verticesAfter);
	ASSERT_EQ(mesh.frames[1].size(), mesh.texCoords.size());
	for (size_t v = 0; v < mesh.texCoords.size(); v++)
	{
		EXPECT_EQ(mesh.frames[1][v].pos, mesh.frames[0][v].pos + glm::vec3(0, 0, 10));
		// The texture coordinates stayed with their vertex
		EXPECT_FLOAT_EQ(mesh.texCoords[v].x, mesh.frames[0][v].pos.x / 20.0f);
	}
	expectAllVerticesUsed(mesh.tris, mesh.texCoords.size());
	EXPECT_TRUE(mesh.collapseMap.empty());
	model.validate();

	// Still the whole square, nothing turned over (clockwise seen from above: the normal of v1, v2, v3 is (v3-v1) x (v2-v1)).
	// meshoptimizer can keep a triangle with its corners on one line where removing it would leave a T-junction
	float area = 0.0f;
	for (const auto &tri : mesh.tris)
	{
		const glm::vec3 a = mesh.frames[0][size_t(tri.x)].pos, b = mesh.frames[0][size_t(tri.y)].pos, c = mesh.frames[0][size_t(tri.z)].pos;
		const glm::vec3 normal = glm::cross(c - a, b - a);
		EXPECT_GE(normal.z, 0.0f);
		area += glm::length(normal) * 0.5f;
	}
	EXPECT_NEAR(area, 400.0f, 1e-2f);
}

TEST(MeshOptimizeTest, SimplifyStopsAtTheError)
{
	auto bumpy = [](float x, float y) { return 2.0f * std::sin(x * 0.9f) * std::cos(y * 0.7f); };
	auto model = grid(20, bumpy);
	SimplifyOptions options;
	options.ratio = 0.01f;
	options.error = 0.001f;
	const auto strict = simplifyMeshes(model, options);
	EXPECT_GT(strict.trianglesAfter, 8); // the error limit stops it long before 1 %
	EXPECT_LE(strict.error, 0.001f + 1e-6f);

	auto loose = grid(20, bumpy);
	options.error = 1.0f;
	EXPECT_LT(simplifyMeshes(loose, options).trianglesAfter, strict.trianglesAfter);

	// Ratio 1 keeps every triangle
	auto whole = grid(4, bumpy);
	options.ratio = 1.0f;
	EXPECT_EQ(simplifyMeshes(whole, options).trianglesAfter, 32);
}

TEST(MeshOptimizeTest, SimplifySkeletal)
{
	auto model = mannequin();
	ASSERT_TRUE(model);
	const auto before = *model;

	SimplifyOptions options;
	options.ratio = 0.5f;
	options.error = 0.05f;
	options.mesh = 2; // l_legs
	const auto result = simplifyMeshes(*model, options);
	EXPECT_EQ(result.trianglesBefore, 200);
	EXPECT_LT(result.trianglesAfter, 200);
	EXPECT_EQ(model->meshes[0].tris.size(), before.meshes[0].tris.size()); // the other meshes stay

	// The weights follow their vertices: every kept vertex is posed where it was
	const auto &mesh = model->meshes[2];
	expectAllVerticesUsed(mesh.tris, mesh.vertices.size());
	size_t weights = 0;
	for (const auto &vert : mesh.vertices)
	{
		ASSERT_EQ(vert.startWeight, int(weights));
		weights += size_t(vert.weightCount);
		const glm::vec3 posed = skeletal::posedVertex(*model, mesh, vert, 3);
		bool found = false;
		for (const auto &old : before.meshes[2].vertices)
		{
			found = found || glm::distance(skeletal::posedVertex(before, before.meshes[2], old, 3), posed) < 1e-4f;
		}
		EXPECT_TRUE(found);
	}
	EXPECT_EQ(weights, mesh.weights.size());

	EXPECT_THROW(simplifyMeshes(*model, {0.5f, 0.01f, false, 9}), mt_exception);
	EXPECT_THROW(simplifyMeshes(*model, {1.5f}), mt_exception);
	EXPECT_THROW(simplifyMeshes(*model, {0.5f, -1.0f}), mt_exception);
}

TEST(MeshOptimizeTest, OptimizeKeepsTheTriangles)
{
	// Morph: every frame has the same triangles, with the same winding
	mt::io::FileSystem disk;
	std::unique_ptr<Model> loaded(model::io::loadModel(disk.loadFile(std::filesystem::absolute("data/models/md3/tube.md3").string())));
	auto &tube = dynamic_cast<morph::MorphModel &>(*loaded);
	const auto before = tube.meshes[0];
	EXPECT_EQ(optimizeMeshes(tube), 1);
	ASSERT_EQ(tube.meshes[0].tris.size(), before.tris.size());
	EXPECT_EQ(tube.meshes[0].texCoords.size(), before.texCoords.size()); // every vertex is used
	for (int frame = 0; frame < tube.numFrames(); frame++)
	{
		EXPECT_EQ(triangleSet(tube.meshes[0], frame), triangleSet(before, frame)) << frame;
	}
	tube.validate();

	// Skeletal: the same posed triangles, valid weights
	auto model = mannequin();
	const auto original = *model;
	EXPECT_EQ(optimizeMeshes(*model), 4);
	for (size_t m = 0; m < model->meshes.size(); m++)
	{
		EXPECT_EQ(triangleSet(*model, model->meshes[m], 5), triangleSet(original, original.meshes[m], 5)) << m;
	}
	EXPECT_EQ(optimizeMeshes(*model, 1), 1);
	EXPECT_THROW(optimizeMeshes(*model, 4), mt_exception);
}
