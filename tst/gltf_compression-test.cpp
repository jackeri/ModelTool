#include "gtest/gtest.h"
#include "model_gltf.h"
#include "measure.h"
#include "morph_model.h"

#include <meshoptimizer.h>

#include <cstring>

using namespace mt;
using namespace mt::model;

// Files with EXT_meshopt_compression / KHR_meshopt_compression, KHR_mesh_quantization and KHR_texture_transform, made
// here with meshoptimizer's encoders (like gltfpack makes them)

namespace {
	constexpr float UNITS_PER_METER = 1.0f / METERS_PER_UNIT;

	Ref<mt::io::MTFile> memoryFile(const std::string &name, const std::vector<byte> &data)
	{
		auto file = make_ref<mt::io::MTFile>();
		file->data = make_ref<std::vector<byte>>(data);
		file->len = data.size();
		file->data->push_back(0);
		file->name = name;
		file->ext = model::io::normalizeExtension(name);
		return file;
	}

	std::vector<byte> glb(const std::string &json, std::vector<byte> bin)
	{
		std::string paddedJson = json;
		while (paddedJson.size() % 4)
		{
			paddedJson += ' ';
		}
		while (bin.size() % 4)
		{
			bin.push_back(0);
		}
		std::vector<byte> out;
		auto put32 = [&](uint32_t value) {
			for (int i = 0; i < 4; i++)
			{
				out.push_back(byte((value >> (8u * unsigned(i))) & 0xffu));
			}
		};
		out.insert(out.end(), {'g', 'l', 'T', 'F'});
		put32(2);
		put32(uint32_t(12 + 8 + paddedJson.size() + 8 + bin.size()));
		put32(uint32_t(paddedJson.size()));
		put32(0x4E4F534Au);
		out.insert(out.end(), paddedJson.begin(), paddedJson.end());
		put32(uint32_t(bin.size()));
		put32(0x004E4942u);
		out.insert(out.end(), bin.begin(), bin.end());
		return out;
	}

	template<typename T>
	std::vector<byte> bytes(const std::vector<T> &values)
	{
		std::vector<byte> out(values.size() * sizeof(T));
		std::memcpy(out.data(), values.data(), out.size());
		return out;
	}

	/*! Buffer views compressed into buffer 0 (the GLB chunk), with buffer 1 as the empty fallback */
	struct Compressed {
		std::vector<byte> bin{};
		std::vector<std::string> views{};
		size_t fallbackLength = 0;
		std::string extension = "EXT_meshopt_compression";

		int
		add(const std::vector<byte> &compressed, size_t count, size_t stride, const std::string &mode, const std::string &filter = "NONE")
		{
			const size_t offset = bin.size();
			bin.insert(bin.end(), compressed.begin(), compressed.end());
			while (bin.size() % 4)
			{
				bin.push_back(0);
			}
			const size_t length = count * stride;
			views.push_back("{\"buffer\": 1, \"byteOffset\": " + std::to_string(fallbackLength)
							+ ", \"byteLength\": " + std::to_string(length)
							+ (mode == "ATTRIBUTES" && stride % 4 == 0 && count > 1 ? ", \"byteStride\": " + std::to_string(stride) : "")
							+ ", \"extensions\": {\"" + extension + "\": {\"buffer\": 0, \"byteOffset\": " + std::to_string(offset)
							+ ", \"byteLength\": " + std::to_string(compressed.size()) + ", \"byteStride\": " + std::to_string(stride)
							+ ", \"count\": " + std::to_string(count) + ", \"mode\": \"" + mode + "\", \"filter\": \"" + filter + "\"}}}");
			fallbackLength += (length + 3) / 4 * 4;
			return int(views.size()) - 1;
		}

		int vertices(const std::vector<byte> &data, size_t count, size_t stride, const std::string &filter = "NONE")
		{
			std::vector<byte> out(meshopt_encodeVertexBufferBound(count, stride));
			out.resize(meshopt_encodeVertexBuffer(out.data(), out.size(), data.data(), count, stride));
			return add(out, count, stride, "ATTRIBUTES", filter);
		}

		int indices(const std::vector<unsigned int> &values, size_t vertexCount)
		{
			std::vector<byte> out(meshopt_encodeIndexBufferBound(values.size(), vertexCount));
			out.resize(meshopt_encodeIndexBuffer(out.data(), out.size(), values.data(), values.size()));
			return add(out, values.size(), 2, "TRIANGLES");
		}

		[[nodiscard]] std::string json() const
		{
			std::string list;
			for (const auto &view : views)
			{
				list += (list.empty() ? "" : ", ") + view;
			}
			return "\"bufferViews\": [" + list + "], \"buffers\": [{\"byteLength\": " + std::to_string(bin.size()) + "}, {\"byteLength\": "
				   + std::to_string(fallbackLength) + ", \"extensions\": {\"" + extension + "\": {\"fallback\": true}}}]";
		}
	};

	/**
	 * A quad (glTF XY plane, 1 m, facing +Z) with quantized and compressed attributes; its node turns 90 degrees around
	 * glTF Y in one second
	 */
	std::pair<std::string, std::vector<byte>> quantizedQuad(const std::string &extension, bool required = true)
	{
		Compressed data;
		data.extension = extension;

		// KHR_mesh_quantization: positions as shorts (padded to 8 bytes), the node's scale turns them into meters
		const std::vector<int16_t> positions = {0, 0, 0, 0, 1000, 0, 0, 0, 1000, 1000, 0, 0, 0, 1000, 0, 0};
		const int positionView = data.vertices(bytes(positions), 4, 8);

		// Normals as normalized bytes with the octahedral filter
		const std::vector<float> normals = {0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0};
		std::vector<int8_t> octahedral(16);
		meshopt_encodeFilterOct(octahedral.data(), 4, 4, 8, normals.data());
		const int normalView = data.vertices(bytes(octahedral), 4, 4, "OCTAHEDRAL");

		// Texture coordinates as normalized unsigned shorts, scaled and moved by KHR_texture_transform
		const std::vector<uint16_t> uvs = {0, 0, 65535, 0, 65535, 65535, 0, 65535};
		const int uvView = data.vertices(bytes(uvs), 4, 4);

		const int indexView = data.indices({0, 1, 2, 0, 2, 3}, 4);

		// The animation: times as floats, rotations as shorts with the quaternion filter
		const std::vector<float> times = {0.0f, 1.0f};
		const int timeView = data.vertices(bytes(times), 2, 4);
		const float half = std::sqrt(0.5f);
		const std::vector<float> rotations = {0, 0, 0, 1, 0, half, 0, half};
		std::vector<int16_t> quaternions(8);
		meshopt_encodeFilterQuat(quaternions.data(), 2, 8, 12, rotations.data());
		const int rotationView = data.vertices(bytes(quaternions), 2, 8, "QUATERNION");

		auto accessor = [](int view, int type, int count, const char *kind, bool normalized, const std::string &extra = "") {
			return "{\"bufferView\": " + std::to_string(view) + ", \"componentType\": " + std::to_string(type) + ", \"count\": "
				   + std::to_string(count) + ", \"type\": \"" + kind + "\"" + (normalized ? ", \"normalized\": true" : "") + extra + "}";
		};
		const std::string accessors = accessor(positionView, 5122, 4, "VEC3", false, ", \"min\": [0, 0, 0], \"max\": [1000, 1000, 0]")
									  + ", " + accessor(normalView, 5120, 4, "VEC3", true) + ", " + accessor(uvView, 5123, 4, "VEC2", true)
									  + ", " + accessor(indexView, 5123, 6, "SCALAR", false) + ", "
									  + accessor(timeView, 5126, 2, "SCALAR", false, ", \"min\": [0], \"max\": [1]") + ", "
									  + accessor(rotationView, 5122, 2, "VEC4", true);

		const std::string used = "\"" + extension + "\", \"KHR_mesh_quantization\", \"KHR_texture_transform\"";
		const std::string json
			= "{\"asset\": {\"version\": \"2.0\"}, \"extensionsUsed\": [" + used + "], "
			  + (required ? "\"extensionsRequired\": [\"" + extension + "\", \"KHR_mesh_quantization\"], " : "")
			  + "\"scene\": 0, \"scenes\": [{\"nodes\": [0]}], \"nodes\": [{\"name\": \"quad\", \"mesh\": 0, \"scale\": [0.001, 0.001, "
				"0.001]}],"
				"\"materials\": [{\"name\": \"tiles\", \"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 0, \"extensions\": "
				"{\"KHR_texture_transform\": {\"offset\": [0.25, 0.5], \"scale\": [2, 3]}}}}}],"
				"\"textures\": [{\"source\": 0}], \"images\": [{\"uri\": \"tiles.png\"}],"
				"\"meshes\": [{\"name\": \"quad\", \"primitives\": [{\"attributes\": {\"POSITION\": 0, \"NORMAL\": 1, \"TEXCOORD_0\": 2}, "
				"\"indices\": 3, \"material\": 0}]}],"
				"\"animations\": [{\"name\": \"turn\", \"samplers\": [{\"input\": 4, \"output\": 5}], "
				"\"channels\": [{\"sampler\": 0, \"target\": {\"node\": 0, \"path\": \"rotation\"}}]}],"
				"\"accessors\": ["
			  + accessors + "], " + data.json() + "}";
		return {json, data.bin};
	}

	void expectVec(const glm::vec3 &actual, const glm::vec3 &expected, float tolerance)
	{
		EXPECT_NEAR(actual.x, expected.x, tolerance);
		EXPECT_NEAR(actual.y, expected.y, tolerance);
		EXPECT_NEAR(actual.z, expected.z, tolerance);
	}

	void checkQuad(const morph::MorphModel &model)
	{
		ASSERT_EQ(model.meshes.size(), 1);
		const auto &mesh = model.meshes[0];
		ASSERT_EQ(mesh.tris.size(), 2);
		EXPECT_EQ(mesh.tris[0], glm::ivec3(0, 2, 1)); // the decoded indices, turned clockwise
		EXPECT_EQ(mesh.tris[1], glm::ivec3(0, 3, 2));
		EXPECT_EQ(model.numFrames(), 25);

		// Dequantized by the node's scale, glTF (x, y, z) in meters is (x, -z, y) in game units
		expectVec(mesh.frames[0][1].pos, glm::vec3{1, 0, 0} * UNITS_PER_METER, 1e-3f);
		expectVec(mesh.frames[0][2].pos, glm::vec3{1, 0, 1} * UNITS_PER_METER, 1e-3f);
		// The normals are unit length again (bytes, scaled by the node)
		expectVec(mesh.frames[0][0].normal, {0, -1, 0}, 1e-3f);

		// Turned 90 degrees around glTF Y (game Z): glTF +X goes to glTF -Z, game +Y; the quaternion filter has 12 bits
		expectVec(mesh.frames[24][1].pos, glm::vec3{0, 1, 0} * UNITS_PER_METER, 0.05f);
		expectVec(mesh.frames[24][0].normal, {1, 0, 0}, 1e-2f);

		// KHR_texture_transform: uv * (2, 3) + (0.25, 0.5)
		EXPECT_NEAR(mesh.texCoords[0].x, 0.25f, 1e-4f);
		EXPECT_NEAR(mesh.texCoords[0].y, 0.5f, 1e-4f);
		EXPECT_NEAR(mesh.texCoords[2].x, 2.25f, 1e-4f);
		EXPECT_NEAR(mesh.texCoords[2].y, 3.5f, 1e-4f);
		EXPECT_EQ(mesh.materialName, "tiles.png");
	}
}

TEST(GltfCompressionTest, Meshopt)
{
	const auto [json, bin] = quantizedQuad("EXT_meshopt_compression");
	std::unique_ptr<Model> loaded(loadGLTF(memoryFile("quad.glb", glb(json, bin))));
	auto *model = dynamic_cast<morph::MorphModel *>(loaded.get());
	ASSERT_TRUE(model);
	checkQuad(*model);
}

TEST(GltfCompressionTest, KhrMeshoptAndOptionalExtensions)
{
	// The ratified name, and the extensions only in extensionsUsed
	const auto [json, bin] = quantizedQuad("KHR_meshopt_compression", false);
	std::unique_ptr<Model> loaded(loadGLTF(memoryFile("quad.glb", glb(json, bin))));
	auto *model = dynamic_cast<morph::MorphModel *>(loaded.get());
	ASSERT_TRUE(model);
	checkQuad(*model);
}

TEST(GltfCompressionTest, Errors)
{
	const auto [text, bin] = quantizedQuad("EXT_meshopt_compression");
	// The file with the first match of a JSON text replaced
	auto replaced = [&, &text = text, &bin = bin](const std::string &from, const std::string &to) {
		std::string json = text;
		const size_t at = json.find(from);
		EXPECT_NE(at, std::string::npos) << from;
		if (at != std::string::npos)
		{
			json.replace(at, from.size(), to);
		}
		return glb(json, bin);
	};
	auto fails = [](const std::vector<byte> &data, const std::string &message) {
		try
		{
			std::unique_ptr<Model> loaded(loadGLTF(memoryFile("broken.glb", data)));
			ADD_FAILURE() << "expected: " << message;
		}
		catch (const mt_exception &ex)
		{
			EXPECT_NE(std::string(ex.what()).find(message), std::string::npos) << ex.what();
		}
	};

	// Unknown mode and filter, an index stride the decoder can not take, a quaternion filter on 4 byte elements
	fails(replaced("\"mode\": \"TRIANGLES\"", "\"mode\": \"TRIANGLEZ\""), "Unknown mode TRIANGLEZ");
	fails(replaced("\"filter\": \"OCTAHEDRAL\"", "\"filter\": \"OCTAHEDRAX\""), "Unknown filter OCTAHEDRAX");
	fails(replaced("\"byteStride\": 2, \"count\": 6", "\"byteStride\": 3, \"count\": 6"), "Invalid index size");
	fails(replaced("\"filter\": \"OCTAHEDRAL\"", "\"filter\": \"QUATERNION\""), "Invalid QUATERNION filter");
	// Compressed data outside its buffer, and data that does not decode
	fails(replaced("\"buffer\": 0, \"byteOffset\": 0, \"byteLength\": ", "\"buffer\": 0, \"byteOffset\": 9999, \"byteLength\": "),
		  "outside its buffer");
	fails(replaced("\"count\": 4, \"mode\": \"ATTRIBUTES\"", "\"count\": 9, \"mode\": \"ATTRIBUTES\""), "Could not decode");

	// Draco is not decoded
	fails(replaced("\"extensionsRequired\": [\"", "\"extensionsRequired\": [\"KHR_draco_mesh_compression\", \""),
		  "KHR_draco_mesh_compression");
}
