#include "gtest/gtest.h"
#include "model_ufbx.h"
#include "model_gltf.h"
#include "model_gltf_write.h"
#include "measure.h"
#include "scene_import.h"
#include "skeletal_model.h"
#include "posed_model.h"
#include "skeletal_tools.h"
#include "morph_model.h"
#include "normals.h"
#include "mt_path.h"
#include "filesystem.h"

#include <cstring>
#include <filesystem>
#include <fstream>

using namespace mt;
using namespace mt::model;

// glTF is in meters, the import gives game units (1 unit = 1 inch)
constexpr float UNITS_PER_METER = 1.0f / METERS_PER_UNIT;

namespace {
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

	Ref<mt::io::MTFile> textFile(const std::string &name, const std::string &text)
	{
		return memoryFile(name, std::vector<byte>(text.begin(), text.end()));
	}

	template<typename T>
	std::unique_ptr<T> load(const Ref<mt::io::MTFile> &file)
	{
		std::unique_ptr<Model> loaded(model::io::loadModel(file));
		auto *typed = dynamic_cast<T *>(loaded.get());
		if (typed)
		{
			loaded.release();
		}
		return std::unique_ptr<T>(typed);
	}

	void expectVec(const glm::vec3 &actual, const glm::vec3 &expected, float tolerance = 1e-4f)
	{
		EXPECT_NEAR(actual.x, expected.x, tolerance);
		EXPECT_NEAR(actual.y, expected.y, tolerance);
		EXPECT_NEAR(actual.z, expected.z, tolerance);
	}

	Bounds bindBounds(const skeletal::SkeletalModel &model)
	{
		Bounds bounds{glm::vec3(1e9f), glm::vec3(-1e9f)};
		for (const auto &mesh : model.meshes)
		{
			for (const auto &vert : mesh.vertices)
			{
				bounds.min = glm::min(bounds.min, vert.pos);
				bounds.max = glm::max(bounds.max, vert.pos);
			}
		}
		return bounds;
	}

	std::string base64(const std::vector<byte> &data)
	{
		static const char *chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		for (size_t i = 0; i < data.size(); i += 3)
		{
			uint32_t value = uint32_t(data[i]) << 16u;
			if (i + 1 < data.size())
			{
				value |= uint32_t(data[i + 1]) << 8u;
			}
			if (i + 2 < data.size())
			{
				value |= uint32_t(data[i + 2]);
			}
			out += chars[(value >> 18u) & 63u];
			out += chars[(value >> 12u) & 63u];
			out += i + 1 < data.size() ? chars[(value >> 6u) & 63u] : '=';
			out += i + 2 < data.size() ? chars[value & 63u] : '=';
		}
		return out;
	}

	/*! Builds the buffer, buffer views and accessors of a small glTF file */
	class GltfBuffers {
	  public:
		int floats(const std::vector<float> &values, const char *type, int components)
		{
			return add(values.data(), values.size() * sizeof(float), 5126, values.size() / size_t(components), type);
		}

		int indices(const std::vector<uint16_t> &values)
		{
			return add(values.data(), values.size() * sizeof(uint16_t), 5123, values.size(), "SCALAR");
		}

		int bytes(const std::vector<uint8_t> &values, const char *type, int components)
		{
			return add(values.data(), values.size(), 5121, values.size() / size_t(components), type);
		}

		/**
		 * @param embed true: data URI buffer (.gltf), false: GLB binary chunk buffer
		 */
		[[nodiscard]] std::string json(bool embed = true) const
		{
			std::string buffer = "{\"byteLength\": " + std::to_string(bin.size());
			if (embed)
			{
				buffer += ", \"uri\": \"data:application/octet-stream;base64," + base64(bin) + "\"";
			}
			buffer += "}";
			return "\"buffers\": [" + buffer + "], \"bufferViews\": [" + views + "], \"accessors\": [" + accessors + "]";
		}

		std::vector<byte> bin;

	  private:
		int add(const void *data, size_t size, int componentType, size_t count, const char *type)
		{
			while (bin.size() % 4)
			{
				bin.push_back(0);
			}

			const size_t offset = bin.size();
			const auto *bytes = static_cast<const byte *>(data);
			bin.insert(bin.end(), bytes, bytes + size);

			const int index = numAccessors++;
			views += std::string(index ? ", " : "") + "{\"buffer\": 0, \"byteOffset\": " + std::to_string(offset)
					 + ", \"byteLength\": " + std::to_string(size) + "}";
			accessors += std::string(index ? ", " : "") + "{\"bufferView\": " + std::to_string(index) + ", \"componentType\": "
						 + std::to_string(componentType) + ", \"count\": " + std::to_string(count) + ", \"type\": \"" + type + "\"}";
			return index;
		}

		std::string views, accessors;
		int numAccessors = 0;
	};

	/*! Triangle on a node that moves 2 units along x in one second, with a tag node */
	std::string staticGltf(bool embed = true, GltfBuffers *out = nullptr)
	{
		GltfBuffers buffers;
		int positions = buffers.floats({0, 0, 0, 1, 0, 0, 0, 1, 0}, "VEC3", 3);
		int normals = buffers.floats({0, 0, 1, 0, 0, 1, 0, 0, 1}, "VEC3", 3);
		int uvs = buffers.floats({0, 0, 1, 0, 0, 1}, "VEC2", 2);
		int indices = buffers.indices({0, 1, 2});
		int times = buffers.floats({0, 1}, "SCALAR", 1);
		int moves = buffers.floats({0, 0, 0, 2, 0, 0}, "VEC3", 3);

		std::string json
			= "{\"asset\": {\"version\": \"2.0\"}, \"scene\": 0, \"scenes\": [{\"nodes\": [0]}],"
			  "\"nodes\": [{\"name\": \"triangle\", \"mesh\": 0, \"children\": [1]}, {\"name\": \"tag_flash\", \"translation\": [0, 1, "
			  "0]}],"
			  "\"materials\": [{\"name\": \"metal\"}],"
			  "\"meshes\": [{\"name\": \"tri\", \"primitives\": [{\"attributes\": {\"POSITION\": "
			  + std::to_string(positions) + ", \"NORMAL\": " + std::to_string(normals) + ", \"TEXCOORD_0\": " + std::to_string(uvs)
			  + "}, \"indices\": " + std::to_string(indices) + ", \"material\": 0}]}],"
			  + "\"animations\": [{\"name\": \"move\", \"samplers\": [{\"input\": " + std::to_string(times)
			  + ", \"output\": " + std::to_string(moves)
			  + "}], \"channels\": [{\"sampler\": 0, \"target\": {\"node\": 0, \"path\": \"translation\"}}]}]," + buffers.json(embed) + "}";

		if (out)
		{
			*out = buffers;
		}
		return json;
	}

	/*! Two bones, the second one turns 90 degrees around y in one second */
	std::string skinnedGltf()
	{
		GltfBuffers buffers;
		int positions = buffers.floats({0, 0, 0, 2, 0, 0, 1, 1, 0}, "VEC3", 3);
		int joints = buffers.bytes({0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0}, "VEC4", 4);
		int weights = buffers.floats({1, 0, 0, 0, 1, 0, 0, 0, 0.5f, 0.5f, 0, 0}, "VEC4", 4);
		int indices = buffers.indices({0, 1, 2});
		// Column major inverse bind matrices: identity and translate(-1, 0, 0)
		int inverseBind
			= buffers.floats({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 1}, "MAT4", 16);
		int times = buffers.floats({0, 1}, "SCALAR", 1);
		int rotations = buffers.floats({0, 0, 0, 1, 0, 0.70710678f, 0, 0.70710678f}, "VEC4", 4);

		return "{\"asset\": {\"version\": \"2.0\"}, \"scene\": 0, \"scenes\": [{\"nodes\": [0, 2]}],"
			   "\"nodes\": [{\"name\": \"root\", \"children\": [1]}, {\"name\": \"arm\", \"translation\": [1, 0, 0]}, {\"name\": \"body\", "
			   "\"mesh\": 0, \"skin\": 0}],"
			   "\"skins\": [{\"joints\": [0, 1], \"inverseBindMatrices\": "
			   + std::to_string(inverseBind) + "}]," + "\"meshes\": [{\"name\": \"body\", \"primitives\": [{\"attributes\": {\"POSITION\": "
			   + std::to_string(positions) + ", \"JOINTS_0\": " + std::to_string(joints) + ", \"WEIGHTS_0\": " + std::to_string(weights)
			   + "}, \"indices\": " + std::to_string(indices) + "}]}],"
			   + "\"animations\": [{\"name\": \"bend\", \"samplers\": [{\"input\": " + std::to_string(times)
			   + ", \"output\": " + std::to_string(rotations)
			   + "}], \"channels\": [{\"sampler\": 0, \"target\": {\"node\": 1, \"path\": \"rotation\"}}]}]," + buffers.json() + "}";
	}

	/*!
	 * skinnedGltf under an "Armature" node, the way Blender writes an armature object: the bones and the mesh are its
	 * children, it sits 1 m up (glTF y) and moves 1 m further up in the animation
	 */
	std::string armatureNodeGltf()
	{
		GltfBuffers buffers;
		int positions = buffers.floats({0, 0, 0, 2, 0, 0, 1, 1, 0}, "VEC3", 3);
		int joints = buffers.bytes({0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0}, "VEC4", 4);
		int weights = buffers.floats({1, 0, 0, 0, 1, 0, 0, 0, 0.5f, 0.5f, 0, 0}, "VEC4", 4);
		int indices = buffers.indices({0, 1, 2});
		int inverseBind
			= buffers.floats({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 1}, "MAT4", 16);
		int times = buffers.floats({0, 1}, "SCALAR", 1);
		int rotations = buffers.floats({0, 0, 0, 1, 0, 0.70710678f, 0, 0.70710678f}, "VEC4", 4);
		int lifts = buffers.floats({0, 1, 0, 0, 2, 0}, "VEC3", 3);

		return "{\"asset\": {\"version\": \"2.0\"}, \"scene\": 0, \"scenes\": [{\"nodes\": [3]}],"
			   "\"nodes\": [{\"name\": \"root\", \"children\": [1]}, {\"name\": \"arm\", \"translation\": [1, 0, 0]}, {\"name\": \"body\", "
			   "\"mesh\": 0, \"skin\": 0}, {\"name\": \"Armature\", \"translation\": [0, 1, 0], \"children\": [0, 2]}],"
			   "\"skins\": [{\"joints\": [0, 1], \"inverseBindMatrices\": "
			   + std::to_string(inverseBind) + "}]," + "\"meshes\": [{\"name\": \"body\", \"primitives\": [{\"attributes\": {\"POSITION\": "
			   + std::to_string(positions) + ", \"JOINTS_0\": " + std::to_string(joints) + ", \"WEIGHTS_0\": " + std::to_string(weights)
			   + "}, \"indices\": " + std::to_string(indices) + "}]}],"
			   + "\"animations\": [{\"name\": \"bend\", \"samplers\": [{\"input\": " + std::to_string(times) + ", \"output\": "
			   + std::to_string(rotations) + "}, {\"input\": " + std::to_string(times) + ", \"output\": " + std::to_string(lifts)
			   + "}], \"channels\": [{\"sampler\": 0, \"target\": {\"node\": 1, \"path\": \"rotation\"}}, {\"sampler\": 1, "
				 "\"target\": {\"node\": 3, \"path\": \"translation\"}}]}],"
			   + buffers.json() + "}";
	}

	/*!
	 * The two bones of skinnedGltf with three tag nodes on the arm: tag_weapon is an empty (no skin joint, turned 90
	 * degrees around y), tag_bone a bone of the skin and tag_moving an empty with its own animation
	 */
	std::string skinnedTagsGltf()
	{
		GltfBuffers buffers;
		int positions = buffers.floats({0, 0, 0, 2, 0, 0, 1, 1, 0}, "VEC3", 3);
		int joints = buffers.bytes({0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0}, "VEC4", 4);
		int weights = buffers.floats({1, 0, 0, 0, 1, 0, 0, 0, 0.5f, 0.5f, 0, 0}, "VEC4", 4);
		int indices = buffers.indices({0, 1, 2});
		// Column major inverse bind matrices: identity, translate(-1, 0, 0) and translate(-1, -1, 0)
		int inverseBind = buffers.floats({1, 0, 0, 0, 0,  1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0,  1,  0, 0,
										  0, 0, 1, 0, -1, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1},
										 "MAT4", 16);
		int times = buffers.floats({0, 1}, "SCALAR", 1);
		int rotations = buffers.floats({0, 0, 0, 1, 0, 0.70710678f, 0, 0.70710678f}, "VEC4", 4);
		int moves = buffers.floats({0, 0, 1, 0, 0, 2}, "VEC3", 3);

		return "{\"asset\": {\"version\": \"2.0\"}, \"scene\": 0, \"scenes\": [{\"nodes\": [0, 2]}],"
			   "\"nodes\": [{\"name\": \"root\", \"children\": [1]}, {\"name\": \"arm\", \"translation\": [1, 0, 0], \"children\": [3, "
			   "4, 5]}, {\"name\": \"body\", \"mesh\": 0, \"skin\": 0},"
			   "{\"name\": \"tag_weapon\", \"translation\": [0.5, 0, 0], \"rotation\": [0, 0.70710678, 0, 0.70710678]},"
			   "{\"name\": \"tag_bone\", \"translation\": [0, 1, 0]}, {\"name\": \"tag_moving\", \"translation\": [0, 0, 1]}],"
			   "\"skins\": [{\"joints\": [0, 1, 4], \"inverseBindMatrices\": "
			   + std::to_string(inverseBind) + "}]," + "\"meshes\": [{\"name\": \"body\", \"primitives\": [{\"attributes\": {\"POSITION\": "
			   + std::to_string(positions) + ", \"JOINTS_0\": " + std::to_string(joints) + ", \"WEIGHTS_0\": " + std::to_string(weights)
			   + "}, \"indices\": " + std::to_string(indices) + "}]}],"
			   + "\"animations\": [{\"name\": \"bend\", \"samplers\": [{\"input\": " + std::to_string(times) + ", \"output\": "
			   + std::to_string(rotations) + "}, {\"input\": " + std::to_string(times) + ", \"output\": " + std::to_string(moves)
			   + "}], \"channels\": [{\"sampler\": 0, \"target\": {\"node\": 1, \"path\": \"rotation\"}}, {\"sampler\": 1, "
				 "\"target\": {\"node\": 5, \"path\": \"translation\"}}]}],"
			   + buffers.json() + "}";
	}

	/*!
	 * ASCII FBX (Z-up) with the bones root and arm (at x = 1, bound with a skin) and three tag nodes on the arm:
	 * tag_weapon an empty (Null) at x + 0.5 turned 90 degrees around z, tag_bone a LimbNode outside the skin and
	 * tag_moving an empty moving up on the arm. The arm turns from 0 to 90 degrees around z in one second; its default
	 * pose (Lcl Rotation) is turned 45 degrees, away from the skin's bind pose.
	 */
	std::string skinnedTagsFbx()
	{
		const std::string second = "46186158000";
		auto model = [](int id, const std::string &name, const std::string &type, const std::string &properties) {
			return "\tModel: " + std::to_string(id) + ", \"Model::" + name + "\", \"" + type
				   + "\" {\n\t\tVersion: 232\n\t\tProperties70:  {\n" + properties + "\t\t}\n\t}\n";
		};
		auto vector = [](const std::string &name, double x, double y, double z) {
			return "\t\t\tP: \"" + name + "\", \"" + (name == "Lcl Translation" ? "Lcl Translation" : "Lcl Rotation") + "\", \"\", \"A\","
				   + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + "\n";
		};
		auto curve = [&](int id, double from, double to) {
			return "\tAnimationCurve: " + std::to_string(id) + ", \"AnimCurve::\", \"\" {\n\t\tDefault: " + std::to_string(from)
				   + "\n\t\tKeyVer: 4008\n\t\tKeyTime: *2 {\n\t\t\ta: 0," + second
				   + "\n\t\t}\n\t\tKeyValueFloat: *2 {\n\t\t\ta: " + std::to_string(from) + "," + std::to_string(to)
				   + "\n\t\t}\n\t\tKeyAttrFlags: *1 {\n\t\t\ta: 24840\n\t\t}\n\t\tKeyAttrDataFloat: *4 {\n\t\t\ta: 0,0,255790911,0\n\t\t}\n"
					 "\t\tKeyAttrRefCount: *1 {\n\t\t\ta: 2\n\t\t}\n\t}\n";
		};
		auto curveNode = [](int id, const std::string &name, double x, double y, double z) {
			return "\tAnimationCurveNode: " + std::to_string(id) + ", \"AnimCurveNode::" + name
				   + "\", \"\" {\n\t\tProperties70:  {\n\t\t\tP: \"d|X\", \"Number\", \"\", \"A\"," + std::to_string(x)
				   + "\n\t\t\tP: \"d|Y\", \"Number\", \"\", \"A\"," + std::to_string(y) + "\n\t\t\tP: \"d|Z\", \"Number\", \"\", \"A\","
				   + std::to_string(z) + "\n\t\t}\n\t}\n";
		};
		auto cluster
			= [](int id, const std::string &indexes, const std::string &weights, const std::string &transform, const std::string &link) {
				  return "\tDeformer: " + std::to_string(id)
						 + ", \"SubDeformer::\", \"Cluster\" {\n\t\tVersion: 100\n\t\tIndexes: *2 {\n\t\t\ta: " + indexes
						 + "\n\t\t}\n\t\tWeights: *2 {\n\t\t\ta: " + weights + "\n\t\t}\n\t\tTransform: *16 {\n\t\t\ta: " + transform
						 + "\n\t\t}\n\t\tTransformLink: *16 {\n\t\t\ta: " + link + "\n\t\t}\n\t}\n";
			  };

		std::string text = "; FBX 7.4.0 project file\n"
						   "FBXHeaderExtension:  {\n\tFBXHeaderVersion: 1003\n\tFBXVersion: 7400\n}\n"
						   "GlobalSettings:  {\n\tVersion: 1000\n\tProperties70:  {\n"
						   "\t\tP: \"UpAxis\", \"int\", \"Integer\", \"\",2\n\t\tP: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
						   "\t\tP: \"FrontAxis\", \"int\", \"Integer\", \"\",1\n\t\tP: \"FrontAxisSign\", \"int\", \"Integer\", \"\",-1\n"
						   "\t\tP: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n\t\tP: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
						   "\t\tP: \"UnitScaleFactor\", \"double\", \"Number\", \"\",1\n\t\tP: \"TimeMode\", \"enum\", \"\", \"\",11\n"
						   "\t}\n}\n\nObjects:  {\n";
		// Triangle: vertex 0 on the root, 1 on the arm, 2 on both
		text += "\tGeometry: 100, \"Geometry::body\", \"Mesh\" {\n\t\tVertices: *9 {\n\t\t\ta: 0,0,0,2,0,0,1,1,0\n\t\t}\n"
				"\t\tPolygonVertexIndex: *3 {\n\t\t\ta: 0,1,-3\n\t\t}\n\t\tGeometryVersion: 124\n\t}\n";
		text += model(101, "body", "Mesh", "");
		text += "\tNodeAttribute: 110, \"NodeAttribute::\", \"LimbNode\" {\n\t\tTypeFlags: \"Skeleton\"\n\t}\n";
		text += "\tNodeAttribute: 111, \"NodeAttribute::\", \"LimbNode\" {\n\t\tTypeFlags: \"Skeleton\"\n\t}\n";
		text += "\tNodeAttribute: 112, \"NodeAttribute::\", \"LimbNode\" {\n\t\tTypeFlags: \"Skeleton\"\n\t}\n";
		text += "\tNodeAttribute: 113, \"NodeAttribute::\", \"Null\" {\n\t\tTypeFlags: \"Null\"\n\t}\n";
		text += "\tNodeAttribute: 114, \"NodeAttribute::\", \"Null\" {\n\t\tTypeFlags: \"Null\"\n\t}\n";
		text += model(120, "root", "LimbNode", "");
		text += model(121, "arm", "LimbNode", vector("Lcl Translation", 1, 0, 0) + vector("Lcl Rotation", 0, 0, 45));
		text += model(122, "tag_bone", "LimbNode", vector("Lcl Translation", 0, 1, 0));
		text += model(123, "tag_weapon", "Null", vector("Lcl Translation", 0.5, 0, 0) + vector("Lcl Rotation", 0, 0, 90));
		text += model(124, "tag_moving", "Null", vector("Lcl Translation", 0, 0, 1));
		text += "\tDeformer: 130, \"Deformer::\", \"Skin\" {\n\t\tVersion: 101\n\t}\n";
		const std::string identity = "1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1";
		text += cluster(131, "0,2", "1,0.5", identity, identity);
		text += cluster(132, "1,2", "1,0.5", "1,0,0,0,0,1,0,0,0,0,1,0,-1,0,0,1", "1,0,0,0,0,1,0,0,0,0,1,0,1,0,0,1");
		text += "\tAnimationStack: 140, \"AnimStack::bend\", \"\" {\n\t\tProperties70:  {\n"
				"\t\t\tP: \"LocalStart\", \"KTime\", \"Time\", \"\",0\n\t\t\tP: \"LocalStop\", \"KTime\", \"Time\", \"\","
				+ second + "\n\t\t}\n\t}\n";
		text += "\tAnimationLayer: 141, \"AnimLayer::BaseLayer\", \"\" {\n\t}\n";
		text += curveNode(142, "R", 0, 0, 0) + curve(143, 0, 90);
		text += curveNode(144, "T", 0, 0, 1) + curve(145, 1, 2);
		text += "}\n\nConnections:  {\n"
				"\tC: \"OO\",101,0\n\tC: \"OO\",100,101\n\tC: \"OO\",120,0\n\tC: \"OO\",121,120\n\tC: \"OO\",122,121\n"
				"\tC: \"OO\",123,121\n\tC: \"OO\",124,121\n\tC: \"OO\",110,120\n\tC: \"OO\",111,121\n\tC: \"OO\",112,122\n"
				"\tC: \"OO\",113,123\n\tC: \"OO\",114,124\n\tC: \"OO\",130,100\n\tC: \"OO\",131,130\n\tC: \"OO\",132,130\n"
				"\tC: \"OO\",120,131\n\tC: \"OO\",121,132\n\tC: \"OO\",141,140\n\tC: \"OO\",142,141\n\tC: \"OO\",144,141\n"
				"\tC: \"OP\",142,121, \"Lcl Rotation\"\n\tC: \"OP\",143,142, \"d|Z\"\n"
				"\tC: \"OP\",144,124, \"Lcl Translation\"\n\tC: \"OP\",145,144, \"d|Z\"\n}\n";
		return text;
	}

	std::vector<byte> glb(const std::string &json, const std::vector<byte> &bin)
	{
		std::string paddedJson = json;
		while (paddedJson.size() % 4)
		{
			paddedJson += ' ';
		}
		std::vector<byte> paddedBin = bin;
		while (paddedBin.size() % 4)
		{
			paddedBin.push_back(0);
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
		put32(uint32_t(12 + 8 + paddedJson.size() + 8 + paddedBin.size()));
		put32(uint32_t(paddedJson.size()));
		put32(0x4E4F534Au); // JSON
		out.insert(out.end(), paddedJson.begin(), paddedJson.end());
		put32(uint32_t(paddedBin.size()));
		put32(0x004E4942u); // BIN
		out.insert(out.end(), paddedBin.begin(), paddedBin.end());
		return out;
	}
}

TEST(ImportFBXTest, staticCube)
{
	mt::io::MTPath data("data");
	auto model = load<morph::MorphModel>(data.loadFile("models/fbx/cube.fbx"));
	ASSERT_TRUE(model);

	ASSERT_EQ(model->name, "cube");
	ASSERT_EQ(model->numFrames(), 1);
	ASSERT_EQ(model->meshes.size(), 1);
	ASSERT_EQ(model->meshes[0].name, "Cube");
	ASSERT_EQ(model->meshes[0].numVertices(), 24);
	ASSERT_EQ(model->meshes[0].tris.size(), 12);

	// The coordinates are kept as they are: the cube is 2 units wide
	expectVec(model->frames[0].bounds.min, {-1, -1, -1});
	expectVec(model->frames[0].bounds.max, {1, 1, 1});

	// The triangles are turned to the idTech winding: calculated normals match the file normals
	std::vector<glm::vec3> stored;
	for (const auto &vert : model->meshes[0].frames[0])
	{
		stored.push_back(vert.normal);
	}
	calculateNormals(*model);
	for (size_t v = 0; v < stored.size(); v++)
	{
		ASSERT_GT(glm::dot(stored[v], model->meshes[0].frames[0][v].normal), 0.99f);
	}
}

TEST(ImportFBXTest, animationThatMovesNothing)
{
	// The cone has a 24 frame take that does not move the mesh, it is loaded as a single frame
	mt::io::MTPath data("data");
	auto model = load<morph::MorphModel>(data.loadFile("models/fbx/cone.fbx"));
	ASSERT_TRUE(model);
	ASSERT_EQ(model->numFrames(), 1);
	ASSERT_TRUE(model->animations.empty());
	ASSERT_NO_THROW(model->validate());
}

TEST(ImportFBXTest, skinnedBindPoseLikeFrames)
{
	// The checks of the glTF bind pose fix for FBX: the Y-up file converted by ufbx keeps the bind pose, the bones and the
	// animation in one space (vertices from the bones and weights = the stored bind vertices), and the bind pose is the
	// IQM version of the model exactly (by nearest vertex, the vertex order differs)
	mt::io::MTPath data("data");
	auto fbx = load<skeletal::SkeletalModel>(data.loadFile("models/fbx/mrfixit.fbx"));
	auto iqm = load<skeletal::SkeletalModel>(data.loadFile("models/iqm/mrfixit.iqm"));
	ASSERT_TRUE(fbx && iqm);

	for (const auto &mesh : fbx->meshes)
	{
		for (const auto &vert : mesh.vertices)
		{
			ASSERT_LT(glm::distance(vert.pos, skeletal::posedVertex(*fbx, mesh, vert, FRAME_BIND_POSE)), 1e-4f);
		}
	}

	PoseOptions bind;
	bind.bindPose = true;
	const auto a = poseModel(*fbx, bind), b = poseModel(*iqm, bind);
	for (const auto &meshB : b.meshes)
	{
		auto meshA = std::find_if(a.meshes.begin(), a.meshes.end(), [&](const PosedMesh &m) { return m.name == meshB.name; });
		ASSERT_NE(meshA, a.meshes.end());
		for (size_t v = 0; v < meshB.positions.size(); v += 7)
		{
			float nearest = std::numeric_limits<float>::max();
			for (const auto &p : meshA->positions)
			{
				nearest = std::min(nearest, glm::distance(p, meshB.positions[v]));
			}
			ASSERT_LT(nearest, 1e-3f) << meshB.name << " vertex " << v;
		}
	}

	// The bones are at the IQM bones' places (their axes differ by a constant 90 degrees around their own Z, a bone
	// axis convention of the two exporters, not the Y-up conversion, which turns around X)
	for (const auto &bone : fbx->joints)
	{
		for (const auto &other : iqm->joints)
		{
			if (bone.name == other.name)
			{
				EXPECT_LT(glm::distance(bone.location, other.location), 1e-3f) << bone.name;
				const glm::quat offset = glm::inverse(glm::normalize(other.rotation)) * glm::normalize(bone.rotation);
				EXPECT_NEAR(std::abs(glm::dot(glm::axis(offset), glm::vec3(0, 0, 1))), 1.0f, 1e-3f) << bone.name;
			}
		}
	}
}

TEST(ImportFBXTest, skinnedMatchesIQM)
{
	mt::io::MTPath data("data");
	auto fbx = load<skeletal::SkeletalModel>(data.loadFile("models/fbx/mrfixit.fbx"));
	auto iqm = load<skeletal::SkeletalModel>(data.loadFile("models/iqm/mrfixit.iqm"));
	ASSERT_TRUE(fbx && iqm);

	ASSERT_TRUE(fbx->hasBindPose);
	ASSERT_EQ(fbx->currentFrame, FRAME_BIND_POSE);
	ASSERT_EQ(fbx->joints.size(), 76); // the IQM bones and mrfixit_amt, a LimbNode in the file (no weights)
	ASSERT_EQ(fbx->numFrames(), 352);
	ASSERT_EQ(fbx->bounds.size(), 352);
	ASSERT_EQ(fbx->animations.size(), 2);
	ASSERT_EQ(fbx->animations[1].name, "idle");
	ASSERT_EQ(fbx->animations[1].startFrame, 251);
	ASSERT_EQ(fbx->animations[1].numFrames, 101);
	ASSERT_EQ(fbx->animations[1].fps, 24);

	// Same meshes, same size and orientation as the IQM version of the model
	for (const auto &mesh : iqm->meshes)
	{
		auto found = std::find_if(fbx->meshes.begin(), fbx->meshes.end(), [&](const skeletal::Mesh &m) { return m.name == mesh.name; });
		ASSERT_NE(found, fbx->meshes.end()) << mesh.name;
		ASSERT_EQ(found->vertices.size(), mesh.vertices.size());
		ASSERT_EQ(found->tris.size(), mesh.tris.size());
	}
	ASSERT_EQ(fbx->meshes[0].materialName, "textures/Head.tga.png");

	Bounds a = bindBounds(*fbx), b = bindBounds(*iqm);
	expectVec(a.min, b.min, 0.05f);
	expectVec(a.max, b.max, 0.05f);

	// The weights agree on the animated vertex positions
	double spread = 0;
	int count = 0;
	for (const auto &mesh : fbx->meshes)
	{
		for (const auto &vert : mesh.vertices)
		{
			glm::vec3 pos = skeletal::posedVertex(*fbx, mesh, vert, 300);
			for (int i = 0; i < vert.weightCount; i++)
			{
				const auto &weight = mesh.weights[vert.startWeight + i];
				const auto &joint = fbx->joints[weight.jointId].frames[300];
				spread += glm::distance(joint.location + joint.rotation * weight.pos, pos);
				count++;
			}
		}
	}
	ASSERT_LT(spread / count, 0.05);
}

TEST(ImportFBXTest, emptyTagBecomesBoneTag)
{
	auto model = load<skeletal::SkeletalModel>(textFile("tags.fbx", skinnedTagsFbx()));
	ASSERT_TRUE(model);

	auto jointIndex = [&](const std::string &name) {
		for (size_t i = 0; i < model->joints.size(); i++)
		{
			if (model->joints[i].name == name)
			{
				return int(i);
			}
		}
		return -1;
	};

	ASSERT_EQ(model->numFrames(), 25);
	ASSERT_EQ(jointIndex("tag_weapon"), -1);
	ASSERT_EQ(model->tags.size(), 1);
	const auto &tag = model->tags[0];
	EXPECT_EQ(tag.name, "tag_weapon");
	ASSERT_EQ(tag.parentBone, jointIndex("arm"));
	// Its place on the arm, not on the arm of the default pose (which is turned 45 degrees from the bind pose)
	expectVec(tag.location, {0.5f, 0, 0}, 1e-3f);
	EXPECT_GT(std::abs(glm::dot(tag.rotation, glm::angleAxis(glm::radians(90.0f), glm::vec3{0, 0, 1}))), 0.9999f);

	// A LimbNode named tag_ stays a joint used as a tag, and so does an empty that moves on its bone
	ASSERT_GE(jointIndex("tag_bone"), 0);
	EXPECT_TRUE(model->joints[size_t(jointIndex("tag_bone"))].asTag);
	ASSERT_GE(jointIndex("tag_moving"), 0);
	EXPECT_TRUE(model->joints[size_t(jointIndex("tag_moving"))].asTag);

	// The tag follows the arm: turned 90 degrees around z at the end, the tag is at (1, 0.5, 0)
	PoseOptions options;
	options.frame = 24;
	options.nextFrame = 24;
	const auto posed = poseModel(*model, options);
	auto found = std::find_if(posed.tags.begin(), posed.tags.end(), [](const PosedTag &t) { return t.name == "tag_weapon"; });
	ASSERT_NE(found, posed.tags.end());
	expectVec(found->point.location, {1, 0.5f, 0}, 1e-3f);
}

TEST(ImportFBXTest, errors)
{
	ASSERT_THROW(loadFBX(textFile("broken.fbx", "this is not an fbx file")), mt_exception);
	ASSERT_THROW(loadFBX(nullptr), mt_exception);
}

TEST(ImportOBJTest, quad)
{
	auto model = load<morph::MorphModel>(textFile("quad.obj", "o quad\n"
															  "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n"
															  "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
															  "vn 0 0 1\n"
															  "usemtl wood\n"
															  "f 1/1/1 2/2/1 3/3/1 4/4/1\n"));
	ASSERT_TRUE(model);

	ASSERT_EQ(model->name, "quad");
	ASSERT_EQ(model->meshes.size(), 1);
	const auto &mesh = model->meshes[0];
	ASSERT_EQ(mesh.name, "quad");
	ASSERT_EQ(mesh.materialName, "wood");
	ASSERT_EQ(mesh.numVertices(), 4);
	ASSERT_EQ(mesh.tris.size(), 2);

	// OBJ coordinates are used as they are
	expectVec(model->frames[0].bounds.min, {0, 0, 0});
	expectVec(model->frames[0].bounds.max, {1, 1, 0});

	for (size_t v = 0; v < mesh.numVertices(); v++)
	{
		const auto &vert = mesh.frames[0][v];
		expectVec(vert.normal, {0, 0, 1});
		// The texture origin moves from the bottom to the top
		ASSERT_NEAR(mesh.texCoords[v].y, 1.0f - vert.pos.y, 1e-5f);
	}

	auto copy = *model;
	calculateNormals(copy);
	expectVec(copy.meshes[0].frames[0][0].normal, {0, 0, 1});
}

TEST(ImportOBJTest, errors)
{
	ASSERT_THROW(loadOBJ(textFile("empty.obj", "# nothing here\n")), mt_exception);
}

TEST(ImportGLTFTest, staticAnimated)
{
	auto model = load<morph::MorphModel>(textFile("triangle.gltf", staticGltf()));
	ASSERT_TRUE(model);

	ASSERT_EQ(model->name, "triangle");
	ASSERT_EQ(model->numFrames(), 25); // one second at 24 fps
	ASSERT_EQ(model->animations.size(), 1);
	ASSERT_EQ(model->animations[0].name, "move");
	ASSERT_EQ(model->animations[0].numFrames, 25);

	const auto &mesh = model->meshes[0];
	ASSERT_EQ(mesh.name, "tri");
	ASSERT_EQ(mesh.materialName, "metal");

	// Y-up to Z-up and meters to game units: glTF (0, 1, 0) is (0, 0, 1 m), and the winding is turned to clockwise
	expectVec(mesh.frames[0][2].pos, glm::vec3{0, 0, 1} * UNITS_PER_METER);
	ASSERT_EQ(mesh.tris[0], glm::ivec3(0, 2, 1));
	expectVec(mesh.frames[0][0].normal, {0, -1, 0});
	auto copy = *model;
	calculateNormals(copy);
	expectVec(copy.meshes[0].frames[0][0].normal, {0, -1, 0});

	// glTF has the texture origin at the top like the game
	ASSERT_EQ(mesh.texCoords[2], glm::vec2(0, 1));

	// The node moves along x
	expectVec(mesh.frames[12][1].pos, glm::vec3{2, 0, 0} * UNITS_PER_METER, 1e-3f);
	expectVec(mesh.frames[24][1].pos, glm::vec3{3, 0, 0} * UNITS_PER_METER, 1e-3f);

	ASSERT_EQ(model->tags.size(), 1);
	ASSERT_EQ(model->tags[0].name, "tag_flash");
	expectVec(model->tags[0].frames[0].location, glm::vec3{0, 0, 1} * UNITS_PER_METER, 1e-3f);
	expectVec(model->tags[0].frames[24].location, glm::vec3{2, 0, 1} * UNITS_PER_METER, 1e-3f);
}

TEST(ImportGLTFTest, skinned)
{
	auto model = load<skeletal::SkeletalModel>(textFile("arm.gltf", skinnedGltf()));
	ASSERT_TRUE(model);

	ASSERT_TRUE(model->hasBindPose);
	ASSERT_EQ(model->joints.size(), 2);
	ASSERT_EQ(model->joints[0].name, "root");
	ASSERT_EQ(model->joints[1].name, "arm");
	ASSERT_EQ(model->joints[1].parentId, 0);
	ASSERT_EQ(model->numFrames(), 25);

	const auto &mesh = model->meshes[0];
	ASSERT_EQ(mesh.vertices.size(), 3);
	ASSERT_EQ(mesh.vertices[2].weightCount, 2);

	// Bind pose: the arm bone is at x = 1
	expectVec(model->joints[1].location, glm::vec3{1, 0, 0} * UNITS_PER_METER, 1e-3f);
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[1], FRAME_BIND_POSE), glm::vec3{2, 0, 0} * UNITS_PER_METER, 1e-3f);
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[1], 0), glm::vec3{2, 0, 0} * UNITS_PER_METER, 1e-3f);

	// After turning 90 degrees around the glTF y axis the vertex is at glTF (1, 0, -1), which is (1, 1, 0) in Z-up
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[1], 24), glm::vec3{1, 1, 0} * UNITS_PER_METER, 1e-3f);
	// The root bound vertex does not move
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[0], 24), {0, 0, 0});
}

TEST(ImportGLTFTest, armatureNodeIsNoBone)
{
	auto model = load<skeletal::SkeletalModel>(textFile("armature.gltf", armatureNodeGltf()));
	ASSERT_TRUE(model);

	// only the skin's bones; the armature node's place and motion are in them
	ASSERT_EQ(model->joints.size(), 2);
	EXPECT_EQ(model->joints[0].name, "root");
	EXPECT_EQ(model->joints[0].parentId, -1);
	EXPECT_EQ(model->joints[1].name, "arm");
	EXPECT_EQ(model->joints[1].parentId, 0);
	expectVec(model->joints[0].location, glm::vec3{0, 0, 1} * UNITS_PER_METER, 1e-3f);
	expectVec(model->joints[1].location, glm::vec3{1, 0, 1} * UNITS_PER_METER, 1e-3f);

	const auto &mesh = model->meshes[0];
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[1], FRAME_BIND_POSE), glm::vec3{2, 0, 1} * UNITS_PER_METER, 1e-3f);
	// the arm turned 90 degrees and the armature 1 m further up
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[1], 24), glm::vec3{1, 1, 2} * UNITS_PER_METER, 1e-3f);
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[0], 24), glm::vec3{0, 0, 2} * UNITS_PER_METER, 1e-3f);
}

TEST(ImportGLTFTest, emptyTagBecomesBoneTag)
{
	auto model = load<skeletal::SkeletalModel>(textFile("tags.gltf", skinnedTagsGltf()));
	ASSERT_TRUE(model);

	auto jointIndex = [&](const skeletal::SkeletalModel &m, const std::string &name) {
		for (size_t i = 0; i < m.joints.size(); i++)
		{
			if (m.joints[i].name == name)
			{
				return int(i);
			}
		}
		return -1;
	};

	// The empty is a bone tag on the arm, no joint
	ASSERT_EQ(jointIndex(*model, "tag_weapon"), -1);
	ASSERT_EQ(model->tags.size(), 1);
	const auto &tag = model->tags[0];
	EXPECT_EQ(tag.name, "tag_weapon");
	ASSERT_EQ(tag.parentBone, jointIndex(*model, "arm"));
	expectVec(tag.location, glm::vec3{0.5f, 0, 0} * UNITS_PER_METER, 1e-3f);
	// 90 degrees around the glTF y axis is 90 degrees around z in Z-up
	EXPECT_GT(std::abs(glm::dot(tag.rotation, glm::angleAxis(glm::radians(90.0f), glm::vec3{0, 0, 1}))), 0.9999f);

	// A tag_ bone of the skin stays a joint used as a tag, and so does an empty that moves on its bone
	ASSERT_GE(jointIndex(*model, "tag_bone"), 0);
	EXPECT_TRUE(model->joints[size_t(jointIndex(*model, "tag_bone"))].asTag);
	ASSERT_GE(jointIndex(*model, "tag_moving"), 0);
	EXPECT_TRUE(model->joints[size_t(jointIndex(*model, "tag_moving"))].asTag);
	ASSERT_EQ(model->joints.size(), 4);

	// Baking turns the tag bones into bone tags on the arm, the way they were handled before
	{
		auto baked = *model;
		EXPECT_EQ(skeletal::bakeTags(baked), 2);
		ASSERT_EQ(baked.joints.size(), 2);
		ASSERT_EQ(baked.tags.size(), 3);
		auto bakedTag = std::find_if(baked.tags.begin(), baked.tags.end(), [](const skeletal::BoneTag &t) { return t.name == "tag_bone"; });
		ASSERT_NE(bakedTag, baked.tags.end());
		EXPECT_EQ(bakedTag->parentBone, jointIndex(baked, "arm"));
		expectVec(bakedTag->location, glm::vec3{0, 0, 1} * UNITS_PER_METER, 1e-3f);
	}

	// The tag follows the arm: turned 90 degrees around z at the end, the tag is at (1, 0.5, 0)
	PoseOptions options;
	options.frame = 24;
	options.nextFrame = 24;
	const auto posed = poseModel(*model, options);
	auto found = std::find_if(posed.tags.begin(), posed.tags.end(), [](const PosedTag &t) { return t.name == "tag_weapon"; });
	ASSERT_NE(found, posed.tags.end());
	expectVec(found->point.location, glm::vec3{1, 0.5f, 0} * UNITS_PER_METER, 1e-2f);

	// The glTF writer puts bone tags on nodes outside the skin, so they come back as bone tags
	GltfPart part;
	part.model = model.get();
	part.name = "tags";
	auto again = load<skeletal::SkeletalModel>(memoryFile("tags.glb", encodeGLTF({part}, GltfOptions{})));
	ASSERT_TRUE(again);
	ASSERT_EQ(jointIndex(*again, "tag_weapon"), -1);
	ASSERT_EQ(again->tags.size(), 1);
	EXPECT_EQ(again->tags[0].parentBone, jointIndex(*again, "arm"));
	expectVec(again->tags[0].location, tag.location, 1e-2f);
	EXPECT_GT(std::abs(glm::dot(again->tags[0].rotation, tag.rotation)), 0.9999f);
}

TEST(ImportGLTFTest, binary)
{
	GltfBuffers buffers;
	std::string json = staticGltf(false, &buffers);
	auto model = load<morph::MorphModel>(memoryFile("triangle.glb", glb(json, buffers.bin)));
	ASSERT_TRUE(model);
	ASSERT_EQ(model->numFrames(), 25);
	expectVec(model->meshes[0].frames[24][1].pos, glm::vec3{3, 0, 0} * UNITS_PER_METER, 1e-3f);

	// From the disk, the terminating null byte of the read file is not part of the GLB
	std::filesystem::create_directories("tmp/gltf");
	auto data = glb(json, buffers.bin);
	{
		std::ofstream out("tmp/gltf/triangle.glb", std::ios::binary);
		out.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
	}
	mt::io::FileSystem disk;
	auto file = disk.loadFile(std::filesystem::absolute("tmp/gltf/triangle.glb").string());
	ASSERT_TRUE(file);
	EXPECT_EQ(file->len, data.size());
	EXPECT_NO_THROW(std::unique_ptr<Model>(mt::model::io::loadModel(file)));
	std::filesystem::remove_all("tmp");
}

TEST(ImportGLTFTest, errors)
{
	// External buffers are not read
	std::string json = staticGltf(false);
	auto external = json;
	auto pos = external.find("\"buffers\": [{\"byteLength\": ");
	ASSERT_NE(pos, std::string::npos);
	external.insert(external.find('}', pos), ", \"uri\": \"triangle.bin\"");
	try
	{
		loadGLTF(textFile("external.gltf", external));
		FAIL() << "expected an exception";
	}
	catch (const mt_exception &ex)
	{
		ASSERT_NE(std::string(ex.what()).find("External files are not supported"), std::string::npos) << ex.what();
	}

	ASSERT_THROW(loadGLTF(textFile("broken.gltf", "{ not json")), mt_exception);
	ASSERT_THROW(loadGLTF(textFile("empty.gltf", "{\"asset\": {\"version\": \"2.0\"}}")), mt_exception);

	// Accessor pointing outside its buffer
	auto broken = staticGltf();
	auto count = broken.find("\"count\": 3");
	ASSERT_NE(count, std::string::npos);
	broken.replace(count, 10, "\"count\": 300");
	ASSERT_THROW(loadGLTF(textFile("broken.gltf", broken)), mt_exception);
}

TEST(SceneImportTest, tagNames)
{
	ASSERT_TRUE(import::isTagName("tag_head"));
	ASSERT_TRUE(import::isTagName("TAG_Weapon"));
	ASSERT_FALSE(import::isTagName("tag"));
	ASSERT_FALSE(import::isTagName("head_tag"));
}

TEST(ImportFBXTest, armatureNullIsNoBone)
{
	// Blender writes the armature object as a Null above the bones: it is no bone, its place is in the bone
	mt::io::MTPath data("data");
	auto model = load<skeletal::SkeletalModel>(data.loadFile("models/fbx/skinned_cube.fbx"));
	ASSERT_TRUE(model);
	ASSERT_EQ(model->joints.size(), 1);
	EXPECT_EQ(model->joints[0].name, "Bone");
	EXPECT_EQ(model->joints[0].parentId, -1);
	expectVec(model->joints[0].location, {0, 0, 3}, 1e-4f);
	const auto &mesh = model->meshes[0];
	for (const auto &vertex : mesh.vertices)
	{
		const glm::vec3 posed = skeletal::posedVertex(*model, mesh, vertex, FRAME_BIND_POSE);
		EXPECT_NEAR(std::abs(posed.x), 1.0f, 1e-4f);
		EXPECT_NEAR(std::abs(posed.y), 1.0f, 1e-4f);
		EXPECT_NEAR(std::abs(posed.z), 1.0f, 1e-4f);
	}
}

namespace {
	/*! one node, frame f at x = value[f] */
	import::Scene lineScene(const std::vector<float> &values)
	{
		import::Scene scene{};
		scene.skinned = true;
		import::Node node{};
		node.name = "bone";
		for (float x : values)
		{
			node.frames.push_back(glm::translate(glm::mat4(1.0f), glm::vec3{x, 0, 0}));
		}
		scene.nodes.push_back(node);
		scene.numFrames = int(values.size());
		return scene;
	}

	float xAt(const import::Scene &scene, int frame)
	{
		return scene.nodes[0].frames[size_t(frame)][3][0];
	}
}

TEST(ImportLayout, placesSharesAndAppends)
{
	// A: 3 frames for 2..4; B the same poses as A's last two, for 3..4 (shared, like HD_LEFT and HD_IDLE3); C other poses
	// for 4..5 (taken: goes to the end); D edited to 2 frames where 3 are expected (goes to the end); E no place
	auto scene = lineScene({1, 2, 3, 2, 3, 7, 8, 5, 6, 9});
	scene.animations = {{"A", 0, 3, 10, false, 2, 3},
						{"B", 3, 2, 10, false, 3, 2},
						{"C", 5, 2, 10, false, 4, 2},
						{"D", 7, 2, 10, false, 8, 3},
						{"E", 9, 1, 10}};
	import::layoutFrames(scene);

	ASSERT_EQ(scene.numFrames, 5 + 2 + 2 + 1);
	EXPECT_EQ(scene.animations[0].startFrame, 2);
	EXPECT_EQ(scene.animations[1].startFrame, 3);
	EXPECT_EQ(scene.animations[2].startFrame, 5);
	EXPECT_EQ(scene.animations[3].startFrame, 7);
	EXPECT_EQ(scene.animations[4].startFrame, 9);
	// frames 0 and 1 are in no animation: the first pose
	const std::vector<float> expected{1, 1, 1, 2, 3, 7, 8, 5, 6, 9};
	for (int f = 0; f < scene.numFrames; f++)
	{
		EXPECT_FLOAT_EQ(xAt(scene, f), expected[size_t(f)]) << f;
	}
}

TEST(ImportLayout, layoutGivesNamesRatesAndLooping)
{
	const import::SequenceLayoutScope layout({{"WALK", 1, 2, 12, true}});
	EXPECT_EQ(import::animationRate("Armature|walk", 30, 24), 12);
	EXPECT_EQ(import::animationRate("run", 30, 24), 30);
	EXPECT_EQ(import::animationRate("run", 0, 24), 24);
	{
		const import::SampleRateScope forced(5);
		EXPECT_EQ(import::animationRate("WALK", 30, 24), 5);
	}

	auto scene = lineScene({4, 5});
	scene.animations = {{"Armature|walk", 0, 2, 12}};
	import::layoutFrames(scene);
	ASSERT_EQ(scene.numFrames, 3);
	EXPECT_EQ(scene.animations[0].name, "WALK");
	EXPECT_EQ(scene.animations[0].startFrame, 1);
	EXPECT_TRUE(scene.animations[0].loop);
	EXPECT_FLOAT_EQ(xAt(scene, 0), 4);

	// nothing asks for a place: nothing changes
	auto plain = lineScene({4, 5});
	plain.animations = {{"run", 0, 2, 12}};
	import::layoutFrames(plain);
	EXPECT_EQ(plain.numFrames, 2);
	EXPECT_EQ(plain.animations[0].startFrame, 0);
}

TEST(ImportFBXTest, sequenceLayoutGivesRatesAndFrameNumbers)
{
	// FBX has one rate for the file: the layout gives idle 12 fps, frame 0 and looping; the other take goes after it
	mt::io::MTPath data("data");
	auto original = load<skeletal::SkeletalModel>(data.loadFile("models/fbx/mrfixit.fbx"));
	std::unique_ptr<skeletal::SkeletalModel> model{};
	{
		const import::SequenceLayoutScope layout({{"idle", 0, 51, 12, true}});
		model = load<skeletal::SkeletalModel>(data.loadFile("models/fbx/mrfixit.fbx"));
	}
	ASSERT_TRUE(original && model);
	ASSERT_EQ(model->animations.size(), 2);
	const auto &idle = model->animations[1];
	EXPECT_EQ(idle.name, "idle");
	EXPECT_EQ(idle.startFrame, 0);
	EXPECT_EQ(idle.numFrames, 51);
	EXPECT_EQ(idle.fps, 12);
	EXPECT_TRUE(idle.loop);
	EXPECT_EQ(model->animations[0].startFrame, 51);
	EXPECT_EQ(model->animations[0].numFrames, 251);
	EXPECT_EQ(model->animations[0].fps, 24);
	EXPECT_EQ(model->numFrames(), 302);

	// idle frame k at 12 fps is frame 2k of the 24 fps import
	for (int k : {0, 10, 50})
	{
		const auto &mesh = model->meshes[0];
		const auto &before = original->meshes[0];
		for (size_t v = 0; v < mesh.vertices.size(); v += 37)
		{
			const glm::vec3 a = skeletal::posedVertex(*original, before, before.vertices[v], 251 + 2 * k);
			const glm::vec3 b = skeletal::posedVertex(*model, mesh, mesh.vertices[v], k);
			EXPECT_LT(glm::distance(a, b), 1e-3f) << "frame " << k << " vertex " << v;
		}
	}
}

TEST(ImportGLTFTest, blenderActionPropertiesGiveRateAndPlace)
{
	// make_blend.py's action properties, written by Blender's glTF export as the animation's extras
	std::string text = skinnedGltf();
	const std::string name = "\"name\": \"bend\", ";
	const auto at = text.find(name);
	ASSERT_NE(at, std::string::npos);
	text.insert(at + name.size(), "\"extras\": {\"game_fps\": 12, \"source_first\": 3, \"source_count\": 13, \"loop_frames\": 1}, ");
	auto model = load<skeletal::SkeletalModel>(textFile("bend.gltf", text));
	ASSERT_TRUE(model);
	ASSERT_EQ(model->animations.size(), 1);
	EXPECT_EQ(model->animations[0].fps, 12);
	EXPECT_EQ(model->animations[0].startFrame, 3);
	EXPECT_EQ(model->animations[0].numFrames, 13);
	EXPECT_TRUE(model->animations[0].loop);
	EXPECT_EQ(model->numFrames(), 16);
	// the last frame is the end of the bend: (1, 1, 0) in Z-up
	const auto &mesh = model->meshes[0];
	expectVec(skeletal::posedVertex(*model, mesh, mesh.vertices[1], 15), glm::vec3{1, 1, 0} * UNITS_PER_METER, 1e-3f);
}
