#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

// tiny_gltf.h (from Lab 4) loads .glb models and pulls in stb_image.h
#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define TINYGLTF_NO_STB_IMAGE_WRITE
#include <tiny_gltf.h>

#include <render/shader.h>

#include <vector>
#include <string>
#include <sstream>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <functional>
#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <cstring>

static GLFWwindow *window;
static int windowWidth = 1024;
static int windowHeight = 768;
static bool framebufferResized = false;

static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);
static void framebuffer_size_callback(GLFWwindow *window, int width, int height);
static void mouse_button_callback(GLFWwindow *window, int button, int action, int mods);
static void cursor_pos_callback(GLFWwindow *window, double xpos, double ypos);
static void scroll_callback(GLFWwindow *window, double xoffset, double yoffset);

static const std::vector<std::string> SHADER_DIRS  = { "shaders/",  "../shaders/",  "../../shaders/",  "./" };
static const std::vector<std::string> TEXTURE_DIRS = {"assets/",   "../assets/",   "../../assets/", "textures/", "../textures/", "../../textures/", "./"
};
static const std::vector<std::string> ASSET_DIRS   = { "assets/",   "../assets/",   "../../assets/",   "./" };

static glm::vec3 eye_center(0.0f, 170.0f, 430.0f);
static glm::vec3 lookat(0.0f, 95.0f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 8.0f;
static float zFar = 3500.0f;

static bool freeCamera = false;
static float camOrbitYaw = 0.0f;
static float camOrbitPitch = 0.24f;
static float camDistance = 430.0f;

static glm::vec3 freeCamPos(0.0f, 170.0f, 430.0f);
static float freeCamYaw = 0.0f;
static float freeCamPitch = -0.16f;
static float freeCamSpeed = 350.0f;

static bool mouseDragging = false;
static double lastMouseX = 0.0, lastMouseY = 0.0;

static bool playAnimation = true;
static bool autoWalk = false;
static bool animateInPlace = false;
static bool flipGltfFacing = false;
static bool bloomEnabled = true;
static bool ssaoEnabled = true;
static int rtQuality = 2;
static float playbackSpeed = 1.0f;
static float userGapOffset = 0.0f;
static int teleportTarget = -1;

static float sunAzimuth = 2.55f;
static const float SUN_ELEVATION = 0.60f;

static const float DEFAULT_WALK_SPEED = 140.0f;
static const float PI = glm::pi<float>();
static const int MAX_JOINTS = 128;
static const int MAX_CAPSULES = 48;

static float hash2(int x, int z) {
	unsigned int n = (unsigned int)x * 73856093u ^ (unsigned int)z * 19349663u;
	n = (n << 13) ^ n;
	n = n * (n * n * 15731u + 789221u) + 1376312589u;
	return (n & 0x7fffffffu) / float(0x7fffffff);
}

static float rand01(unsigned int &seed) {
	seed = seed * 1664525u + 1013904223u;
	return float(seed & 0x00ffffffu) / float(0x01000000u);
}

// ===========================================================================
// THE REALMS OF OOO
// ===========================================================================
enum RealmId { REALM_DESERT = 0, REALM_GRASS, REALM_CANDY, REALM_ICE, REALM_FIRE, NUM_REALMS };

struct Realm {
	const char *name;
	glm::vec2 center;
	glm::vec3 skyHorizon;
	glm::vec3 skyZenith;
	glm::vec3 sunColor;
	glm::vec3 groundAlbedo;
	float fogDensity;
};

static const float REALM_SPACING = 3200.0f;
static const float REALM_BLEND = 350.0f;

static const Realm REALMS[NUM_REALMS] = {
	{ "Desert",        glm::vec2(0.0f, 0.0f),
	  glm::vec3(0.56f, 0.72f, 0.90f), glm::vec3(0.10f, 0.28f, 0.65f), glm::vec3(1.00f, 0.90f, 0.72f) * 1.90f, glm::vec3(0.56f, 0.36f, 0.14f), 0.00034f },
	{ "Grasslands",    glm::vec2(0.0f, REALM_SPACING),
	  glm::vec3(0.58f, 0.78f, 0.94f), glm::vec3(0.12f, 0.35f, 0.76f), glm::vec3(1.00f, 0.95f, 0.82f) * 1.90f, glm::vec3(0.12f, 0.30f, 0.06f), 0.00028f },
	{ "Candy Kingdom", glm::vec2(0.0f, -REALM_SPACING),
	  glm::vec3(0.90f, 0.65f, 0.82f), glm::vec3(0.38f, 0.40f, 0.86f), glm::vec3(1.00f, 0.88f, 0.90f) * 1.80f, glm::vec3(0.75f, 0.32f, 0.52f), 0.00034f },
	{ "Ice Kingdom",   glm::vec2(-REALM_SPACING, 0.0f),
	  glm::vec3(0.70f, 0.84f, 0.96f), glm::vec3(0.24f, 0.46f, 0.82f), glm::vec3(0.86f, 0.93f, 1.00f) * 1.65f, glm::vec3(0.68f, 0.78f, 0.90f), 0.00036f },
	{ "Fire Kingdom",  glm::vec2(REALM_SPACING, 0.0f),
	  glm::vec3(0.78f, 0.34f, 0.10f), glm::vec3(0.18f, 0.04f, 0.04f), glm::vec3(1.00f, 0.58f, 0.32f) * 1.80f, glm::vec3(0.12f, 0.06f, 0.05f), 0.00046f },
};

static void realmWeights(float x, float z, float w[NUM_REALMS]) {
	float d[NUM_REALMS], dmin = 1e30f;
	for (int i = 0; i < NUM_REALMS; ++i) {
		d[i] = glm::length(glm::vec2(x, z) - REALMS[i].center);
		dmin = std::min(dmin, d[i]);
	}
	float sum = 0.0f;
	for (int i = 0; i < NUM_REALMS; ++i) { w[i] = expf(-(d[i] - dmin) / REALM_BLEND); sum += w[i]; }
	for (int i = 0; i < NUM_REALMS; ++i) w[i] /= sum;
}

static int dominantRealm(const float w[NUM_REALMS]) {
	int best = 0;
	for (int i = 1; i < NUM_REALMS; ++i) if (w[i] > w[best]) best = i;
	return best;
}

static bool nearRealmCenter(float x, float z, float radius) {
	for (int i = 0; i < NUM_REALMS; ++i)
		if (glm::length(glm::vec2(x, z) - REALMS[i].center) < radius) return true;
	return false;
}

struct Palette {
	glm::vec3 skyHorizon, skyZenith, sunColor, groundBounce;
	float fogDensity;
};

static Palette blendPalette(const float w[NUM_REALMS], const glm::vec3 &sunDir) {
	Palette p;
	p.skyHorizon = p.skyZenith = p.sunColor = p.groundBounce = glm::vec3(0.0f);
	p.fogDensity = 0.0f;
	for (int i = 0; i < NUM_REALMS; ++i) {
		const Realm &r = REALMS[i];
		glm::vec3 skyAvg = glm::mix(r.skyHorizon, r.skyZenith, 0.70f);
		glm::vec3 bounce = r.groundAlbedo * (r.sunColor * std::max(sunDir.y, 0.0f) * 0.65f + skyAvg * 0.5f) * 0.34f;
		p.skyHorizon += w[i] * r.skyHorizon;
		p.skyZenith += w[i] * r.skyZenith;
		p.sunColor += w[i] * r.sunColor;
		p.groundBounce += w[i] * bounce;
		p.fogDensity += w[i] * r.fogDensity;
	}
	return p;
}

static bool findFile(const std::vector<std::string> &dirs, const std::string &name, std::string &pathOut) {
	for (const std::string &dir : dirs) {
		std::ifstream f((dir + name).c_str(), std::ios::in | std::ios::binary);
		if (f.is_open()) {
			pathOut = dir + name;
			return true;
		}
	}
	return false;
}

static bool readFirstFound(const std::vector<std::string> &dirs, const std::string &name, std::string &pathOut, std::string &textOut) {
	if (!findFile(dirs, name, pathOut)) return false;
	std::ifstream f(pathOut.c_str(), std::ios::in | std::ios::binary);
	std::stringstream ss;
	ss << f.rdbuf();
	textOut = ss.str();
	return true;
}

static std::string loadShaderSource(const std::string &name) {
	std::string path, text;
	if (!readFirstFound(SHADER_DIRS, name, path, text)) {
		std::cerr << "ERROR: shader file '" << name << "' not found." << std::endl;
		return "";
	}
	std::cout << "Loaded shader: " << path << std::endl;
	return text;
}

static GLuint loadProgram(const std::string &vertFile, const std::string &fragFile) {
	std::string vs = loadShaderSource(vertFile);
	std::string fs = loadShaderSource(fragFile);
	if (vs.empty() || fs.empty()) return 0;
	return LoadShadersFromString(vs, fs);
}

// ===========================================================================
// TWO-LEVEL TRIANGLE BVH (TLAS + BLAS) VIA GL_TEXTURE_BUFFER (OpenGL 3.3 Core)
// ===========================================================================
struct BvhNode {
	glm::vec3 aabbMin;
	float leftOrFirst;
	glm::vec3 aabbMax;
	float count;
};
static_assert(sizeof(BvhNode) == 32, "BvhNode must be 2 vec4s");

struct GpuTri {
	glm::vec4 v0;
	glm::vec4 e1;
	glm::vec4 e2;
};
static_assert(sizeof(GpuTri) == 48, "GpuTri must be 3 vec4s");

struct GpuInstance {
	glm::vec4 invRow0;
	glm::vec4 invRow1;
	glm::vec4 invRow2;
	glm::vec4 meta; // x = blasRootNode, y = kind, z = ownerId, w = 0
};
static_assert(sizeof(GpuInstance) == 64, "GpuInstance must be 4 vec4s");

struct BlasHandle {
	int rootNode = -1;
	int nodeEnd = -1;
	int triStart = -1;
	int triCount = 0;
	glm::vec3 localMin = glm::vec3(0.0f);
	glm::vec3 localMax = glm::vec3(0.0f);
};

struct BvhScene {
	std::vector<BvhNode> blasNodes;
	std::vector<GpuTri> blasTris;
	int dynamicNodeStart = 0;
	int dynamicTriStart = 0;

	struct PendingInstance {
		glm::vec3 worldMin;
		glm::vec3 worldMax;
		glm::vec3 centroid;
		GpuInstance gpu;
	};
	std::vector<PendingInstance> pendingInsts;
	std::vector<BvhNode> tlasNodes;
	std::vector<GpuInstance> gpuInstances;
	int tlasNodeCount = 0;

	GLuint blasNodesBuf = 0, blasNodesTex = 0;
	GLuint blasTrisBuf = 0,  blasTrisTex = 0;
	GLuint tlasNodesBuf = 0, tlasNodesTex = 0;
	GLuint instancesBuf = 0, instancesTex = 0;
	size_t tlasNodesCap = 0;
	size_t instancesCap = 0;

	static void createTbo(GLuint &buf, GLuint &tex, size_t bytes, const void *data, GLenum usage) {
		if (!buf) glGenBuffers(1, &buf);
		glBindBuffer(GL_TEXTURE_BUFFER, buf);
		glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)bytes, data, usage);
		if (!tex) glGenTextures(1, &tex);
		glBindTexture(GL_TEXTURE_BUFFER, tex);
		glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, buf);
		glBindBuffer(GL_TEXTURE_BUFFER, 0);
	}

	static float boxHalfArea(const glm::vec3 &mn, const glm::vec3 &mx) {
		glm::vec3 e = glm::max(mx - mn, glm::vec3(0.0f));
		return e.x * e.y + e.y * e.z + e.z * e.x;
	}

	void buildBlasRecursive(int nodeIdx, int first, int count, int depth, int triBase,
							std::vector<int> &order,
							const std::vector<glm::vec3> &tMin,
							const std::vector<glm::vec3> &tMax,
							const std::vector<glm::vec3> &tCent) {
		glm::vec3 bMin(1e30f), bMax(-1e30f);
		glm::vec3 cMin(1e30f), cMax(-1e30f);
		for (int i = 0; i < count; ++i) {
			int id = order[first + i];
			bMin = glm::min(bMin, tMin[id]);
			bMax = glm::max(bMax, tMax[id]);
			cMin = glm::min(cMin, tCent[id]);
			cMax = glm::max(cMax, tCent[id]);
		}
		blasNodes[nodeIdx].aabbMin = bMin - glm::vec3(1e-3f);
		blasNodes[nodeIdx].aabbMax = bMax + glm::vec3(1e-3f);

		if (count <= 4 || depth >= 26) {
			blasNodes[nodeIdx].leftOrFirst = (float)(triBase + first);
			blasNodes[nodeIdx].count = (float)count;
			return;
		}

		// 8-bin SAH across all 3 axes
		const int BINS = 8;
		int bestAxis = -1;
		float bestSplit = 0.0f;
		float bestCost = 1e30f;

		for (int axis = 0; axis < 3; ++axis) {
			float lo = cMin[axis], hi = cMax[axis];
			float span = hi - lo;
			if (span < 1e-5f) continue;

			glm::vec3 binMin[BINS], binMax[BINS];
			int binCnt[BINS];
			for (int b = 0; b < BINS; ++b) {
				binMin[b] = glm::vec3(1e30f);
				binMax[b] = glm::vec3(-1e30f);
				binCnt[b] = 0;
			}
			float invSpan = (float)BINS / span;
			for (int i = 0; i < count; ++i) {
				int id = order[first + i];
				int b = glm::clamp((int)((tCent[id][axis] - lo) * invSpan), 0, BINS - 1);
				binMin[b] = glm::min(binMin[b], tMin[id]);
				binMax[b] = glm::max(binMax[b], tMax[id]);
				binCnt[b]++;
			}

			float leftArea[BINS - 1], rightArea[BINS - 1];
			int leftCnt[BINS - 1], rightCnt[BINS - 1];
			glm::vec3 curMin(1e30f), curMax(-1e30f);
			int curCnt = 0;
			for (int b = 0; b < BINS - 1; ++b) {
				if (binCnt[b] > 0) {
					curMin = glm::min(curMin, binMin[b]);
					curMax = glm::max(curMax, binMax[b]);
					curCnt += binCnt[b];
				}
				leftArea[b] = (curCnt > 0) ? boxHalfArea(curMin, curMax) : 0.0f;
				leftCnt[b] = curCnt;
			}
			curMin = glm::vec3(1e30f); curMax = glm::vec3(-1e30f); curCnt = 0;
			for (int b = BINS - 1; b >= 1; --b) {
				if (binCnt[b] > 0) {
					curMin = glm::min(curMin, binMin[b]);
					curMax = glm::max(curMax, binMax[b]);
					curCnt += binCnt[b];
				}
				rightArea[b - 1] = (curCnt > 0) ? boxHalfArea(curMin, curMax) : 0.0f;
				rightCnt[b - 1] = curCnt;
			}

			for (int b = 0; b < BINS - 1; ++b) {
				if (leftCnt[b] == 0 || rightCnt[b] == 0) continue;
				float cost = leftArea[b] * (float)leftCnt[b] + rightArea[b] * (float)rightCnt[b];
				if (cost < bestCost) {
					bestCost = cost;
					bestAxis = axis;
					bestSplit = lo + span * (float)(b + 1) / (float)BINS;
				}
			}
		}

		int mid = first + count / 2;
		if (bestAxis >= 0) {
			auto it = std::partition(order.begin() + first, order.begin() + first + count,
				[&](int id) { return tCent[id][bestAxis] < bestSplit; });
			int m = (int)(it - order.begin());
			if (m > first && m < first + count) mid = m;
		} else if (count <= 8) {
			blasNodes[nodeIdx].leftOrFirst = (float)(triBase + first);
			blasNodes[nodeIdx].count = (float)count;
			return;
		}

		int leftChild = (int)blasNodes.size();
		blasNodes.emplace_back();
		blasNodes.emplace_back();
		blasNodes[nodeIdx].leftOrFirst = (float)leftChild;
		blasNodes[nodeIdx].count = 0.0f;

		buildBlasRecursive(leftChild,     first, mid - first,          depth + 1, triBase, order, tMin, tMax, tCent);
		buildBlasRecursive(leftChild + 1, mid,   first + count - mid,  depth + 1, triBase, order, tMin, tMax, tCent);
	}

	BlasHandle addBlas(const std::vector<glm::vec3> &triVerts, std::vector<int> *outOrder = nullptr) {
		BlasHandle h;
		int numTris = (int)(triVerts.size() / 3);
		if (numTris <= 0) return h;

		std::vector<glm::vec3> tMin(numTris), tMax(numTris), tCent(numTris);
		std::vector<int> order(numTris);
		for (int i = 0; i < numTris; ++i) {
			const glm::vec3 &p0 = triVerts[i * 3 + 0];
			const glm::vec3 &p1 = triVerts[i * 3 + 1];
			const glm::vec3 &p2 = triVerts[i * 3 + 2];
			tMin[i]  = glm::min(p0, glm::min(p1, p2));
			tMax[i]  = glm::max(p0, glm::max(p1, p2));
			tCent[i] = (p0 + p1 + p2) * (1.0f / 3.0f);
			order[i] = i;
		}

		h.rootNode = (int)blasNodes.size();
		h.triStart = (int)blasTris.size();
		h.triCount = numTris;
		blasNodes.emplace_back();

		buildBlasRecursive(h.rootNode, 0, numTris, 0, h.triStart, order, tMin, tMax, tCent);

		h.nodeEnd = (int)blasNodes.size();
		h.localMin = blasNodes[h.rootNode].aabbMin;
		h.localMax = blasNodes[h.rootNode].aabbMax;

		blasTris.resize(h.triStart + numTris);
		for (int i = 0; i < numTris; ++i) {
			int src = order[i];
			const glm::vec3 &p0 = triVerts[src * 3 + 0];
			const glm::vec3 &p1 = triVerts[src * 3 + 1];
			const glm::vec3 &p2 = triVerts[src * 3 + 2];
			blasTris[h.triStart + i].v0 = glm::vec4(p0, 0.0f);
			blasTris[h.triStart + i].e1 = glm::vec4(p1 - p0, 0.0f);
			blasTris[h.triStart + i].e2 = glm::vec4(p2 - p0, 0.0f);
		}
		if (outOrder) *outOrder = std::move(order);
		return h;
	}

	void markDynamicStart() {
		dynamicNodeStart = (int)blasNodes.size();
		dynamicTriStart  = (int)blasTris.size();
	}

	void refitBlas(BlasHandle &h) {
		if (h.rootNode < 0 || h.nodeEnd <= h.rootNode) return;
		for (int i = h.nodeEnd - 1; i >= h.rootNode; --i) {
			int cnt = (int)(blasNodes[i].count + 0.5f);
			if (cnt > 0) {
				int first = (int)(blasNodes[i].leftOrFirst + 0.5f);
				glm::vec3 mn(1e30f), mx(-1e30f);
				for (int k = 0; k < cnt; ++k) {
					const GpuTri &t = blasTris[first + k];
					glm::vec3 p0(t.v0);
					glm::vec3 p1 = p0 + glm::vec3(t.e1);
					glm::vec3 p2 = p0 + glm::vec3(t.e2);
					mn = glm::min(mn, glm::min(p0, glm::min(p1, p2)));
					mx = glm::max(mx, glm::max(p0, glm::max(p1, p2)));
				}
				blasNodes[i].aabbMin = mn - glm::vec3(1e-3f);
				blasNodes[i].aabbMax = mx + glm::vec3(1e-3f);
			} else {
				int left = (int)(blasNodes[i].leftOrFirst + 0.5f);
				blasNodes[i].aabbMin = glm::min(blasNodes[left].aabbMin, blasNodes[left + 1].aabbMin);
				blasNodes[i].aabbMax = glm::max(blasNodes[left].aabbMax, blasNodes[left + 1].aabbMax);
			}
		}
		h.localMin = blasNodes[h.rootNode].aabbMin;
		h.localMax = blasNodes[h.rootNode].aabbMax;
	}

	void uploadInitialBlas() {
		if (blasNodes.empty()) blasNodes.emplace_back();
		if (blasTris.empty())  blasTris.emplace_back();
		createTbo(blasNodesBuf, blasNodesTex, blasNodes.size() * sizeof(BvhNode), blasNodes.data(), GL_DYNAMIC_DRAW);
		createTbo(blasTrisBuf,  blasTrisTex,  blasTris.size()  * sizeof(GpuTri),  blasTris.data(),  GL_DYNAMIC_DRAW);
	}

	void uploadDynamicBlas() {
		if (dynamicNodeStart < (int)blasNodes.size()) {
			glBindBuffer(GL_TEXTURE_BUFFER, blasNodesBuf);
			glBufferSubData(GL_TEXTURE_BUFFER,
							(GLintptr)(dynamicNodeStart * sizeof(BvhNode)),
							(GLsizeiptr)((blasNodes.size() - dynamicNodeStart) * sizeof(BvhNode)),
							&blasNodes[dynamicNodeStart]);
		}
		if (dynamicTriStart < (int)blasTris.size()) {
			glBindBuffer(GL_TEXTURE_BUFFER, blasTrisBuf);
			glBufferSubData(GL_TEXTURE_BUFFER,
							(GLintptr)(dynamicTriStart * sizeof(GpuTri)),
							(GLsizeiptr)((blasTris.size() - dynamicTriStart) * sizeof(GpuTri)),
							&blasTris[dynamicTriStart]);
		}
		glBindBuffer(GL_TEXTURE_BUFFER, 0);
	}

	void beginTlas() {
		pendingInsts.clear();
		tlasNodes.clear();
		gpuInstances.clear();
		tlasNodeCount = 0;
	}

	void addInstance(const BlasHandle &blas, const glm::mat4 &modelMat, int kind, int ownerId) {
		if (blas.rootNode < 0) return;
		glm::vec3 wMin(1e30f), wMax(-1e30f);
		for (int c = 0; c < 8; ++c) {
			glm::vec3 corner(
				(c & 1) ? blas.localMax.x : blas.localMin.x,
				(c & 2) ? blas.localMax.y : blas.localMin.y,
				(c & 4) ? blas.localMax.z : blas.localMin.z
			);
			glm::vec3 wp = glm::vec3(modelMat * glm::vec4(corner, 1.0f));
			wMin = glm::min(wMin, wp);
			wMax = glm::max(wMax, wp);
		}

		glm::mat4 invM = glm::inverse(modelMat);
		PendingInstance pi;
		pi.worldMin = wMin - glm::vec3(1e-2f);
		pi.worldMax = wMax + glm::vec3(1e-2f);
		pi.centroid = 0.5f * (pi.worldMin + pi.worldMax);
		pi.gpu.invRow0 = glm::vec4(invM[0][0], invM[1][0], invM[2][0], invM[3][0]);
		pi.gpu.invRow1 = glm::vec4(invM[0][1], invM[1][1], invM[2][1], invM[3][1]);
		pi.gpu.invRow2 = glm::vec4(invM[0][2], invM[1][2], invM[2][2], invM[3][2]);
		pi.gpu.meta    = glm::vec4((float)blas.rootNode, (float)kind, (float)ownerId, 0.0f);
		pendingInsts.push_back(pi);
	}

	void buildTlasRecursive(int nodeIdx, int first, int count, int depth, std::vector<int> &order) {
		glm::vec3 bMin(1e30f), bMax(-1e30f);
		glm::vec3 cMin(1e30f), cMax(-1e30f);
		for (int i = 0; i < count; ++i) {
			const PendingInstance &pi = pendingInsts[order[first + i]];
			bMin = glm::min(bMin, pi.worldMin);
			bMax = glm::max(bMax, pi.worldMax);
			cMin = glm::min(cMin, pi.centroid);
			cMax = glm::max(cMax, pi.centroid);
		}
		tlasNodes[nodeIdx].aabbMin = bMin;
		tlasNodes[nodeIdx].aabbMax = bMax;

		if (count <= 2 || depth >= 26) {
			tlasNodes[nodeIdx].leftOrFirst = (float)first;
			tlasNodes[nodeIdx].count = (float)count;
			return;
		}

		glm::vec3 ext = cMax - cMin;
		int axis = (ext.x >= ext.y && ext.x >= ext.z) ? 0 : ((ext.y >= ext.z) ? 1 : 2);
		int mid = first + count / 2;
		if (ext[axis] > 1e-4f) {
			float split = 0.5f * (cMin[axis] + cMax[axis]);
			auto it = std::partition(order.begin() + first, order.begin() + first + count,
				[&](int id) { return pendingInsts[id].centroid[axis] < split; });
			int m = (int)(it - order.begin());
			if (m > first && m < first + count) mid = m;
		}

		int leftChild = (int)tlasNodes.size();
		tlasNodes.emplace_back();
		tlasNodes.emplace_back();
		tlasNodes[nodeIdx].leftOrFirst = (float)leftChild;
		tlasNodes[nodeIdx].count = 0.0f;

		buildTlasRecursive(leftChild,     first, mid - first,         depth + 1, order);
		buildTlasRecursive(leftChild + 1, mid,   first + count - mid, depth + 1, order);
	}

	void buildAndUploadTlas() {
		int n = (int)pendingInsts.size();
		if (n == 0) {
			tlasNodeCount = 0;
			return;
		}

		std::vector<int> order(n);
		for (int i = 0; i < n; ++i) order[i] = i;

		tlasNodes.reserve((size_t)n * 2);
		tlasNodes.emplace_back();
		buildTlasRecursive(0, 0, n, 0, order);
		tlasNodeCount = (int)tlasNodes.size();

		gpuInstances.resize(n);
		for (int i = 0; i < n; ++i) gpuInstances[i] = pendingInsts[order[i]].gpu;

		size_t nodeBytes = tlasNodes.size() * sizeof(BvhNode);
		if (nodeBytes > tlasNodesCap || !tlasNodesBuf) {
			tlasNodesCap = std::max(nodeBytes * 2, (size_t)4096);
			createTbo(tlasNodesBuf, tlasNodesTex, tlasNodesCap, nullptr, GL_STREAM_DRAW);
		}
		glBindBuffer(GL_TEXTURE_BUFFER, tlasNodesBuf);
		glBufferSubData(GL_TEXTURE_BUFFER, 0, (GLsizeiptr)nodeBytes, tlasNodes.data());

		size_t instBytes = gpuInstances.size() * sizeof(GpuInstance);
		if (instBytes > instancesCap || !instancesBuf) {
			instancesCap = std::max(instBytes * 2, (size_t)4096);
			createTbo(instancesBuf, instancesTex, instancesCap, nullptr, GL_STREAM_DRAW);
		}
		glBindBuffer(GL_TEXTURE_BUFFER, instancesBuf);
		glBufferSubData(GL_TEXTURE_BUFFER, 0, (GLsizeiptr)instBytes, gpuInstances.data());
		glBindBuffer(GL_TEXTURE_BUFFER, 0);
	}

	void cleanup() {
		if (blasNodesBuf) glDeleteBuffers(1, &blasNodesBuf);
		if (blasNodesTex) glDeleteTextures(1, &blasNodesTex);
		if (blasTrisBuf)  glDeleteBuffers(1, &blasTrisBuf);
		if (blasTrisTex)  glDeleteTextures(1, &blasTrisTex);
		if (tlasNodesBuf) glDeleteBuffers(1, &tlasNodesBuf);
		if (tlasNodesTex) glDeleteTextures(1, &tlasNodesTex);
		if (instancesBuf) glDeleteBuffers(1, &instancesBuf);
		if (instancesTex) glDeleteTextures(1, &instancesTex);
	}
};

// ===========================================================================
// MESH BUILDER
// ===========================================================================
struct Mesh {
	GLuint vao = 0, vbo = 0;
	int vertexCount = 0;
};

struct Skin2 { int jA; int jB; float wB; };
typedef std::function<Skin2(const glm::vec3 &)> SkinFn;
static SkinFn rigid(int joint) { return [joint](const glm::vec3 &) { return Skin2{ joint, joint, 0.0f }; }; }

struct ProfilePt { float t, r, nt, nr; };
typedef std::vector<ProfilePt> Profile;

static Profile makeProfile(float L, float r0, float r1, float cap0, float cap1, int bodyRings, int capRings) {
	Profile P;
	const float HP = glm::half_pi<float>();
	float sideNt = 0.0f, sideNr = 1.0f;
	if (L > 1e-4f) {
		glm::vec2 n = glm::normalize(glm::vec2(r0 - r1, L));
		sideNt = n.x; sideNr = n.y;
	}
	if (cap0 <= 0.0f) {
		P.push_back({ 0.0f, 0.0f, -1.0f, 0.0f });
		P.push_back({ 0.0f, r0, -1.0f, 0.0f });
	} else {
		for (int k = 0; k < capRings; ++k) {
			float phi = -HP + HP * (float)k / (float)capRings;
			glm::vec2 n = glm::normalize(glm::vec2(sinf(phi), cap0 * cosf(phi)));
			P.push_back({ cap0 * r0 * sinf(phi), std::max(0.0f, r0 * cosf(phi)), n.x, n.y });
		}
	}
	if (L > 1e-4f) {
		int n = std::max(1, bodyRings);
		for (int i = 0; i <= n; ++i) {
			float f = (float)i / (float)n;
			P.push_back({ L * f, glm::mix(r0, r1, f), sideNt, sideNr });
		}
	} else {
		P.push_back({ 0.0f, r0, 0.0f, 1.0f });
	}
	if (cap1 <= 0.0f) {
		P.push_back({ L, r1, 1.0f, 0.0f });
		P.push_back({ L, 0.0f, 1.0f, 0.0f });
	} else {
		for (int k = 1; k <= capRings; ++k) {
			float phi = HP * (float)k / (float)capRings;
			glm::vec2 n = glm::normalize(glm::vec2(sinf(phi), cap1 * cosf(phi)));
			P.push_back({ L + cap1 * r1 * sinf(phi), std::max(0.0f, r1 * cosf(phi)), n.x, n.y });
		}
	}
	return P;
}

struct MeshBuilder {
	std::vector<float> data;
	static const int FLOATS = 19;

	void vertex(const glm::vec3 &p, const glm::vec3 &n, const glm::vec3 &c, const glm::vec2 &uv, const Skin2 &s) {
		data.push_back(p.x); data.push_back(p.y); data.push_back(p.z);
		data.push_back(n.x); data.push_back(n.y); data.push_back(n.z);
		data.push_back(c.x); data.push_back(c.y); data.push_back(c.z);
		data.push_back(uv.x); data.push_back(uv.y);
		data.push_back((float)s.jA); data.push_back((float)s.jB); data.push_back(0.0f); data.push_back(0.0f);
		data.push_back(1.0f - s.wB); data.push_back(s.wB); data.push_back(0.0f); data.push_back(0.0f);
	}

	void addLathe(const glm::vec3 &base, const glm::vec3 &axisIn, const Profile &prof, const glm::vec2 &squash,
				  const glm::vec3 &color, const SkinFn &fn, int segs = 24, int ribs = 0, float ribDepth = 0.0f) {
		const glm::vec3 a = glm::normalize(axisIn);
		const glm::vec3 hint = fabsf(a.x) > 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
		const glm::vec3 u = glm::normalize(hint - a * glm::dot(hint, a));
		const glm::vec3 v = glm::cross(a, u);

		const int rings = (int)prof.size();
		float rMax = 1e-3f;
		for (const ProfilePt &pp : prof) rMax = std::max(rMax, pp.r);
		const float circumference = 2.0f * PI * rMax;

		const int stride = segs + 1;
		std::vector<glm::vec3> P(rings * stride), N(rings * stride);
		std::vector<glm::vec2> UV(rings * stride);

		for (int i = 0; i < rings; ++i) {
			for (int j = 0; j <= segs; ++j) {
				float th = 2.0f * PI * (float)(j % segs) / (float)segs;
				float c = cosf(th), s = sinf(th);
				float rho = 1.0f + ribDepth * cosf((float)ribs * th);
				float drho = -ribDepth * (float)ribs * sinf((float)ribs * th);

				glm::vec3 radial = u * (c * squash.x) + v * (s * squash.y);
				glm::vec3 pos = base + a * prof[i].t + radial * (prof[i].r * rho);

				glm::vec3 rHat = u * (c / squash.x) + v * (s / squash.y);
				glm::vec3 tHat = u * (-s / squash.x) + v * (c / squash.y);
				glm::vec3 section = rHat - tHat * (drho / rho);
				glm::vec3 nrm = glm::normalize(a * prof[i].nt + section * prof[i].nr);

				P[i * stride + j] = pos;
				N[i * stride + j] = nrm;
				UV[i * stride + j] = glm::vec2((float)j / (float)segs, prof[i].t / circumference);
			}
		}

		auto emit = [&](int idx) { vertex(P[idx], N[idx], color, UV[idx], fn(P[idx])); };
		for (int i = 0; i + 1 < rings; ++i) {
			for (int j = 0; j < segs; ++j) {
				int A = i * stride + j, B = A + 1, D = (i + 1) * stride + j, C = D + 1;
				emit(A); emit(B); emit(C);
				emit(A); emit(C); emit(D);
			}
		}
	}

	void addGrid(float half, int cells) {
		const float step = 2.0f * half / (float)cells;
		const glm::vec3 n(0, 1, 0), white(1.0f);
		const Skin2 s{ 0, 0, 0.0f };
		for (int i = 0; i < cells; ++i) {
			for (int j = 0; j < cells; ++j) {
				float x0 = -half + step * i, x1 = x0 + step;
				float z0 = -half + step * j, z1 = z0 + step;
				glm::vec3 A(x0, 0, z0), B(x0, 0, z1), C(x1, 0, z1), D(x1, 0, z0);
				glm::vec2 uv(0.0f);
				vertex(A, n, white, uv, s); vertex(B, n, white, uv, s); vertex(C, n, white, uv, s);
				vertex(A, n, white, uv, s); vertex(C, n, white, uv, s); vertex(D, n, white, uv, s);
			}
		}
	}

	std::vector<glm::vec3> extractTriangles() const {
		int vCount = (int)(data.size() / FLOATS);
		int triCount = vCount / 3;
		std::vector<glm::vec3> tris;
		tris.reserve((size_t)triCount * 3);
		for (int t = 0; t < triCount; ++t) {
			int i0 = (t * 3 + 0) * FLOATS;
			int i1 = (t * 3 + 1) * FLOATS;
			int i2 = (t * 3 + 2) * FLOATS;
			glm::vec3 p0(data[i0], data[i0 + 1], data[i0 + 2]);
			glm::vec3 p1(data[i1], data[i1 + 1], data[i1 + 2]);
			glm::vec3 p2(data[i2], data[i2 + 1], data[i2 + 2]);
			if (glm::length(glm::cross(p1 - p0, p2 - p0)) > 1e-8f) {
				tris.push_back(p0);
				tris.push_back(p1);
				tris.push_back(p2);
			}
		}
		return tris;
	}

	Mesh upload() {
		Mesh m;
		m.vertexCount = (int)(data.size() / FLOATS);
		glGenVertexArrays(1, &m.vao);
		glGenBuffers(1, &m.vbo);
		glBindVertexArray(m.vao);
		glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
		glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(float), data.data(), GL_STATIC_DRAW);

		const GLsizei stride = FLOATS * sizeof(float);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)(0 * sizeof(float)));
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float)));
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, stride, (void*)(9 * sizeof(float)));
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, (void*)(11 * sizeof(float)));
		glEnableVertexAttribArray(4);
		glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, (void*)(15 * sizeof(float)));
		glEnableVertexAttribArray(5);
		glBindVertexArray(0);
		return m;
	}
};

static void tubeY(MeshBuilder &b, float x, float z, float yBottom, float yTop, float rBottom, float rTop,
				  float capBottom, float capTop, const glm::vec2 &squash, const glm::vec3 &color,
				  const SkinFn &fn, int segs = 24, float ringSpacing = 1e9f, int ribs = 0, float ribDepth = 0.0f) {
	float L = std::max(0.0f, (yTop - yBottom) - capBottom * rBottom - capTop * rTop);
	int rings = std::max(1, (int)ceilf(L / ringSpacing));
	Profile pr = makeProfile(L, rBottom, rTop, capBottom, capTop, rings, 5);
	b.addLathe(glm::vec3(x, yBottom + capBottom * rBottom, z), glm::vec3(0, 1, 0), pr, squash, color, fn, segs, ribs, ribDepth);
}

static void tubeBetween(MeshBuilder &b, const glm::vec3 &from, const glm::vec3 &to, float r0, float r1,
						float cap0, float cap1, const glm::vec2 &squash, const glm::vec3 &color,
						const SkinFn &fn, int segs = 24, float ringSpacing = 1e9f, int ribs = 0, float ribDepth = 0.0f) {
	glm::vec3 d = to - from;
	float total = glm::length(d);
	glm::vec3 a = d / total;
	float L = std::max(0.0f, total - cap0 * r0 - cap1 * r1);
	int rings = std::max(1, (int)ceilf(L / ringSpacing));
	Profile pr = makeProfile(L, r0, r1, cap0, cap1, rings, 5);
	b.addLathe(from + a * (cap0 * r0), a, pr, squash, color, fn, segs, ribs, ribDepth);
}

static void ellipsoid(MeshBuilder &b, const glm::vec3 &c, const glm::vec3 &axis, float r, float depth,
					  const glm::vec2 &squash, const glm::vec3 &color, const SkinFn &fn, int segs = 24) {
	Profile pr = makeProfile(0.0f, r, r, depth, depth, 1, 7);
	b.addLathe(c, axis, pr, squash, color, fn, segs);
}

// ===========================================================================
// ROUND-CONE PROXY SCENE (for diffuse GI, emissive lights, and ice refraction)
//   capA = (posA.xyz, radiusA)
//   capB = (posB.xyz, radiusB)
//   capColor = (linearAlbedo.rgb, ownerId + 100 * kind)
// ===========================================================================
struct RTScene {
	std::vector<glm::vec4> capA;
	std::vector<glm::vec4> capB;
	std::vector<glm::vec4> capColor;

	void clear() {
		capA.clear();
		capB.clear();
		capColor.clear();
	}

	void addRoundCone(const glm::vec3 &a, float radiusA, const glm::vec3 &b, float radiusB,
					  const glm::vec3 &linearAlbedo, int kind = 0, int ownerId = 0) {
		if ((int)capA.size() >= MAX_CAPSULES) return;
		capA.push_back(glm::vec4(a, radiusA));
		capB.push_back(glm::vec4(b, radiusB));
		capColor.push_back(glm::vec4(linearAlbedo, (float)(ownerId + 100 * kind)));
	}

	void addCapsule(const glm::vec3 &a, const glm::vec3 &b, float radius,
					const glm::vec3 &linearAlbedo, int kind = 0, int ownerId = 0) {
		addRoundCone(a, radius, b, radius, linearAlbedo, kind, ownerId);
	}
};

// ===========================================================================
// GLTF / GLB MODEL LOADER (animated characters + static props, with triangle BVH)
// ===========================================================================
struct GltfPrimitive {
	GLuint vao = 0, vbo = 0, ebo = 0;
	GLsizei indexCount = 0;
	GLsizei vertexCount = 0;
	int nodeIndex = -1;
	int skinIndex = -1;
	GLuint albedoTex = 0;
	glm::vec3 baseColorFactor = glm::vec3(1.0f);
	bool doubleSided = false;
	std::vector<glm::vec3> restPositions;
	std::vector<glm::ivec4> restJoints;
	std::vector<glm::vec4> restWeights;
	std::vector<unsigned int> restIndices;
};

struct GltfSkin {
	std::vector<int> joints;
	std::vector<glm::mat4> inverseBindMatrices;
	std::vector<glm::mat4> jointMatrices;
};

struct GltfNodeState {
	bool hasMatrix = false;
	glm::mat4 staticMatrix = glm::mat4(1.0f);
	glm::vec3 restT = glm::vec3(0.0f);
	glm::quat restR = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
	glm::vec3 restS = glm::vec3(1.0f);

	glm::vec3 animT = glm::vec3(0.0f);
	glm::quat animR = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
	glm::vec3 animS = glm::vec3(1.0f);
	bool animated = false;

	std::vector<int> children;
};

struct GltfAnimSampler {
	std::vector<float> times;
	std::vector<float> values;
	int outComps = 0;
	bool isStep = false;
	bool isCubic = false;
};

struct GltfAnimChannel {
	int targetNode = -1;
	int samplerIdx = -1;
	int path = 0;
};

struct JointVolume {
	int jointIndex;
	glm::vec3 bindA;
	glm::vec3 bindB;
	float worldRadius;
};

struct CpuSkinVert {
	glm::vec3 pos;
	glm::ivec4 joints;
	glm::vec4 weights;
	int skinIndex;
	int nodeIndex;
};

struct GltfModel {
	tinygltf::Model model;
	bool loaded = false;
	float duration = 0.0f;

	glm::mat4 normalizeMat = glm::mat4(1.0f);
	glm::mat4 rootCancelMat = glm::mat4(1.0f);
	float normalizeScale = 1.0f;
	float maxHalfSpanXZ = 60.0f;
	float targetHeightWorld = 150.0f;
	float actualHeightWorld = 150.0f;

	bool hasAvgColor = false;
	glm::vec3 avgLinearColor = glm::vec3(0.5f);

	bool hasRootMotion = false;
	int rootMotionNode = -1;
	glm::vec2 rootRefModelXZ = glm::vec2(0.0f);
	glm::vec2 rootEndModelXZ = glm::vec2(0.0f);
	float naturalCycleDist = 0.0f;
	float naturalSpeed = 0.0f;
	bool needsLoopCrossfade = false;

	std::vector<GLuint> glTextures;
	std::vector<GltfNodeState> nodes;
	std::vector<int> parentOf;
	std::vector<int> rootNodes;
	std::vector<glm::mat4> globalTransforms;
	std::vector<GltfSkin> skins;
	std::vector<GltfPrimitive> primitives;
	std::vector<JointVolume> jointVolumes;
	std::vector<GltfAnimSampler> animSamplers;
	std::vector<GltfAnimChannel> animChannels;

	std::vector<glm::vec3> startT;
	std::vector<glm::quat> startR;
	std::vector<glm::vec3> startS;
	std::vector<bool> hasAnimT, hasAnimR, hasAnimS;

	// Real-triangle BVH skinning data
	std::vector<CpuSkinVert> rtVerts;
	std::vector<glm::ivec3> rtTris;
	std::vector<glm::vec3> skinnedPos;
	std::vector<std::vector<glm::mat4>> skinBaseScratch;
	BlasHandle blas;
	float lastBlasAnimTime = -1e30f;

	static int componentSize(int compType) {
		switch (compType) {
			case TINYGLTF_COMPONENT_TYPE_BYTE:
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:  return 1;
			case TINYGLTF_COMPONENT_TYPE_SHORT:
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: return 2;
			case TINYGLTF_COMPONENT_TYPE_INT:
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
			case TINYGLTF_COMPONENT_TYPE_FLOAT:          return 4;
			default: return 4;
		}
	}

	static int typeComponents(int type) {
		switch (type) {
			case TINYGLTF_TYPE_SCALAR: return 1;
			case TINYGLTF_TYPE_VEC2:   return 2;
			case TINYGLTF_TYPE_VEC3:   return 3;
			case TINYGLTF_TYPE_VEC4:   return 4;
			case TINYGLTF_TYPE_MAT4:   return 16;
			default: return 1;
		}
	}

	static float readComponent(const unsigned char *ptr, int compType, bool normalized) {
		switch (compType) {
			case TINYGLTF_COMPONENT_TYPE_FLOAT: {
				float v; std::memcpy(&v, ptr, sizeof(float)); return v;
			}
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: {
				unsigned char v = *ptr;
				return normalized ? (v / 255.0f) : (float)v;
			}
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
				unsigned short v; std::memcpy(&v, ptr, sizeof(unsigned short));
				return normalized ? (v / 65535.0f) : (float)v;
			}
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: {
				unsigned int v; std::memcpy(&v, ptr, sizeof(unsigned int));
				return (float)v;
			}
			case TINYGLTF_COMPONENT_TYPE_SHORT: {
				short v; std::memcpy(&v, ptr, sizeof(short));
				return normalized ? std::max(v / 32767.0f, -1.0f) : (float)v;
			}
			case TINYGLTF_COMPONENT_TYPE_BYTE: {
				signed char v = *(const signed char*)ptr;
				return normalized ? std::max(v / 127.0f, -1.0f) : (float)v;
			}
			default: return 0.0f;
		}
	}

	std::vector<float> readAccessorFloats(int accessorIdx, int &numCompsOut, bool forceRawInt = false) const {
		std::vector<float> out;
		if (accessorIdx < 0 || accessorIdx >= (int)model.accessors.size()) return out;
		const tinygltf::Accessor &acc = model.accessors[accessorIdx];
		if (acc.bufferView < 0) return out;
		const tinygltf::BufferView &bv = model.bufferViews[acc.bufferView];
		const tinygltf::Buffer &buf = model.buffers[bv.buffer];

		int comps = typeComponents(acc.type);
		numCompsOut = comps;
		int cSize = componentSize(acc.componentType);
		size_t stride = bv.byteStride > 0 ? bv.byteStride : (size_t)(comps * cSize);
		size_t baseOffset = bv.byteOffset + acc.byteOffset;
		bool norm = acc.normalized && !forceRawInt;

		out.resize(acc.count * comps);
		for (size_t i = 0; i < acc.count; ++i) {
			const unsigned char *elem = buf.data.data() + baseOffset + i * stride;
			for (int c = 0; c < comps; ++c) {
				out[i * comps + c] = readComponent(elem + c * cSize, acc.componentType, norm);
			}
		}
		return out;
	}

	void computeSkinMatrices() {
		for (auto &sk : skins) {
			size_t count = std::min<size_t>(sk.joints.size(), MAX_JOINTS);
			sk.jointMatrices.resize(count);
			for (size_t j = 0; j < count; ++j) {
				int jNode = sk.joints[j];
				glm::mat4 g = (jNode >= 0 && jNode < (int)globalTransforms.size()) ? globalTransforms[jNode] : glm::mat4(1.0f);
				sk.jointMatrices[j] = g * sk.inverseBindMatrices[j];
			}
		}
	}

	void computeGlobal(int nodeIdx, const glm::mat4 &parentMat) {
		const GltfNodeState &st = nodes[nodeIdx];
		glm::mat4 local;
		if (st.hasMatrix && !st.animated) {
			local = st.staticMatrix;
		} else {
			local = glm::translate(glm::mat4(1.0f), st.animT) *
					glm::mat4_cast(st.animR) *
					glm::scale(glm::mat4(1.0f), st.animS);
		}
		globalTransforms[nodeIdx] = parentMat * local;
		for (int child : st.children) {
			if (child >= 0 && child < (int)nodes.size()) computeGlobal(child, globalTransforms[nodeIdx]);
		}
	}

	void evaluateNodesOnly(float timeSec, bool wrapTime = true, bool applyCrossfade = false) {
		for (auto &st : nodes) {
			st.animT = st.restT; st.animR = st.restR; st.animS = st.restS;
			st.animated = false;
		}

		if (!animChannels.empty() && duration > 1e-5f) {
			float t = timeSec;
			if (wrapTime) {
				t = fmodf(timeSec, duration);
				if (t < 0.0f) t += duration;
			} else {
				t = glm::clamp(timeSec, 0.0f, duration);
			}

			for (const GltfAnimChannel &ch : animChannels) {
				if (ch.targetNode < 0 || ch.targetNode >= (int)nodes.size()) continue;
				const GltfAnimSampler &sp = animSamplers[ch.samplerIdx];
				if (sp.times.empty() || sp.values.empty()) continue;

				size_t k0 = 0, k1 = 0;
				float frac = 0.0f;
				if (t <= sp.times.front()) {
					k0 = k1 = 0;
				} else if (t >= sp.times.back()) {
					k0 = k1 = sp.times.size() - 1;
				} else {
					auto it = std::upper_bound(sp.times.begin(), sp.times.end(), t);
					k1 = (size_t)(it - sp.times.begin());
					k0 = k1 - 1;
					float dt = sp.times[k1] - sp.times[k0];
					frac = dt > 1e-6f ? (t - sp.times[k0]) / dt : 0.0f;
				}
				if (sp.isStep) frac = 0.0f;

				size_t idx0 = sp.isCubic ? (k0 * 3 + 1) : k0;
				size_t idx1 = sp.isCubic ? (k1 * 3 + 1) : k1;
				GltfNodeState &st = nodes[ch.targetNode];

				if (ch.path == 0 && sp.outComps == 3 && (idx1 + 1) * 3 <= sp.values.size()) {
					glm::vec3 v0(sp.values[idx0 * 3], sp.values[idx0 * 3 + 1], sp.values[idx0 * 3 + 2]);
					glm::vec3 v1(sp.values[idx1 * 3], sp.values[idx1 * 3 + 1], sp.values[idx1 * 3 + 2]);
					st.animT = glm::mix(v0, v1, frac);
					st.animated = true;
				} else if (ch.path == 2 && sp.outComps == 3 && (idx1 + 1) * 3 <= sp.values.size()) {
					glm::vec3 v0(sp.values[idx0 * 3], sp.values[idx0 * 3 + 1], sp.values[idx0 * 3 + 2]);
					glm::vec3 v1(sp.values[idx1 * 3], sp.values[idx1 * 3 + 1], sp.values[idx1 * 3 + 2]);
					st.animS = glm::mix(v0, v1, frac);
					st.animated = true;
				} else if (ch.path == 1 && sp.outComps == 4 && (idx1 + 1) * 4 <= sp.values.size()) {
					glm::quat q0(sp.values[idx0 * 4 + 3], sp.values[idx0 * 4], sp.values[idx0 * 4 + 1], sp.values[idx0 * 4 + 2]);
					glm::quat q1(sp.values[idx1 * 4 + 3], sp.values[idx1 * 4], sp.values[idx1 * 4 + 1], sp.values[idx1 * 4 + 2]);
					q0 = glm::normalize(q0);
					q1 = glm::normalize(q1);
					if (glm::dot(q0, q1) < 0.0f) q1 = -q1;
					st.animR = glm::normalize(glm::slerp(q0, q1, frac));
					st.animated = true;
				}
			}

			if (applyCrossfade && needsLoopCrossfade && wrapTime) {
				float fadeLen = std::min(0.12f, duration * 0.12f);
				if (fadeLen > 1e-4f && t > duration - fadeLen) {
					float w = glm::clamp((t - (duration - fadeLen)) / fadeLen, 0.0f, 1.0f);
					w = w * w * (3.0f - 2.0f * w);
					for (size_t i = 0; i < nodes.size(); ++i) {
						if (hasAnimR[i]) {
							glm::quat q1 = startR[i];
							if (glm::dot(nodes[i].animR, q1) < 0.0f) q1 = -q1;
							nodes[i].animR = glm::normalize(glm::slerp(nodes[i].animR, q1, w));
						}
						if (hasAnimS[i]) nodes[i].animS = glm::mix(nodes[i].animS, startS[i], w);
						if (hasAnimT[i] && (int)i != rootMotionNode) {
							nodes[i].animT = glm::mix(nodes[i].animT, startT[i], w);
						}
					}
				}
			}
		}

		for (int r : rootNodes) {
			if (r >= 0 && r < (int)nodes.size()) computeGlobal(r, glm::mat4(1.0f));
		}
	}

	void computeVertexBounds(glm::vec3 &minB, glm::vec3 &maxB, bool applyRootCancel) {
		minB = glm::vec3(1e30f);
		maxB = glm::vec3(-1e30f);
		glm::mat4 rc = applyRootCancel ? rootCancelMat : glm::mat4(1.0f);

		for (const auto &gp : primitives) {
			for (size_t i = 0; i < gp.restPositions.size(); ++i) {
				glm::vec4 p(gp.restPositions[i], 1.0f);
				glm::vec3 mp;
				if (gp.skinIndex >= 0 && gp.skinIndex < (int)skins.size()) {
					const auto &jm = skins[gp.skinIndex].jointMatrices;
					auto safeM = [&](int idx) { return (idx >= 0 && idx < (int)jm.size()) ? jm[idx] : glm::mat4(1.0f); };
					glm::mat4 skinM = gp.restWeights[i].x * safeM(gp.restJoints[i].x) +
									  gp.restWeights[i].y * safeM(gp.restJoints[i].y) +
									  gp.restWeights[i].z * safeM(gp.restJoints[i].z) +
									  gp.restWeights[i].w * safeM(gp.restJoints[i].w);
					mp = glm::vec3(rc * skinM * p);
				} else {
					mp = glm::vec3(rc * globalTransforms[gp.nodeIndex] * p);
				}
				minB = glm::min(minB, mp);
				maxB = glm::max(maxB, mp);
			}
		}
	}

	void detectRootMotion(float rawHeight) {
		hasRootMotion = false;
		rootMotionNode = -1;
		rootRefModelXZ = glm::vec2(0.0f);
		rootEndModelXZ = glm::vec2(0.0f);

		if (animChannels.empty() || duration <= 1e-4f || nodes.empty()) return;

		std::vector<int> candidates;
		if (!skins.empty() && !skins[0].joints.empty()) {
			std::vector<bool> isJoint(nodes.size(), false);
			for (int j : skins[0].joints) {
				if (j >= 0 && j < (int)nodes.size()) isJoint[j] = true;
			}
			std::vector<bool> added(nodes.size(), false);
			for (int j : skins[0].joints) {
				if (j < 0 || j >= (int)nodes.size()) continue;
				int p = parentOf[j];
				if (p < 0 || !isJoint[p]) {
					int cur = j;
					while (cur >= 0 && cur < (int)nodes.size() && !added[cur]) {
						candidates.push_back(cur);
						added[cur] = true;
						cur = parentOf[cur];
					}
				}
			}
		} else {
			candidates = rootNodes;
		}
		if (candidates.empty()) return;

		const int samples = 16;
		std::vector<std::vector<glm::vec2>> posXZ(candidates.size(), std::vector<glm::vec2>(samples + 1));

		for (int s = 0; s <= samples; ++s) {
			float t = duration * (float)s / (float)samples;
			evaluateNodesOnly(t, false, false);
			for (size_t c = 0; c < candidates.size(); ++c) {
				glm::vec3 p(globalTransforms[candidates[c]][3]);
				posXZ[c][s] = glm::vec2(p.x, p.z);
			}
		}

		float bestSpan = 0.0f;
		int bestIdx = -1;
		for (size_t c = 0; c < candidates.size(); ++c) {
			float maxSpan = 0.0f;
			glm::vec2 p0 = posXZ[c][0];
			for (int s = 1; s <= samples; ++s) {
				maxSpan = std::max(maxSpan, glm::length(posXZ[c][s] - p0));
			}
			if (maxSpan > bestSpan + 1e-4f) {
				bestSpan = maxSpan;
				bestIdx = (int)c;
			}
		}

		float threshold = std::max(1e-4f, rawHeight * 0.01f);
		if (bestIdx >= 0 && bestSpan > threshold) {
			hasRootMotion = true;
			rootMotionNode = candidates[bestIdx];
			rootRefModelXZ = posXZ[bestIdx][0];
			rootEndModelXZ = posXZ[bestIdx][samples];
		}
	}

	void detectLoopMismatch() {
		needsLoopCrossfade = false;
		if (animChannels.empty() || duration <= 1e-4f) return;

		size_t n = nodes.size();
		startT.assign(n, glm::vec3(0.0f));
		startR.assign(n, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
		startS.assign(n, glm::vec3(1.0f));
		hasAnimT.assign(n, false);
		hasAnimR.assign(n, false);
		hasAnimS.assign(n, false);

		for (const GltfAnimChannel &ch : animChannels) {
			if (ch.targetNode < 0 || ch.targetNode >= (int)n) continue;
			if (ch.path == 0) hasAnimT[ch.targetNode] = true;
			if (ch.path == 1) hasAnimR[ch.targetNode] = true;
			if (ch.path == 2) hasAnimS[ch.targetNode] = true;
		}

		evaluateNodesOnly(0.0f, false, false);
		for (size_t i = 0; i < n; ++i) {
			startT[i] = nodes[i].animT;
			startR[i] = nodes[i].animR;
			startS[i] = nodes[i].animS;
		}

		evaluateNodesOnly(duration, false, false);
		for (size_t i = 0; i < n; ++i) {
			if (hasAnimR[i]) {
				float d = fabsf(glm::dot(glm::normalize(startR[i]), glm::normalize(nodes[i].animR)));
				if (d < 0.990f) {
					needsLoopCrossfade = true;
					return;
				}
			}
		}
	}

	void skinVerticesNow() {
		const glm::mat4 baseM = normalizeMat * rootCancelMat;
		skinBaseScratch.resize(skins.size());
		for (size_t s = 0; s < skins.size(); ++s) {
			const auto &jm = skins[s].jointMatrices;
			skinBaseScratch[s].resize(jm.size());
			for (size_t j = 0; j < jm.size(); ++j) {
				skinBaseScratch[s][j] = baseM * jm[j];
			}
		}

		skinnedPos.resize(rtVerts.size());
		for (size_t i = 0; i < rtVerts.size(); ++i) {
			const CpuSkinVert &v = rtVerts[i];
			glm::vec4 p(v.pos, 1.0f);
			if (v.skinIndex >= 0 && v.skinIndex < (int)skinBaseScratch.size()) {
				const auto &sb = skinBaseScratch[v.skinIndex];
				int sz = (int)sb.size();
				glm::vec3 out(0.0f);
				if (v.weights.x > 0.0f) out += v.weights.x * glm::vec3(((v.joints.x >= 0 && v.joints.x < sz) ? sb[v.joints.x] : baseM) * p);
				if (v.weights.y > 0.0f) out += v.weights.y * glm::vec3(((v.joints.y >= 0 && v.joints.y < sz) ? sb[v.joints.y] : baseM) * p);
				if (v.weights.z > 0.0f) out += v.weights.z * glm::vec3(((v.joints.z >= 0 && v.joints.z < sz) ? sb[v.joints.z] : baseM) * p);
				if (v.weights.w > 0.0f) out += v.weights.w * glm::vec3(((v.joints.w >= 0 && v.joints.w < sz) ? sb[v.joints.w] : baseM) * p);
				skinnedPos[i] = out;
			} else {
				glm::mat4 nm = (v.nodeIndex >= 0 && v.nodeIndex < (int)globalTransforms.size())
					? (baseM * globalTransforms[v.nodeIndex]) : baseM;
				skinnedPos[i] = glm::vec3(nm * p);
			}
		}
	}

	void buildDynamicBlas(BvhScene &bvh) {
		if (!loaded || rtTris.empty()) return;
		skinVerticesNow();

		std::vector<glm::vec3> triVerts;
		triVerts.reserve(rtTris.size() * 3);
		for (const glm::ivec3 &t : rtTris) {
			triVerts.push_back(skinnedPos[t.x]);
			triVerts.push_back(skinnedPos[t.y]);
			triVerts.push_back(skinnedPos[t.z]);
		}

		std::vector<int> order;
		blas = bvh.addBlas(triVerts, &order);

		std::vector<glm::ivec3> reordered(order.size());
		for (size_t i = 0; i < order.size(); ++i) reordered[i] = rtTris[order[i]];
		rtTris = std::move(reordered);
		lastBlasAnimTime = -1e30f;
	}

	void buildStaticBlas(BvhScene &bvh) {
		buildDynamicBlas(bvh);
		rtVerts.clear();    rtVerts.shrink_to_fit();
		rtTris.clear();     rtTris.shrink_to_fit();
		skinnedPos.clear(); skinnedPos.shrink_to_fit();
	}

	bool refitDynamicBlas(BvhScene &bvh, float animTime) {
		if (!loaded || blas.rootNode < 0 || rtTris.empty()) return false;
		if (fabsf(animTime - lastBlasAnimTime) < 1e-6f) return false;
		lastBlasAnimTime = animTime;

		skinVerticesNow();
		for (int i = 0; i < blas.triCount; ++i) {
			const glm::ivec3 &t = rtTris[i];
			const glm::vec3 &p0 = skinnedPos[t.x];
			const glm::vec3 &p1 = skinnedPos[t.y];
			const glm::vec3 &p2 = skinnedPos[t.z];
			GpuTri &gt = bvh.blasTris[blas.triStart + i];
			gt.v0 = glm::vec4(p0, 0.0f);
			gt.e1 = glm::vec4(p1 - p0, 0.0f);
			gt.e2 = glm::vec4(p2 - p0, 0.0f);
		}
		bvh.refitBlas(blas);
		return true;
	}

	bool load(const std::string &filename, float targetHeight, float maxHalfSpanCap = 0.0f) {
		targetHeightWorld = targetHeight;
		actualHeightWorld = targetHeight;
		std::string fullPath;
		if (!findFile(ASSET_DIRS, filename, fullPath)) {
			std::cerr << "WARNING: GLB asset '" << filename << "' not found." << std::endl;
			return false;
		}

		tinygltf::TinyGLTF loader;
		std::string err, warn;
		bool ok = false;
		if (fullPath.size() >= 4 && fullPath.substr(fullPath.size() - 4) == ".glb") {
			ok = loader.LoadBinaryFromFile(&model, &err, &warn, fullPath);
		} else {
			ok = loader.LoadASCIIFromFile(&model, &err, &warn, fullPath);
		}
		if (!warn.empty()) std::cout << "glTF warn (" << filename << "): " << warn << std::endl;
		if (!err.empty())  std::cerr << "glTF err  (" << filename << "): " << err << std::endl;
		if (!ok) return false;

		glTextures.assign(model.textures.size(), 0);
		glm::vec3 texSum(0.0f);
		int texCount = 0;
		for (size_t t = 0; t < model.textures.size(); ++t) {
			int imgIdx = model.textures[t].source;
			if (imgIdx < 0 || imgIdx >= (int)model.images.size()) continue;
			const tinygltf::Image &img = model.images[imgIdx];
			if (img.image.empty() || img.width <= 0 || img.height <= 0) continue;

			if (img.component >= 3) {
				glm::vec3 s(0.0f);
				int cnt = 0;
				int step = std::max(1, (img.width * img.height) / 256);
				for (int px = 0; px < img.width * img.height; px += step) {
					int base = px * img.component;
					float r = img.image[base + 0] / 255.0f;
					float g = img.image[base + 1] / 255.0f;
					float b = img.image[base + 2] / 255.0f;
					s += glm::vec3(powf(r, 2.2f), powf(g, 2.2f), powf(b, 2.2f));
					cnt++;
				}
				if (cnt > 0) { texSum += s / (float)cnt; texCount++; }
			}

			GLuint tex = 0;
			glGenTextures(1, &tex);
			glBindTexture(GL_TEXTURE_2D, tex);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

			GLenum format = GL_RGBA, internalFmt = GL_SRGB8_ALPHA8;
			if (img.component == 3) { format = GL_RGB; internalFmt = GL_SRGB8; }
			else if (img.component == 1) { format = GL_RED; internalFmt = GL_R8; }

			glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, img.width, img.height, 0, format, GL_UNSIGNED_BYTE, img.image.data());
			glGenerateMipmap(GL_TEXTURE_2D);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTextures[t] = tex;
		}
		if (texCount > 0) {
			avgLinearColor = texSum / (float)texCount;
			hasAvgColor = true;
		}

		nodes.resize(model.nodes.size());
		parentOf.assign(model.nodes.size(), -1);
		globalTransforms.assign(model.nodes.size(), glm::mat4(1.0f));

		for (size_t i = 0; i < model.nodes.size(); ++i) {
			const tinygltf::Node &n = model.nodes[i];
			GltfNodeState &st = nodes[i];
			st.children = n.children;
			for (int ch : n.children) {
				if (ch >= 0 && ch < (int)parentOf.size()) parentOf[ch] = (int)i;
			}
			if (n.matrix.size() == 16) {
				st.hasMatrix = true;
				for (int m = 0; m < 16; ++m) st.staticMatrix[m / 4][m % 4] = (float)n.matrix[m];
			} else {
				if (n.translation.size() == 3)
					st.restT = glm::vec3((float)n.translation[0], (float)n.translation[1], (float)n.translation[2]);
				if (n.rotation.size() == 4)
					st.restR = glm::normalize(glm::quat((float)n.rotation[3], (float)n.rotation[0], (float)n.rotation[1], (float)n.rotation[2]));
				if (n.scale.size() == 3)
					st.restS = glm::vec3((float)n.scale[0], (float)n.scale[1], (float)n.scale[2]);
			}
			st.animT = st.restT; st.animR = st.restR; st.animS = st.restS;
		}

		if (!model.scenes.empty()) {
			int sc = model.defaultScene >= 0 ? model.defaultScene : 0;
			rootNodes = model.scenes[sc].nodes;
		} else {
			for (size_t i = 0; i < parentOf.size(); ++i) if (parentOf[i] < 0) rootNodes.push_back((int)i);
		}

		skins.resize(model.skins.size());
		for (size_t s = 0; s < model.skins.size(); ++s) {
			const tinygltf::Skin &sk = model.skins[s];
			skins[s].joints = sk.joints;
			size_t jc = sk.joints.size();
			skins[s].inverseBindMatrices.assign(jc, glm::mat4(1.0f));
			skins[s].jointMatrices.assign(std::min<size_t>(jc, MAX_JOINTS), glm::mat4(1.0f));
			if (sk.inverseBindMatrices >= 0) {
				int comps = 0;
				std::vector<float> mats = readAccessorFloats(sk.inverseBindMatrices, comps);
				for (size_t j = 0; j < jc && (j + 1) * 16 <= mats.size(); ++j) {
					std::memcpy(glm::value_ptr(skins[s].inverseBindMatrices[j]), &mats[j * 16], 16 * sizeof(float));
				}
			}
		}

		duration = 0.0f;
		if (!model.animations.empty()) {
			const tinygltf::Animation &anim = model.animations[0];
			animSamplers.resize(anim.samplers.size());
			for (size_t i = 0; i < anim.samplers.size(); ++i) {
				const tinygltf::AnimationSampler &src = anim.samplers[i];
				int inC = 0, outC = 0;
				animSamplers[i].times  = readAccessorFloats(src.input, inC);
				animSamplers[i].values = readAccessorFloats(src.output, outC);
				animSamplers[i].outComps = outC;
				animSamplers[i].isStep  = (src.interpolation == "STEP");
				animSamplers[i].isCubic = (src.interpolation == "CUBICSPLINE");
				if (!animSamplers[i].times.empty()) {
					duration = std::max(duration, animSamplers[i].times.back());
				}
			}
			for (const tinygltf::AnimationChannel &ch : anim.channels) {
				if (ch.target_node < 0 || ch.sampler < 0 || ch.sampler >= (int)animSamplers.size()) continue;
				int pathCode = -1;
				if (ch.target_path == "translation") pathCode = 0;
				else if (ch.target_path == "rotation") pathCode = 1;
				else if (ch.target_path == "scale") pathCode = 2;
				if (pathCode >= 0) {
					GltfAnimChannel ac;
					ac.targetNode = ch.target_node;
					ac.samplerIdx = ch.sampler;
					ac.path = pathCode;
					animChannels.push_back(ac);
				}
			}
		}

		glm::vec3 matColorSum(0.0f);
		int matColorCount = 0;

		for (size_t nodeIdx = 0; nodeIdx < model.nodes.size(); ++nodeIdx) {
			const tinygltf::Node &node = model.nodes[nodeIdx];
			if (node.mesh < 0 || node.mesh >= (int)model.meshes.size()) continue;
			const tinygltf::Mesh &mesh = model.meshes[node.mesh];

			for (const tinygltf::Primitive &prim : mesh.primitives) {
				if (prim.mode != -1 && prim.mode != TINYGLTF_MODE_TRIANGLES) continue;
				auto posIt = prim.attributes.find("POSITION");
				if (posIt == prim.attributes.end()) continue;

				int posC = 0, nrmC = 0, colC = 0, uvC = 0, jntC = 0, wgtC = 0;
				std::vector<float> pos = readAccessorFloats(posIt->second, posC);
				size_t vCount = pos.size() / 3;
				if (vCount == 0) continue;

				std::vector<float> nrm, col, uvs, jnts, wgts;
				if (prim.attributes.count("NORMAL"))     nrm  = readAccessorFloats(prim.attributes.at("NORMAL"), nrmC);
				if (prim.attributes.count("COLOR_0"))    col  = readAccessorFloats(prim.attributes.at("COLOR_0"), colC);
				if (prim.attributes.count("TEXCOORD_0")) uvs  = readAccessorFloats(prim.attributes.at("TEXCOORD_0"), uvC);
				if (prim.attributes.count("JOINTS_0"))   jnts = readAccessorFloats(prim.attributes.at("JOINTS_0"), jntC, true);
				if (prim.attributes.count("WEIGHTS_0"))  wgts = readAccessorFloats(prim.attributes.at("WEIGHTS_0"), wgtC);

				std::vector<unsigned int> indices;
				if (prim.indices >= 0) {
					int ic = 0;
					std::vector<float> idxF = readAccessorFloats(prim.indices, ic, true);
					indices.resize(idxF.size());
					for (size_t i = 0; i < idxF.size(); ++i) indices[i] = (unsigned int)(idxF[i] + 0.5f);
				}

				if (nrm.size() < vCount * 3) {
					nrm.assign(vCount * 3, 0.0f);
					size_t triCount = indices.empty() ? (vCount / 3) : (indices.size() / 3);
					for (size_t t = 0; t < triCount; ++t) {
						unsigned int i0 = indices.empty() ? (unsigned int)(t * 3 + 0) : indices[t * 3 + 0];
						unsigned int i1 = indices.empty() ? (unsigned int)(t * 3 + 1) : indices[t * 3 + 1];
						unsigned int i2 = indices.empty() ? (unsigned int)(t * 3 + 2) : indices[t * 3 + 2];
						if (i0 >= vCount || i1 >= vCount || i2 >= vCount) continue;
						glm::vec3 p0(pos[i0 * 3], pos[i0 * 3 + 1], pos[i0 * 3 + 2]);
						glm::vec3 p1(pos[i1 * 3], pos[i1 * 3 + 1], pos[i1 * 3 + 2]);
						glm::vec3 p2(pos[i2 * 3], pos[i2 * 3 + 1], pos[i2 * 3 + 2]);
						glm::vec3 fn = glm::cross(p1 - p0, p2 - p0);
						for (unsigned int idx : { i0, i1, i2 }) {
							nrm[idx * 3 + 0] += fn.x; nrm[idx * 3 + 1] += fn.y; nrm[idx * 3 + 2] += fn.z;
						}
					}
					for (size_t i = 0; i < vCount; ++i) {
						glm::vec3 nn(nrm[i * 3], nrm[i * 3 + 1], nrm[i * 3 + 2]);
						nn = glm::length(nn) > 1e-6f ? glm::normalize(nn) : glm::vec3(0, 1, 0);
						nrm[i * 3] = nn.x; nrm[i * 3 + 1] = nn.y; nrm[i * 3 + 2] = nn.z;
					}
				}

				GltfPrimitive gp;
				gp.nodeIndex = (int)nodeIdx;
				gp.skinIndex = (node.skin >= 0 && !jnts.empty() && !wgts.empty()) ? node.skin : -1;
				gp.vertexCount = (GLsizei)vCount;
				gp.indexCount = (GLsizei)indices.size();
				gp.restIndices = indices;

				if (prim.material >= 0 && prim.material < (int)model.materials.size()) {
					const tinygltf::Material &mat = model.materials[prim.material];
					gp.doubleSided = mat.doubleSided;
					const auto &bcf = mat.pbrMetallicRoughness.baseColorFactor;
					if (bcf.size() >= 3) {
						gp.baseColorFactor = glm::vec3((float)bcf[0], (float)bcf[1], (float)bcf[2]);
						matColorSum += gp.baseColorFactor;
						matColorCount++;
					}
					int texIdx = mat.pbrMetallicRoughness.baseColorTexture.index;
					if (texIdx >= 0 && texIdx < (int)glTextures.size()) gp.albedoTex = glTextures[texIdx];
				}

				std::vector<float> interleaved;
				interleaved.reserve(vCount * 19);
				gp.restPositions.resize(vCount);
				gp.restJoints.resize(vCount);
				gp.restWeights.resize(vCount);

				for (size_t i = 0; i < vCount; ++i) {
					glm::vec3 P(pos[i * 3], pos[i * 3 + 1], pos[i * 3 + 2]);
					glm::vec3 N(nrm[i * 3], nrm[i * 3 + 1], nrm[i * 3 + 2]);
					glm::vec3 C(1.0f);
					if (colC >= 3 && (i + 1) * colC <= col.size()) {
						C = glm::vec3(col[i * colC], col[i * colC + 1], col[i * colC + 2]);
					}
					glm::vec2 UV(0.0f);
					if (uvC >= 2 && (i + 1) * uvC <= uvs.size()) {
						UV = glm::vec2(uvs[i * uvC], uvs[i * uvC + 1]);
					}
					glm::ivec4 J(0);
					glm::vec4 W(1.0f, 0.0f, 0.0f, 0.0f);
					if (gp.skinIndex >= 0 && (i + 1) * 4 <= jnts.size() && (i + 1) * 4 <= wgts.size()) {
						J = glm::ivec4((int)(jnts[i * 4] + 0.5f), (int)(jnts[i * 4 + 1] + 0.5f), (int)(jnts[i * 4 + 2] + 0.5f), (int)(jnts[i * 4 + 3] + 0.5f));
						J = glm::clamp(J, glm::ivec4(0), glm::ivec4(MAX_JOINTS - 1));
						W = glm::vec4(wgts[i * 4], wgts[i * 4 + 1], wgts[i * 4 + 2], wgts[i * 4 + 3]);
						float wsum = W.x + W.y + W.z + W.w;
						if (wsum > 1e-5f) W /= wsum;
						else W = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
					}

					gp.restPositions[i] = P;
					gp.restJoints[i] = J;
					gp.restWeights[i] = W;

					interleaved.push_back(P.x); interleaved.push_back(P.y); interleaved.push_back(P.z);
					interleaved.push_back(N.x); interleaved.push_back(N.y); interleaved.push_back(N.z);
					interleaved.push_back(C.x); interleaved.push_back(C.y); interleaved.push_back(C.z);
					interleaved.push_back(UV.x); interleaved.push_back(UV.y);
					interleaved.push_back((float)J.x); interleaved.push_back((float)J.y); interleaved.push_back((float)J.z); interleaved.push_back((float)J.w);
					interleaved.push_back(W.x); interleaved.push_back(W.y); interleaved.push_back(W.z); interleaved.push_back(W.w);
				}

				glGenVertexArrays(1, &gp.vao);
				glGenBuffers(1, &gp.vbo);
				glBindVertexArray(gp.vao);
				glBindBuffer(GL_ARRAY_BUFFER, gp.vbo);
				glBufferData(GL_ARRAY_BUFFER, interleaved.size() * sizeof(float), interleaved.data(), GL_STATIC_DRAW);

				if (!indices.empty()) {
					glGenBuffers(1, &gp.ebo);
					glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gp.ebo);
					glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);
				}

				const GLsizei stride = 19 * sizeof(float);
				glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)(0 * sizeof(float)));
				glEnableVertexAttribArray(0);
				glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
				glEnableVertexAttribArray(1);
				glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float)));
				glEnableVertexAttribArray(2);
				glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, stride, (void*)(9 * sizeof(float)));
				glEnableVertexAttribArray(3);
				glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, (void*)(11 * sizeof(float)));
				glEnableVertexAttribArray(4);
				glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, (void*)(15 * sizeof(float)));
				glEnableVertexAttribArray(5);
				glBindVertexArray(0);

				primitives.push_back(std::move(gp));
			}
		}

		if (!hasAvgColor && matColorCount > 0) {
			avgLinearColor = matColorSum / (float)matColorCount;
			hasAvgColor = true;
		}

		loaded = !primitives.empty();
		if (!loaded) return false;

		evaluateNodesOnly(0.0f, false, false);
		computeSkinMatrices();
		glm::vec3 b0Min, b0Max;
		computeVertexBounds(b0Min, b0Max, false);
		float rawHeight = std::max(0.0f, b0Max.y - b0Min.y);

		detectRootMotion(rawHeight);
		detectLoopMismatch();

		update(0.0f);
		glm::vec3 frame0Min, frame0Max;
		computeVertexBounds(frame0Min, frame0Max, true);
		glm::vec2 centerXZ(0.5f * (frame0Min.x + frame0Max.x), 0.5f * (frame0Min.z + frame0Max.z));

		float minY = frame0Min.y, maxY = frame0Max.y;
		float halfSpan = std::max({
			fabsf(frame0Max.x - centerXZ.x), fabsf(frame0Min.x - centerXZ.x),
			fabsf(frame0Max.z - centerXZ.y), fabsf(frame0Min.z - centerXZ.y)
		});

		const int spanSamples = (duration > 1e-4f) ? 8 : 1;
		for (int s = 1; s < spanSamples; ++s) {
			update(duration * (float)s / (float)spanSamples);
			glm::vec3 mn, mx;
			computeVertexBounds(mn, mx, true);
			minY = std::min(minY, mn.y);
			maxY = std::max(maxY, mx.y);
			halfSpan = std::max({
				halfSpan,
				fabsf(mx.x - centerXZ.x), fabsf(mn.x - centerXZ.x),
				fabsf(mx.z - centerXZ.y), fabsf(mn.z - centerXZ.y)
			});
		}

		float h = maxY - minY;
		if (h > 1e-4f) {
			normalizeScale = targetHeight / h;
			if (maxHalfSpanCap > 0.0f && halfSpan * normalizeScale > maxHalfSpanCap) {
				normalizeScale = maxHalfSpanCap / halfSpan;
			}
			normalizeMat = glm::scale(glm::mat4(1.0f), glm::vec3(normalizeScale)) *
						   glm::translate(glm::mat4(1.0f), glm::vec3(-centerXZ.x, -minY, -centerXZ.y));
			maxHalfSpanXZ = halfSpan * normalizeScale;
			actualHeightWorld = h * normalizeScale;
		}

		if (hasRootMotion && duration > 1e-4f) {
			naturalCycleDist = glm::length(rootEndModelXZ - rootRefModelXZ) * normalizeScale;
			naturalSpeed = naturalCycleDist / duration;
		} else {
			naturalCycleDist = 0.0f;
			naturalSpeed = 0.0f;
		}

		update(0.0f);

		// Gather unified CPU skinning vertices & triangle indices for real-triangle BVH
		rtVerts.clear();
		rtTris.clear();
		for (const auto &gp : primitives) {
			int vBase = (int)rtVerts.size();
			size_t vCount = gp.restPositions.size();
			rtVerts.reserve(rtVerts.size() + vCount);
			for (size_t i = 0; i < vCount; ++i) {
				CpuSkinVert cv;
				cv.pos = gp.restPositions[i];
				cv.joints = gp.restJoints[i];
				cv.weights = gp.restWeights[i];
				cv.skinIndex = gp.skinIndex;
				cv.nodeIndex = gp.nodeIndex;
				rtVerts.push_back(cv);
			}
			if (!gp.restIndices.empty()) {
				size_t triCount = gp.restIndices.size() / 3;
				for (size_t t = 0; t < triCount; ++t) {
					unsigned int i0 = gp.restIndices[t * 3 + 0];
					unsigned int i1 = gp.restIndices[t * 3 + 1];
					unsigned int i2 = gp.restIndices[t * 3 + 2];
					if (i0 < vCount && i1 < vCount && i2 < vCount && i0 != i1 && i1 != i2 && i2 != i0) {
						rtTris.push_back(glm::ivec3(vBase + (int)i0, vBase + (int)i1, vBase + (int)i2));
					}
				}
			} else {
				size_t triCount = vCount / 3;
				for (size_t t = 0; t < triCount; ++t) {
					rtTris.push_back(glm::ivec3(vBase + (int)(t * 3), vBase + (int)(t * 3 + 1), vBase + (int)(t * 3 + 2)));
				}
			}
		}

		// Fit per-bone capsules for animated characters
		jointVolumes.clear();
		if (!skins.empty() && !skins[0].joints.empty() && !skins[0].jointMatrices.empty()) {
			const auto &jm0 = skins[0].jointMatrices;
			const size_t nj = std::min<size_t>(skins[0].joints.size(), std::min<size_t>(jm0.size(), (size_t)MAX_JOINTS));
			const glm::mat4 base0 = normalizeMat * rootCancelMat;

			std::vector<int> nodeToJoint(nodes.size(), -1);
			for (size_t j = 0; j < nj; ++j) {
				int jn = skins[0].joints[j];
				if (jn >= 0 && jn < (int)nodes.size()) nodeToJoint[jn] = (int)j;
			}
			std::vector<int> parentJoint(nj, -1);
			for (size_t j = 0; j < nj; ++j) {
				int jn = skins[0].joints[j];
				int cur = (jn >= 0 && jn < (int)parentOf.size()) ? parentOf[jn] : -1;
				int guard = 0;
				while (cur >= 0 && cur < (int)nodes.size() && guard++ < (int)nodes.size()) {
					if (nodeToJoint[cur] >= 0) { parentJoint[j] = nodeToJoint[cur]; break; }
					cur = parentOf[cur];
				}
			}

			std::vector<glm::vec3> sumPos(nj, glm::vec3(0.0f));
			std::vector<int> vCnt(nj, 0);
			for (const auto &gp : primitives) {
				if (gp.skinIndex != 0) continue;
				for (size_t i = 0; i < gp.restPositions.size(); ++i) {
					int bestC = 0;
					float bestW = gp.restWeights[i].x;
					if (gp.restWeights[i].y > bestW) { bestW = gp.restWeights[i].y; bestC = 1; }
					if (gp.restWeights[i].z > bestW) { bestW = gp.restWeights[i].z; bestC = 2; }
					if (gp.restWeights[i].w > bestW) { bestW = gp.restWeights[i].w; bestC = 3; }
					int j = gp.restJoints[i][bestC];
					if (bestW > 0.25f && j >= 0 && j < (int)nj) {
						sumPos[j] += gp.restPositions[i];
						vCnt[j]++;
					}
				}
			}

			std::vector<glm::vec3> bindCenter(nj, glm::vec3(0.0f));
			std::vector<glm::vec3> worldCenter0(nj, glm::vec3(0.0f));
			for (size_t j = 0; j < nj; ++j) {
				if (vCnt[j] > 0) {
					bindCenter[j] = sumPos[j] / (float)vCnt[j];
					worldCenter0[j] = glm::vec3(base0 * jm0[j] * glm::vec4(bindCenter[j], 1.0f));
				}
			}

			std::vector<glm::vec3> boneAxis(nj, glm::vec3(0.0f, 1.0f, 0.0f));
			for (size_t j = 0; j < nj; ++j) {
				int pj = parentJoint[j];
				if (pj >= 0 && vCnt[pj] > 0) {
					glm::vec3 axis = worldCenter0[j] - worldCenter0[pj];
					float alen = glm::length(axis);
					if (alen > 1e-4f) boneAxis[j] = axis / alen;
				}
			}

			std::vector<float> sumPerpSq(nj, 0.0f);
			std::vector<float> minProj(nj, 1e30f);
			std::vector<float> maxProj(nj, -1e30f);
			for (const auto &gp : primitives) {
				if (gp.skinIndex != 0) continue;
				for (size_t i = 0; i < gp.restPositions.size(); ++i) {
					int bestC = 0;
					float bestW = gp.restWeights[i].x;
					if (gp.restWeights[i].y > bestW) { bestW = gp.restWeights[i].y; bestC = 1; }
					if (gp.restWeights[i].z > bestW) { bestW = gp.restWeights[i].z; bestC = 2; }
					if (gp.restWeights[i].w > bestW) { bestW = gp.restWeights[i].w; bestC = 3; }
					int j = gp.restJoints[i][bestC];
					if (bestW > 0.25f && j >= 0 && j < (int)nj && vCnt[j] > 0) {
						glm::vec3 wp = glm::vec3(base0 * jm0[j] * glm::vec4(gp.restPositions[i], 1.0f));
						glm::vec3 d = wp - worldCenter0[j];
						float proj = glm::dot(d, boneAxis[j]);
						minProj[j] = std::min(minProj[j], proj);
						maxProj[j] = std::max(maxProj[j], proj);
						glm::vec3 perp = d - boneAxis[j] * proj;
						sumPerpSq[j] += glm::dot(perp, perp);
					}
				}
			}

			struct Cand { int j; float r; float score; };
			std::vector<Cand> cands;
			for (size_t j = 0; j < nj; ++j) {
				if (vCnt[j] < 8) continue;
				float r = sqrtf(sumPerpSq[j] / (float)vCnt[j]) * 1.05f;
				if (r < 2.2f) continue;
				float span = std::max(0.0f, maxProj[j] - minProj[j]);
				Cand c;
				c.j = (int)j;
				c.r = glm::clamp(r, 3.5f, actualHeightWorld * 0.22f);
				c.score = (c.r + span * 0.35f) * sqrtf((float)vCnt[j]);
				cands.push_back(c);
			}
			std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.score > b.score; });

			for (const Cand &c : cands) {
				if ((int)jointVolumes.size() >= 10) break;
				bool tooClose = false;
				for (const JointVolume &ex : jointVolumes) {
					float dWorld = glm::length(worldCenter0[c.j] - worldCenter0[ex.jointIndex]);
					if (dWorld < ex.worldRadius * 0.45f) { tooClose = true; break; }
				}
				if (tooClose) continue;

				float lo = minProj[c.j] + c.r * 0.85f;
				float hi = maxProj[c.j] - c.r * 0.85f;
				glm::vec3 wA, wB;
				if (hi <= lo) {
					float mid = 0.5f * (minProj[c.j] + maxProj[c.j]);
					wA = wB = worldCenter0[c.j] + boneAxis[c.j] * mid;
				} else {
					wA = worldCenter0[c.j] + boneAxis[c.j] * lo;
					wB = worldCenter0[c.j] + boneAxis[c.j] * hi;
				}

				glm::mat4 M0 = base0 * jm0[c.j];
				JointVolume jv;
				jv.jointIndex = c.j;
				jv.worldRadius = c.r;
				if (fabsf(glm::determinant(M0)) > 1e-12f) {
					glm::mat4 invM0 = glm::inverse(M0);
					jv.bindA = glm::vec3(invM0 * glm::vec4(wA, 1.0f));
					jv.bindB = glm::vec3(invM0 * glm::vec4(wB, 1.0f));
				} else {
					jv.bindA = jv.bindB = bindCenter[c.j];
				}
				jointVolumes.push_back(jv);
			}
		}

		for (auto &gp : primitives) {
			gp.restPositions.clear(); gp.restPositions.shrink_to_fit();
			gp.restJoints.clear();    gp.restJoints.shrink_to_fit();
			gp.restWeights.clear();   gp.restWeights.shrink_to_fit();
			gp.restIndices.clear();   gp.restIndices.shrink_to_fit();
		}

		std::cout << "Loaded GLB '" << filename << "' (" << fullPath << "): " << rtTris.size()
				  << " RT triangles (h=" << actualHeightWorld << ", rXZ=" << maxHalfSpanXZ << ")." << std::endl;
		
				  
		return true;
	}

	void update(float timeSec) {
		if (!loaded) return;
		evaluateNodesOnly(timeSec, true, true);

		if (hasRootMotion && rootMotionNode >= 0 && rootMotionNode < (int)globalTransforms.size()) {
			glm::vec3 curRoot(globalTransforms[rootMotionNode][3]);
			glm::vec2 deltaXZ(curRoot.x - rootRefModelXZ.x, curRoot.z - rootRefModelXZ.y);
			rootCancelMat = glm::translate(glm::mat4(1.0f), glm::vec3(-deltaXZ.x, 0.0f, -deltaXZ.y));
		} else {
			rootCancelMat = glm::mat4(1.0f);
		}
		computeSkinMatrices();
	}

	void appendRTCapsules(const glm::mat4 &worldModel, const glm::vec3 &fallbackLinearColor,
						  RTScene &rt, int maxCaps, int ownerId) const {
		if (!loaded) return;
		glm::vec3 col = hasAvgColor ? avgLinearColor : fallbackLinearColor;
		glm::mat4 baseM = worldModel * normalizeMat * rootCancelMat;

		if (!jointVolumes.empty() && !skins.empty() && !skins[0].jointMatrices.empty()) {
			const auto &jm = skins[0].jointMatrices;
			int emitted = 0;
			for (size_t k = 0; k < jointVolumes.size() && emitted < maxCaps; ++k) {
				const JointVolume &jv = jointVolumes[k];
				int ji = jv.jointIndex;
				glm::mat4 m = (ji >= 0 && ji < (int)jm.size()) ? jm[ji] : glm::mat4(1.0f);
				glm::vec3 wA = glm::vec3(baseM * m * glm::vec4(jv.bindA, 1.0f));
				glm::vec3 wB = glm::vec3(baseM * m * glm::vec4(jv.bindB, 1.0f));
				rt.addCapsule(wA, wB, jv.worldRadius, col, 0, ownerId);
				emitted++;
			}
			return;
		}

		glm::vec3 basePos = glm::vec3(worldModel[3]);
		rt.addCapsule(basePos + glm::vec3(0.0f, actualHeightWorld * 0.18f, 0.0f),
					  basePos + glm::vec3(0.0f, actualHeightWorld * 0.82f, 0.0f),
					  glm::clamp(actualHeightWorld * 0.16f, 12.0f, 22.0f), col, 0, ownerId);
	}
};

enum Material { MAT_VERTEX = 0, MAT_GROUND = 1, MAT_ROCK = 2, MAT_CACTUS = 3, MAT_EMISSIVE = 4, MAT_GLTF = 5, MAT_ICE = 6 };
static const int NUM_TEXTURES = 7;

// ===========================================================================
// POST PROCESSOR (SSAO + SELECTIVE HDR BLOOM + ACES)
// ===========================================================================
struct PostProcessor {
	GLuint sceneFBO = 0, sceneColorTex = 0, sceneNormalTex = 0, sceneDepthTex = 0;
	GLuint bgFBO = 0, bgColorTex = 0;
	GLuint pingpongFBO[2] = { 0, 0 };
	GLuint pingpongTex[2] = { 0, 0 };
	GLuint ssaoFBO = 0, ssaoTex = 0;
	GLuint ssaoBlurFBO = 0, ssaoBlurTex = 0;
	GLuint noiseTex = 0;

	GLuint blurProg = 0, compProg = 0, ssaoProg = 0, ssaoBlurProg = 0, quadVAO = 0;
	std::vector<glm::vec3> ssaoKernel;
	int w = 0, h = 0;

	bool initialize(int width, int height) {
		blurProg     = loadProgram("post.vert", "bloom_blur.frag");
		compProg     = loadProgram("post.vert", "post_composite.frag");
		ssaoProg     = loadProgram("post.vert", "ssao.frag");
		ssaoBlurProg = loadProgram("post.vert", "ssao_blur.frag");
		if (!blurProg || !compProg || !ssaoProg || !ssaoBlurProg) return false;

		glGenVertexArrays(1, &quadVAO);

		unsigned int seed = 1337u;
		ssaoKernel.resize(32);
		for (int i = 0; i < 32; ++i) {
			glm::vec3 s(
				rand01(seed) * 2.0f - 1.0f,
				rand01(seed) * 2.0f - 1.0f,
				0.10f + rand01(seed) * 0.90f
			);
			s = glm::normalize(s);
			s *= rand01(seed);
			float scale = (float)i / 32.0f;
			scale = glm::mix(0.12f, 1.0f, scale * scale);
			ssaoKernel[i] = s * scale;
		}

		std::vector<glm::vec3> noise(16);
		for (int i = 0; i < 16; ++i) {
			noise[i] = glm::normalize(glm::vec3(rand01(seed) * 2.0f - 1.0f, rand01(seed) * 2.0f - 1.0f, 0.0f));
		}
		glGenTextures(1, &noiseTex);
		glBindTexture(GL_TEXTURE_2D, noiseTex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, 4, 4, 0, GL_RGB, GL_FLOAT, &noise[0].x);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

		resize(width, height);
		return true;
	}

	void destroyBuffers() {
		if (sceneFBO)       { glDeleteFramebuffers(1, &sceneFBO); sceneFBO = 0; }
		if (sceneColorTex)  { glDeleteTextures(1, &sceneColorTex); sceneColorTex = 0; }
		if (sceneNormalTex) { glDeleteTextures(1, &sceneNormalTex); sceneNormalTex = 0; }
		if (sceneDepthTex)  { glDeleteTextures(1, &sceneDepthTex); sceneDepthTex = 0; }
		if (bgFBO)          { glDeleteFramebuffers(1, &bgFBO); bgFBO = 0; }
		if (bgColorTex)     { glDeleteTextures(1, &bgColorTex); bgColorTex = 0; }
		if (pingpongFBO[0]) { glDeleteFramebuffers(2, pingpongFBO); pingpongFBO[0] = pingpongFBO[1] = 0; }
		if (pingpongTex[0]) { glDeleteTextures(2, pingpongTex); pingpongTex[0] = pingpongTex[1] = 0; }
		if (ssaoFBO)        { glDeleteFramebuffers(1, &ssaoFBO); ssaoFBO = 0; }
		if (ssaoTex)        { glDeleteTextures(1, &ssaoTex); ssaoTex = 0; }
		if (ssaoBlurFBO)    { glDeleteFramebuffers(1, &ssaoBlurFBO); ssaoBlurFBO = 0; }
		if (ssaoBlurTex)    { glDeleteTextures(1, &ssaoBlurTex); ssaoBlurTex = 0; }
	}

	static GLuint makeTex2D(int tw, int th, GLint internalFmt, GLenum fmt, GLenum type, GLint filter) {
		GLuint t = 0;
		glGenTextures(1, &t);
		glBindTexture(GL_TEXTURE_2D, t);
		glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, tw, th, 0, fmt, type, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		return t;
	}

	void resize(int width, int height) {
		if (width <= 0 || height <= 0) return;
		w = width; h = height;
		destroyBuffers();

		glGenFramebuffers(1, &sceneFBO);
		glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
		sceneColorTex  = makeTex2D(w, h, GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_LINEAR);
		sceneNormalTex = makeTex2D(w, h, GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_NEAREST);
		sceneDepthTex  = makeTex2D(w, h, GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, GL_NEAREST);

		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColorTex, 0);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, sceneNormalTex, 0);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, sceneDepthTex, 0);

		const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		glDrawBuffers(2, bufs);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
			std::cerr << "ERROR: sceneFBO incomplete!" << std::endl;
		}

		glGenFramebuffers(1, &bgFBO);
		glBindFramebuffer(GL_FRAMEBUFFER, bgFBO);
		bgColorTex = makeTex2D(w, h, GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_LINEAR);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bgColorTex, 0);

		int hw = std::max(1, w / 2), hh = std::max(1, h / 2);

		glGenFramebuffers(2, pingpongFBO);
		for (int i = 0; i < 2; ++i) {
			pingpongTex[i] = makeTex2D(hw, hh, GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_LINEAR);
			glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pingpongTex[i], 0);
		}

		glGenFramebuffers(1, &ssaoFBO);
		glBindFramebuffer(GL_FRAMEBUFFER, ssaoFBO);
		ssaoTex = makeTex2D(hw, hh, GL_R16F, GL_RED, GL_FLOAT, GL_LINEAR);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ssaoTex, 0);

		glGenFramebuffers(1, &ssaoBlurFBO);
		glBindFramebuffer(GL_FRAMEBUFFER, ssaoBlurFBO);
		ssaoBlurTex = makeTex2D(hw, hh, GL_R16F, GL_RED, GL_FLOAT, GL_LINEAR);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ssaoBlurTex, 0);

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	void beginScene() {
		glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
		const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		glDrawBuffers(2, bufs);
		glViewport(0, 0, w, h);
		glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	}

	void setColorOnlyTarget(bool colorOnly) {
		if (colorOnly) {
			glDrawBuffer(GL_COLOR_ATTACHMENT0);
		} else {
			const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
			glDrawBuffers(2, bufs);
		}
	}

	void snapshotBackgroundForRefraction() {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneFBO);
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, bgFBO);
		glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
		setColorOnlyTarget(false);
	}

	void finishAndPresent(bool doSSAO, bool doBloom, const glm::mat4 &proj) {
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		glDisable(GL_BLEND);
		glBindVertexArray(quadVAO);

		int hw = std::max(1, w / 2), hh = std::max(1, h / 2);
		glm::mat4 invProj = glm::inverse(proj);

		if (doSSAO) {
			glViewport(0, 0, hw, hh);
			glBindFramebuffer(GL_FRAMEBUFFER, ssaoFBO);
			glUseProgram(ssaoProg);

			glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
			glUniform1i(glGetUniformLocation(ssaoProg, "depthTex"), 0);
			glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, sceneNormalTex);
			glUniform1i(glGetUniformLocation(ssaoProg, "normalTex"), 1);
			glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, noiseTex);
			glUniform1i(glGetUniformLocation(ssaoProg, "noiseTex"), 2);

			glUniform3fv(glGetUniformLocation(ssaoProg, "samples"), 32, &ssaoKernel[0].x);
			glUniformMatrix4fv(glGetUniformLocation(ssaoProg, "proj"), 1, GL_FALSE, &proj[0][0]);
			glUniformMatrix4fv(glGetUniformLocation(ssaoProg, "invProj"), 1, GL_FALSE, &invProj[0][0]);
			glUniform2f(glGetUniformLocation(ssaoProg, "noiseScale"), (float)hw / 4.0f, (float)hh / 4.0f);
			glUniform1f(glGetUniformLocation(ssaoProg, "radius"), 26.0f);
			glUniform1f(glGetUniformLocation(ssaoProg, "bias"), 1.5f);
			glDrawArrays(GL_TRIANGLES, 0, 3);

			glBindFramebuffer(GL_FRAMEBUFFER, ssaoBlurFBO);
			glUseProgram(ssaoBlurProg);
			glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, ssaoTex);
			glUniform1i(glGetUniformLocation(ssaoBlurProg, "ssaoTex"), 0);
			glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
			glUniform1i(glGetUniformLocation(ssaoBlurProg, "depthTex"), 1);
			glUniformMatrix4fv(glGetUniformLocation(ssaoBlurProg, "invProj"), 1, GL_FALSE, &invProj[0][0]);
			glDrawArrays(GL_TRIANGLES, 0, 3);
		}

		if (doBloom) {
			glViewport(0, 0, hw, hh);
			glUseProgram(blurProg);
			glUniform1i(glGetUniformLocation(blurProg, "inputTex"), 0);
			glUniform1f(glGetUniformLocation(blurProg, "threshold"), 1.05f);

			glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[0]);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, sceneColorTex);
			glUniform1i(glGetUniformLocation(blurProg, "passType"), 0);
			glDrawArrays(GL_TRIANGLES, 0, 3);

			for (int i = 0; i < 6; ++i) {
				glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[1]);
				glBindTexture(GL_TEXTURE_2D, pingpongTex[0]);
				glUniform1i(glGetUniformLocation(blurProg, "passType"), 1);
				glDrawArrays(GL_TRIANGLES, 0, 3);

				glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[0]);
				glBindTexture(GL_TEXTURE_2D, pingpongTex[1]);
				glUniform1i(glGetUniformLocation(blurProg, "passType"), 2);
				glDrawArrays(GL_TRIANGLES, 0, 3);
			}
		}

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, w, h);
		glClear(GL_COLOR_BUFFER_BIT);
		glUseProgram(compProg);

		glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, sceneColorTex);
		glUniform1i(glGetUniformLocation(compProg, "sceneTex"), 0);
		glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, pingpongTex[0]);
		glUniform1i(glGetUniformLocation(compProg, "bloomTex"), 1);
		glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, ssaoBlurTex);
		glUniform1i(glGetUniformLocation(compProg, "ssaoTex"), 2);
		glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, sceneNormalTex);
		glUniform1i(glGetUniformLocation(compProg, "normalTex"), 3);

		glUniform1i(glGetUniformLocation(compProg, "bloomEnabled"), doBloom ? 1 : 0);
		glUniform1f(glGetUniformLocation(compProg, "bloomStrength"), 0.8f);
		glUniform1i(glGetUniformLocation(compProg, "ssaoEnabled"), doSSAO ? 1 : 0);
		glUniform1f(glGetUniformLocation(compProg, "ssaoStrength"), 1.05f);
		glDrawArrays(GL_TRIANGLES, 0, 3);

		glBindVertexArray(0);
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_CULL_FACE);
	}

	void cleanup() {
		destroyBuffers();
		if (noiseTex)     glDeleteTextures(1, &noiseTex);
		if (blurProg)     glDeleteProgram(blurProg);
		if (compProg)     glDeleteProgram(compProg);
		if (ssaoProg)     glDeleteProgram(ssaoProg);
		if (ssaoBlurProg) glDeleteProgram(ssaoBlurProg);
		if (quadVAO)      glDeleteVertexArrays(1, &quadVAO);
	}
};

// ===========================================================================
// RENDERER
// ===========================================================================
struct Renderer {
	GLuint programID = 0, skyProgramID = 0, skyVAO = 0;
	GLint viewID = -1, vpID = -1, modelID = -1, jointsID = -1, skinnedID = -1, materialID = -1, tintID = -1;
	GLint shadowPassID = -1, timeID = -1, camID = -1, sunDirID = -1, sunColorID = -1;
	GLint horizonID = -1, zenithID = -1, bounceID = -1, fogID = -1, realmCenterID = -1, realmGroundColorID = -1;
	GLint albedoTexID = -1, hasAlbedoTexID = -1, bgTexID = -1, screenSizeID = -1;
	GLint rtCenterID = -1, rtQualityID = -1, drawOwnerID = -1, numCapsID = -1, capAID = -1, capBID = -1, capColorID = -1;
	GLint texBlasNodesID = -1, texBlasTrisID = -1, texTlasNodesID = -1, texInstancesID = -1, tlasNodeCountID = -1;
	GLint texIDs[NUM_TEXTURES];
	GLint skyInvVPID = -1, skyCamID = -1, skySunDirID = -1, skySunColorID = -1, skyHorizonID = -1, skyZenithID = -1;
	glm::vec2 centers[NUM_REALMS];
	glm::vec3 groundColors[NUM_REALMS];

	bool initialize() {
		programID = loadProgram("realm.vert", "realm.frag");
		skyProgramID = loadProgram("sky.vert", "sky.frag");
		if (!programID || !skyProgramID) return false;

		viewID = glGetUniformLocation(programID, "VIEW");
		vpID = glGetUniformLocation(programID, "VP");
		modelID = glGetUniformLocation(programID, "MODEL");
		jointsID = glGetUniformLocation(programID, "jointMatrices");
		skinnedID = glGetUniformLocation(programID, "skinned");
		materialID = glGetUniformLocation(programID, "material");
		tintID = glGetUniformLocation(programID, "tint");
		shadowPassID = glGetUniformLocation(programID, "shadowPass");
		timeID = glGetUniformLocation(programID, "time");
		camID = glGetUniformLocation(programID, "cameraPos");
		sunDirID = glGetUniformLocation(programID, "sunDir");
		sunColorID = glGetUniformLocation(programID, "sunColor");
		horizonID = glGetUniformLocation(programID, "skyHorizon");
		zenithID = glGetUniformLocation(programID, "skyZenith");
		bounceID = glGetUniformLocation(programID, "groundBounce");
		fogID = glGetUniformLocation(programID, "fogDensity");
		realmCenterID = glGetUniformLocation(programID, "realmCenter");
		realmGroundColorID = glGetUniformLocation(programID, "realmGroundColor");
		albedoTexID = glGetUniformLocation(programID, "texAlbedo");
		hasAlbedoTexID = glGetUniformLocation(programID, "hasAlbedoTex");
		bgTexID = glGetUniformLocation(programID, "texBg");
		screenSizeID = glGetUniformLocation(programID, "screenSize");

		rtCenterID = glGetUniformLocation(programID, "rtCenter");
		rtQualityID = glGetUniformLocation(programID, "rtQuality");
		drawOwnerID = glGetUniformLocation(programID, "drawOwnerId");
		numCapsID = glGetUniformLocation(programID, "numCaps");
		capAID = glGetUniformLocation(programID, "capA");
		capBID = glGetUniformLocation(programID, "capB");
		capColorID = glGetUniformLocation(programID, "capColor");

		texBlasNodesID  = glGetUniformLocation(programID, "texBlasNodes");
		texBlasTrisID   = glGetUniformLocation(programID, "texBlasTris");
		texTlasNodesID  = glGetUniformLocation(programID, "texTlasNodes");
		texInstancesID  = glGetUniformLocation(programID, "texInstances");
		tlasNodeCountID = glGetUniformLocation(programID, "tlasNodeCount");

		const char *texNames[NUM_TEXTURES] = { "texGround0", "texGround1", "texGround2", "texGround3", "texGround4", "texRock", "texCactus" };
		for (int i = 0; i < NUM_TEXTURES; ++i) texIDs[i] = glGetUniformLocation(programID, texNames[i]);

		skyInvVPID = glGetUniformLocation(skyProgramID, "invViewProj");
		skyCamID = glGetUniformLocation(skyProgramID, "cameraPos");
		skySunDirID = glGetUniformLocation(skyProgramID, "sunDir");
		skySunColorID = glGetUniformLocation(skyProgramID, "sunColor");
		skyHorizonID = glGetUniformLocation(skyProgramID, "skyHorizon");
		skyZenithID = glGetUniformLocation(skyProgramID, "skyZenith");

		for (int i = 0; i < NUM_REALMS; ++i) {
			centers[i] = REALMS[i].center;
			groundColors[i] = REALMS[i].groundAlbedo;
		}
		glGenVertexArrays(1, &skyVAO);
		return true;
	}

	void drawSky(const glm::mat4 &viewProj, const glm::vec3 &cameraPos, const glm::vec3 &sunDirection, const Palette &pal) {
		glm::mat4 inv = glm::inverse(viewProj);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		glUseProgram(skyProgramID);
		glUniformMatrix4fv(skyInvVPID, 1, GL_FALSE, &inv[0][0]);
		glUniform3fv(skyCamID, 1, &cameraPos[0]);
		glUniform3fv(skySunDirID, 1, &sunDirection[0]);
		glUniform3fv(skySunColorID, 1, &pal.sunColor[0]);
		glUniform3fv(skyHorizonID, 1, &pal.skyHorizon[0]);
		glUniform3fv(skyZenithID, 1, &pal.skyZenith[0]);
		glBindVertexArray(skyVAO);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		glBindVertexArray(0);
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_CULL_FACE);
	}

	void beginFrame(const glm::mat4 &viewMat, const glm::vec3 &cameraPos, const glm::vec3 &sunDirection,
					const Palette &pal, float time, const GLuint textures[NUM_TEXTURES], int fbW, int fbH,
					const glm::vec3 &rtCenter, int quality, const RTScene &rt, const BvhScene &bvh) {
		glUseProgram(programID);
		glUniformMatrix4fv(viewID, 1, GL_FALSE, &viewMat[0][0]);
		glUniform3fv(camID, 1, &cameraPos[0]);
		glUniform3fv(sunDirID, 1, &sunDirection[0]);
		glUniform3fv(sunColorID, 1, &pal.sunColor[0]);
		glUniform3fv(horizonID, 1, &pal.skyHorizon[0]);
		glUniform3fv(zenithID, 1, &pal.skyZenith[0]);
		glUniform3fv(bounceID, 1, &pal.groundBounce[0]);
		glUniform1f(fogID, pal.fogDensity);
		glUniform1f(timeID, time);
		glUniform2fv(realmCenterID, NUM_REALMS, &centers[0][0]);
		glUniform3fv(realmGroundColorID, NUM_REALMS, &groundColors[0][0]);
		glUniform2f(screenSizeID, (float)fbW, (float)fbH);
		glUniform1i(shadowPassID, 0);
		glUniform1i(hasAlbedoTexID, 0);
		glUniform1i(drawOwnerID, 0);

		glUniform3fv(rtCenterID, 1, &rtCenter[0]);
		glUniform1i(rtQualityID, quality);
		int nCaps = (int)rt.capA.size();
		glUniform1i(numCapsID, nCaps);
		if (nCaps > 0) {
			glUniform4fv(capAID, nCaps, &rt.capA[0].x);
			glUniform4fv(capBID, nCaps, &rt.capB[0].x);
			glUniform4fv(capColorID, nCaps, &rt.capColor[0].x);
		}

		glUniform1i(tlasNodeCountID, (quality > 0) ? bvh.tlasNodeCount : 0);
		if (quality > 0 && bvh.tlasNodeCount > 0) {
			glActiveTexture(GL_TEXTURE0 + 9);  glBindTexture(GL_TEXTURE_BUFFER, bvh.blasNodesTex);
			glUniform1i(texBlasNodesID, 9);
			glActiveTexture(GL_TEXTURE0 + 10); glBindTexture(GL_TEXTURE_BUFFER, bvh.blasTrisTex);
			glUniform1i(texBlasTrisID, 10);
			glActiveTexture(GL_TEXTURE0 + 11); glBindTexture(GL_TEXTURE_BUFFER, bvh.tlasNodesTex);
			glUniform1i(texTlasNodesID, 11);
			glActiveTexture(GL_TEXTURE0 + 12); glBindTexture(GL_TEXTURE_BUFFER, bvh.instancesTex);
			glUniform1i(texInstancesID, 12);
		}

		for (int i = 0; i < NUM_TEXTURES; ++i) {
			glActiveTexture(GL_TEXTURE0 + i);
			glBindTexture(GL_TEXTURE_2D, textures[i]);
			glUniform1i(texIDs[i], i);
		}
	}

	void bindBackgroundTexture(GLuint bgTex) {
		glUseProgram(programID);
		glActiveTexture(GL_TEXTURE0 + 8);
		glBindTexture(GL_TEXTURE_2D, bgTex);
		glUniform1i(bgTexID, 8);
	}

	void setShadowPass(bool on) {
		glUseProgram(programID);
		glUniform1i(shadowPassID, on ? 1 : 0);
	}

	void draw(const Mesh &mesh, const glm::mat4 &vp, const glm::mat4 &model, const glm::vec3 &tint,
			  int material, int ownerId = 0) {
		glUseProgram(programID);
		glUniformMatrix4fv(vpID, 1, GL_FALSE, &vp[0][0]);
		glUniformMatrix4fv(modelID, 1, GL_FALSE, &model[0][0]);
		glUniform3fv(tintID, 1, &tint[0]);
		glUniform1i(materialID, material);
		glUniform1i(drawOwnerID, ownerId);
		glUniform1i(skinnedID, 0);
		glUniform1i(hasAlbedoTexID, 0);

		glBindVertexArray(mesh.vao);
		glDrawArrays(GL_TRIANGLES, 0, mesh.vertexCount);
		glBindVertexArray(0);
	}

	void drawGltf(const GltfModel &gltf, const glm::mat4 &vp, const glm::mat4 &worldModel,
				  bool shadowMode, int ownerId = 0) {
		if (!gltf.loaded) return;
		glUseProgram(programID);
		glUniformMatrix4fv(vpID, 1, GL_FALSE, &vp[0][0]);
		glUniform1i(drawOwnerID, ownerId);

		glm::mat4 baseModel = worldModel * gltf.normalizeMat * gltf.rootCancelMat;

		for (const GltfPrimitive &gp : gltf.primitives) {
			glm::mat4 M = baseModel;
			if (gp.skinIndex >= 0 && gp.skinIndex < (int)gltf.skins.size() &&
				!gltf.skins[gp.skinIndex].jointMatrices.empty()) {
				const auto &jm = gltf.skins[gp.skinIndex].jointMatrices;
				glUniform1i(skinnedID, 1);
				glUniformMatrix4fv(jointsID, (GLsizei)jm.size(), GL_FALSE, &jm[0][0][0]);
			} else {
				glUniform1i(skinnedID, 0);
				if (gp.nodeIndex >= 0 && gp.nodeIndex < (int)gltf.globalTransforms.size()) {
					M = baseModel * gltf.globalTransforms[gp.nodeIndex];
				}
			}

			glUniformMatrix4fv(modelID, 1, GL_FALSE, &M[0][0]);
			glUniform3fv(tintID, 1, &gp.baseColorFactor[0]);
			glUniform1i(materialID, MAT_GLTF);

			if (!shadowMode && gp.albedoTex != 0) {
				glActiveTexture(GL_TEXTURE0 + 7);
				glBindTexture(GL_TEXTURE_2D, gp.albedoTex);
				glUniform1i(albedoTexID, 7);
				glUniform1i(hasAlbedoTexID, 1);
			} else {
				glUniform1i(hasAlbedoTexID, 0);
			}

			if (!shadowMode && gp.doubleSided) glDisable(GL_CULL_FACE);

			glBindVertexArray(gp.vao);
			if (gp.indexCount > 0) glDrawElements(GL_TRIANGLES, gp.indexCount, GL_UNSIGNED_INT, 0);
			else                   glDrawArrays(GL_TRIANGLES, 0, gp.vertexCount);
			glBindVertexArray(0);

			if (!shadowMode && gp.doubleSided) glEnable(GL_CULL_FACE);
		}
	}

	void cleanup() {
		glDeleteProgram(programID);
		glDeleteProgram(skyProgramID);
		glDeleteVertexArrays(1, &skyVAO);
	}
};

// ---------------------------------------------------------------------------
// Procedural fallback textures
// ---------------------------------------------------------------------------
struct Image {
	int w = 0, h = 0;
	std::vector<unsigned char> rgb;
	void resize(int W, int H) { w = W; h = H; rgb.assign(W * H * 3, 0); }
	void set(int x, int y, const glm::vec3 &c) {
		glm::vec3 k = glm::clamp(c, 0.0f, 1.0f);
		int i = (y * w + x) * 3;
		rgb[i] = (unsigned char)(k.r * 255.0f + 0.5f);
		rgb[i + 1] = (unsigned char)(k.g * 255.0f + 0.5f);
		rgb[i + 2] = (unsigned char)(k.b * 255.0f + 0.5f);
	}
};

static float tileNoise(float x, float y, int period) {
	int xi = (int)floorf(x), yi = (int)floorf(y);
	float fx = x - xi, fy = y - yi;
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	auto h = [&](int a, int b) { return hash2(((a % period) + period) % period, ((b % period) + period) % period); };
	return glm::mix(glm::mix(h(xi, yi), h(xi + 1, yi), fx), glm::mix(h(xi, yi + 1), h(xi + 1, yi + 1), fx), fy);
}

static float tileFbm(float u, float v, int basePeriod, int octaves) {
	float sum = 0.0f, amp = 0.5f, norm = 0.0f;
	int per = basePeriod;
	for (int o = 0; o < octaves; ++o) {
		sum += amp * tileNoise(u * per, v * per, per);
		norm += amp; amp *= 0.5f; per *= 2;
	}
	return sum / norm;
}

static Image genSand() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 sand(0.86f, 0.72f, 0.46f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float ripple = 0.5f + 0.5f * sinf(2.0f * PI * (4.0f * u + 2.0f * v + 0.6f * tileFbm(u, v, 4, 2)));
		float shade = 0.80f + 0.20f * tileFbm(u, v, 8, 4) + 0.07f * hash2(x, y) + 0.05f * ripple;
		img.set(x, y, sand * shade);
	}
	return img;
}

static Image genGrass() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 dark(0.10f, 0.26f, 0.06f), light(0.32f, 0.56f, 0.14f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float n = tileFbm(u, v, 8, 4);
		float blades = 0.5f + 0.5f * sinf(2.0f * PI * (40.0f * u + 2.0f * tileFbm(u, v, 4, 2)));
		img.set(x, y, glm::mix(dark, light, glm::clamp(0.30f + 0.60f * n + 0.20f * blades, 0.0f, 1.0f)) * (0.92f + 0.08f * hash2(x, y)));
	}
	return img;
}

static Image genCandy() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 pink(0.95f, 0.52f, 0.74f), cream(1.0f, 0.84f, 0.91f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float swirl = 0.5f + 0.5f * sinf(2.0f * PI * (3.0f * u + 2.0f * v + 1.2f * tileFbm(u, v, 3, 3)));
		img.set(x, y, glm::mix(pink, cream, glm::smoothstep(0.35f, 0.75f, swirl)) * (0.95f + 0.05f * hash2(x, y)));
	}
	return img;
}

static Image genSnow() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 white(0.90f, 0.94f, 0.98f), blue(0.68f, 0.80f, 0.95f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float n = tileFbm(u, v, 6, 4);
		glm::vec3 c = glm::mix(white, blue, glm::smoothstep(0.35f, 0.75f, n)) * (0.94f + 0.06f * hash2(x, y));
		if (hash2(x * 3 + 1, y * 5 + 2) > 0.992f) c = glm::vec3(1.0f);
		img.set(x, y, c);
	}
	return img;
}

static Image genLava() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 dark(0.08f, 0.06f, 0.06f), light(0.24f, 0.16f, 0.14f), glow(1.0f, 0.35f, 0.05f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		glm::vec3 c = glm::mix(dark, light, tileFbm(u, v, 6, 5)) * (0.9f + 0.1f * hash2(x, y));
		float ridge = 1.0f - fabsf(2.0f * tileFbm(u + 0.21f, v + 0.37f, 5, 3) - 1.0f);
		float crack = powf(glm::clamp(ridge, 0.0f, 1.0f), 12.0f);
		img.set(x, y, glm::mix(c, glow, glm::clamp(crack * 2.0f, 0.0f, 1.0f)));
	}
	return img;
}

static Image genRock() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 dark(0.30f, 0.25f, 0.21f), light(0.62f, 0.54f, 0.45f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float base = tileFbm(u, v, 6, 5);
		float ridge = 1.0f - fabsf(2.0f * tileFbm(u + 0.13f, v + 0.41f, 5, 3) - 1.0f);
		float crack = powf(glm::clamp(ridge, 0.0f, 1.0f), 9.0f);
		img.set(x, y, glm::mix(dark, light, base) * (1.0f - 0.55f * crack) * (0.93f + 0.07f * hash2(x, y)));
	}
	return img;
}

static Image genCactus() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 green(0.20f, 0.44f, 0.20f), greenLight(0.34f, 0.58f, 0.28f), spine(0.88f, 0.84f, 0.62f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float rib = 0.5f + 0.5f * cosf(2.0f * PI * 10.0f * u);
		glm::vec3 c = glm::mix(green, greenLight, rib * rib) * (0.88f + 0.18f * tileFbm(u, v, 8, 3));
		float crestDist = fabsf(fmodf(u * 10.0f + 0.5f, 1.0f) - 0.5f) / 10.0f * S;
		float row = fabsf(fmodf(v * 16.0f, 1.0f) - 0.5f) / 16.0f * S;
		c = glm::mix(c, spine, glm::clamp(1.0f - (crestDist * crestDist + row * row) / 5.0f, 0.0f, 1.0f));
		img.set(x, y, c);
	}
	return img;
}

static GLuint uploadTexture(const Image &img, bool srgb) {
	GLuint tex;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8 : GL_RGB8, img.w, img.h, 0, GL_RGB, GL_UNSIGNED_BYTE, img.rgb.data());
	glGenerateMipmap(GL_TEXTURE_2D);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameterf(GL_TEXTURE_2D, 0x84FE, 8.0f);
	glGetError();
	return tex;
}

static GLuint loadTexture(const std::string &file, const std::function<Image()> &fallback) {
	std::vector<std::string> candidates = { file };
	size_t dot = file.find_last_of('.');
	if (dot != std::string::npos) {
		std::string stem = file.substr(0, dot);
		candidates.push_back(stem + ".jpeg");
		candidates.push_back(stem + ".png");
		candidates.push_back(stem + ".JPG");
		candidates.push_back(stem + ".PNG");
	}
	for (const std::string &cand : candidates) {
		for (const std::string &dir : TEXTURE_DIRS) {
			int w, h, channels;
			unsigned char *data = stbi_load((dir + cand).c_str(), &w, &h, &channels, 3);
			if (data) {
				std::cout << "Loaded texture: " << (dir + cand) << " (" << w << "x" << h << ")" << std::endl;
				Image img; img.w = w; img.h = h; img.rgb.assign(data, data + w * h * 3);
				stbi_image_free(data);
				return uploadTexture(img, true);
			}
		}
	}
	std::cout << "Using procedural fallback texture for: " << file << std::endl;
	return uploadTexture(fallback(), true);
}

enum PropId {
	P_CACTUS = 0, P_ROCK,
	P_TREE, P_BUSH,
	P_LOLLIPOP, P_CANE, P_GUMDROP,
	P_ICE_CONE, P_PINE,
	P_VOLCANO, P_LAVA, P_FIRE,
	NUM_PROPS
};

struct PropInfo {
	int material;
	float scaleMin, scaleMax;
	float colRadius;
	bool shadow;
};

static PropInfo PROP_INFO[NUM_PROPS] = {
	{ MAT_CACTUS,   0.70f,  1.30f, 14.0f, true  }, // P_CACTUS
	{ MAT_ROCK,    30.0f,  80.0f,  0.75f, true  }, // P_ROCK
	{ MAT_VERTEX,   0.80f,  1.40f, 14.0f, true  }, // P_TREE
	{ MAT_VERTEX,   0.80f,  1.40f, 22.0f, true  }, // P_BUSH
	{ MAT_GLTF,     0.80f,  1.40f, 12.0f, true  }, // P_LOLLIPOP (lollipop.glb)
	{ MAT_GLTF,     0.80f,  1.40f, 12.0f, true  }, // P_CANE (candy_cane.glb)
	{ MAT_VERTEX,   0.70f,  1.50f, 28.0f, true  }, // P_GUMDROP
	{ MAT_ICE,      0.85f,  1.65f, 44.0f, true  }, // P_ICE_CONE
	{ MAT_VERTEX,   0.80f,  1.40f, 20.0f, true  }, // P_PINE
	{ MAT_GLTF,     0.85f,  1.50f, 55.0f, true  }, // P_VOLCANO (volcano.glb)
	{ MAT_EMISSIVE, 0.80f,  1.50f,  0.0f, false }, // P_LAVA
	{ MAT_EMISSIVE, 0.80f,  1.40f, 10.0f, false }, // P_FIRE
};

static MeshBuilder buildCactusBuilder() {
	MeshBuilder b; const glm::vec3 w(1.0f); const SkinFn fn = rigid(0);
	tubeY(b, 0, 0, -3.0f, 130.0f, 11.0f, 10.0f, 0.0f, 0.9f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(-6, 72, 0), glm::vec3(-42.5f, 72, 0), 6.5f, 6.5f, 0.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(-36, 72, 0), glm::vec3(-36, 112.5f, 0), 6.5f, 6.0f, 1.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(6, 54, 0), glm::vec3(42.5f, 54, 0), 6.5f, 6.5f, 0.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(36, 54, 0), glm::vec3(36, 86.5f, 0), 6.5f, 6.0f, 1.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	return b;
}

static MeshBuilder buildRockBuilder() {
	MeshBuilder b; const glm::vec3 w(1.0f); const SkinFn fn = rigid(0);
	b.addLathe(glm::vec3(-0.15f, 0.26f, 0.0f), glm::vec3(1.0f, 0.1f, 0.15f), makeProfile(0.30f, 0.5f, 0.5f, 1.0f, 1.0f, 3, 8), glm::vec2(0.74f, 1.0f), w, fn, 36, 3, 0.07f);
	b.addLathe(glm::vec3(0.68f, 0.12f, 0.28f), glm::vec3(0.7f, 0.2f, 0.7f), makeProfile(0.10f, 0.25f, 0.25f, 1.0f, 1.0f, 2, 7), glm::vec2(0.8f, 1.0f), w, fn, 28, 4, 0.08f);
	b.addLathe(glm::vec3(-0.58f, 0.10f, -0.36f), glm::vec3(0.3f, 1.0f, 0.2f), makeProfile(0.0f, 0.20f, 0.20f, 1.0f, 1.0f, 1, 7), glm::vec2(1.0f, 0.8f), w, fn, 24, 5, 0.08f);
	return b;
}

static MeshBuilder buildTreeBuilder() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	tubeY(b, 0, 0, -3.0f, 85.0f, 9.0f, 6.5f, 0.0f, 0.6f, glm::vec2(1.0f), glm::vec3(0.45f, 0.30f, 0.16f), fn, 16, 14.0f);
	ellipsoid(b, glm::vec3(0, 118, 0), glm::vec3(0, 1, 0), 46.0f, 0.85f, glm::vec2(1.0f), glm::vec3(0.20f, 0.55f, 0.20f), fn, 28);
	ellipsoid(b, glm::vec3(-28, 98, 12), glm::vec3(0, 1, 0), 32.0f, 0.85f, glm::vec2(1.0f), glm::vec3(0.24f, 0.62f, 0.22f), fn, 24);
	ellipsoid(b, glm::vec3(26, 100, -14), glm::vec3(0, 1, 0), 34.0f, 0.85f, glm::vec2(1.0f), glm::vec3(0.18f, 0.50f, 0.18f), fn, 24);
	return b;
}

static MeshBuilder buildBushBuilder() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	ellipsoid(b, glm::vec3(0, 16, 0), glm::vec3(0, 1, 0), 24.0f, 0.75f, glm::vec2(1.0f), glm::vec3(0.22f, 0.56f, 0.20f), fn, 24);
	ellipsoid(b, glm::vec3(-20, 12, 8), glm::vec3(0, 1, 0), 17.0f, 0.8f, glm::vec2(1.0f), glm::vec3(0.26f, 0.62f, 0.24f), fn, 20);
	ellipsoid(b, glm::vec3(18, 12, -6), glm::vec3(0, 1, 0), 18.0f, 0.8f, glm::vec2(1.0f), glm::vec3(0.18f, 0.50f, 0.18f), fn, 20);
	return b;
}

static MeshBuilder buildGumdropBuilder() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	ellipsoid(b, glm::vec3(0, 8, 0), glm::vec3(0, 1, 0), 30.0f, 0.85f, glm::vec2(1.0f), glm::vec3(1.0f), fn, 28);
	return b;
}

static MeshBuilder buildIceConeBuilder() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	const glm::vec3 ice(0.80f, 0.94f, 1.0f);
	tubeBetween(b, glm::vec3(0, -4, 0), glm::vec3(0, 260, 0), 48.0f, 1.5f, 0.0f, 0.8f, glm::vec2(1.0f), ice, fn, 28, 26.0f);
	tubeBetween(b, glm::vec3(32, -4, 14), glm::vec3(54, 145, 22), 26.0f, 1.2f, 0.0f, 0.8f, glm::vec2(1.0f), ice, fn, 20, 24.0f);
	tubeBetween(b, glm::vec3(-28, -4, -18), glm::vec3(-46, 120, -28), 22.0f, 1.0f, 0.0f, 0.8f, glm::vec2(1.0f), ice, fn, 20, 24.0f);
	return b;
}

static MeshBuilder buildPineBuilder() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	tubeY(b, 0, 0, -3.0f, 44.0f, 5.5f, 4.5f, 0.0f, 0.5f, glm::vec2(1.0f), glm::vec3(0.40f, 0.30f, 0.22f), fn, 10);
	tubeBetween(b, glm::vec3(0, 34, 0), glm::vec3(0, 98, 0), 32.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(0.62f, 0.80f, 0.92f), fn, 20);
	tubeBetween(b, glm::vec3(0, 68, 0), glm::vec3(0, 130, 0), 25.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(0.72f, 0.86f, 0.96f), fn, 20);
	tubeBetween(b, glm::vec3(0, 100, 0), glm::vec3(0, 162, 0), 18.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(0.88f, 0.95f, 1.0f), fn, 20);
	return b;
}

static MeshBuilder buildLavaBuilder() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	ellipsoid(b, glm::vec3(0, 1.0f, 0), glm::vec3(0, 1, 0), 60.0f, 0.03f, glm::vec2(1.0f, 0.85f), glm::vec3(1.0f, 0.38f, 0.06f), fn, 36);
	return b;
}

static MeshBuilder buildFireBuilder() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	tubeBetween(b, glm::vec3(0, 0, 0), glm::vec3(0, 100, 0), 12.0f, 1.5f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(1.0f, 0.35f, 0.05f), fn, 12);
	tubeBetween(b, glm::vec3(16, 0, 6), glm::vec3(20, 70, 8), 9.0f, 1.2f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(1.0f, 0.60f, 0.10f), fn, 12);
	tubeBetween(b, glm::vec3(-14, 0, -8), glm::vec3(-18, 58, -10), 8.0f, 1.2f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(1.0f, 0.80f, 0.20f), fn, 12);
	return b;
}

static const float REALM_DENSITY[NUM_REALMS] = { 0.40f, 0.55f, 0.60f, 0.55f, 0.50f };

static int pickProp(int realm, float u) {
	switch (realm) {
		case REALM_DESERT: return u < 0.55f ? P_CACTUS : P_ROCK;
		case REALM_GRASS:  return u < 0.45f ? P_TREE : P_BUSH;
		case REALM_CANDY:  return u < 0.35f ? P_LOLLIPOP : (u < 0.70f ? P_CANE : P_GUMDROP);
		case REALM_ICE:    return u < 0.72f ? P_ICE_CONE : P_PINE;
		default:           return u < 0.03f ? P_VOLCANO : (u < 0.65f ? P_LAVA : P_FIRE);
	}
}

static const glm::vec3 CANDY_COLORS[6] = {
	glm::vec3(1.00f, 0.45f, 0.65f), glm::vec3(0.55f, 0.90f, 0.50f), glm::vec3(1.00f, 0.85f, 0.30f),
	glm::vec3(0.50f, 0.70f, 1.00f), glm::vec3(1.00f, 0.60f, 0.25f), glm::vec3(0.80f, 0.50f, 1.00f)
};

struct SceneObject {
	int prop;
	glm::vec3 p;
	float scale;
	float yaw;
	glm::vec3 tint;
	float dist;
	float distToFocus;
	int rtOwnerId;
};

static glm::vec3 toLinearVec(const glm::vec3 &c) {
	return glm::vec3(powf(std::max(c.x, 0.0f), 2.2f), powf(std::max(c.y, 0.0f), 2.2f), powf(std::max(c.z, 0.0f), 2.2f));
}

static void addPropRTCapsules(const SceneObject &o, RTScene &rt, const GltfModel *const propGltf[NUM_PROPS]) {
	const float s = o.scale;
	const glm::vec3 &p = o.p;
	const int oid = o.rtOwnerId;
	const float cy = cosf(o.yaw), sy = sinf(o.yaw);
	auto rotY = [&](const glm::vec3 &v) {
		return p + glm::vec3(cy * v.x + sy * v.z, v.y, -sy * v.x + cy * v.z) * s;
	};

	switch (o.prop) {
		case P_CACTUS:
			rt.addCapsule(p + glm::vec3(0, 12 * s, 0), p + glm::vec3(0, 118 * s, 0), 11.0f * s, glm::vec3(0.06f, 0.22f, 0.05f), 0, oid);
			break;
		case P_ROCK:
			rt.addCapsule(p + glm::vec3(0, 0.24f * s, 0), p + glm::vec3(0, 0.26f * s, 0), 0.48f * s, glm::vec3(0.22f, 0.17f, 0.13f), 0, oid);
			break;
		case P_TREE:
			rt.addCapsule(p + glm::vec3(0, 8 * s, 0), p + glm::vec3(0, 80 * s, 0), 8.5f * s, glm::vec3(0.18f, 0.08f, 0.03f), 0, oid);
			rt.addCapsule(p + glm::vec3(0, 112 * s, 0), p + glm::vec3(0, 116 * s, 0), 42.0f * s, glm::vec3(0.05f, 0.28f, 0.05f), 0, oid);
			break;
		case P_BUSH:
			rt.addCapsule(p + glm::vec3(0, 15 * s, 0), p + glm::vec3(0, 17 * s, 0), 22.0f * s, glm::vec3(0.06f, 0.30f, 0.05f), 0, oid);
			break;
		case P_LOLLIPOP: {
			const GltfModel *gm = propGltf[P_LOLLIPOP];
			float h = (gm && gm->loaded) ? gm->actualHeightWorld : 160.0f;
			float r = (gm && gm->loaded) ? glm::clamp(gm->maxHalfSpanXZ * 0.70f, 16.0f, 38.0f) : 24.0f;
			glm::vec3 col = (gm && gm->hasAvgColor) ? gm->avgLinearColor : glm::vec3(0.85f, 0.25f, 0.50f);
			rt.addCapsule(p + glm::vec3(0, h * 0.75f * s, 0), p + glm::vec3(0, h * 0.80f * s, 0), r * s, col, 0, oid);
			break;
		}
		case P_CANE: {
			const GltfModel *gm = propGltf[P_CANE];
			float h = (gm && gm->loaded) ? gm->actualHeightWorld : 145.0f;
			float r = (gm && gm->loaded) ? glm::clamp(gm->maxHalfSpanXZ * 0.35f, 7.0f, 18.0f) : 10.0f;
			glm::vec3 col = (gm && gm->hasAvgColor) ? gm->avgLinearColor : glm::vec3(0.75f, 0.08f, 0.12f);
			rt.addCapsule(p + glm::vec3(0, h * 0.08f * s, 0), p + glm::vec3(0, h * 0.90f * s, 0), r * s, col, 0, oid);
			break;
		}
		case P_GUMDROP:
			rt.addCapsule(p + glm::vec3(0, 14 * s, 0), p + glm::vec3(0, 16 * s, 0), 26.0f * s, toLinearVec(o.tint), 0, oid);
			break;
		case P_ICE_CONE:
			rt.addRoundCone(rotY(glm::vec3(0, 0, 0)), 48.0f * s, rotY(glm::vec3(0, 260, 0)), 1.5f * s, glm::vec3(0.45f, 0.78f, 0.96f), 2, oid);
			rt.addRoundCone(rotY(glm::vec3(32, 0, 14)), 26.0f * s, rotY(glm::vec3(54, 145, 22)), 1.2f * s, glm::vec3(0.55f, 0.85f, 1.00f), 2, oid);
			rt.addRoundCone(rotY(glm::vec3(-28, 0, -18)), 22.0f * s, rotY(glm::vec3(-46, 120, -28)), 1.0f * s, glm::vec3(0.55f, 0.85f, 1.00f), 2, oid);
			break;
		case P_PINE:
			rt.addRoundCone(p + glm::vec3(0, 38 * s, 0), 31.0f * s, p + glm::vec3(0, 160 * s, 0), 2.0f * s, glm::vec3(0.45f, 0.65f, 0.82f), 0, oid);
			break;
		case P_VOLCANO: {
			const GltfModel *gm = propGltf[P_VOLCANO];
			float h = (gm && gm->loaded) ? gm->actualHeightWorld : 220.0f;
			float rBase = (gm && gm->loaded) ? glm::clamp(gm->maxHalfSpanXZ * 0.80f, 35.0f, 110.0f) : 65.0f;
			float rTop = rBase * 0.28f;
			glm::vec3 col = (gm && gm->hasAvgColor) ? gm->avgLinearColor : glm::vec3(0.10f, 0.06f, 0.05f);
			rt.addRoundCone(p + glm::vec3(0, 0, 0), rBase * s, p + glm::vec3(0, h * 0.95f * s, 0), rTop * s, col, 0, oid);
			break;
		}
		case P_LAVA:
			rt.addCapsule(p + glm::vec3(0, 4 * s, 0), p + glm::vec3(0, 6 * s, 0), 38.0f * s, glm::vec3(1.0f, 0.24f, 0.02f), 1, oid);
			break;
		case P_FIRE:
			rt.addRoundCone(p + glm::vec3(0, 4 * s, 0), 14.0f * s, p + glm::vec3(0, 96 * s, 0), 2.0f * s, glm::vec3(1.0f, 0.36f, 0.04f), 1, oid);
			break;
		default: break;
	}
}

int main(void)
{
	if (!glfwInit()) {
		std::cerr << "Failed to initialize GLFW." << std::endl;
		return -1;
	}

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_STENCIL_BITS, 8);

	window = glfwCreateWindow(windowWidth, windowHeight, "Land of Ooo", NULL, NULL);
	if (window == NULL) {
		std::cerr << "Failed to open a GLFW window." << std::endl;
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(window);
	glfwSetKeyCallback(window, key_callback);
	glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
	glfwSetMouseButtonCallback(window, mouse_button_callback);
	glfwSetCursorPosCallback(window, cursor_pos_callback);
	glfwSetScrollCallback(window, scroll_callback);

	if (gladLoadGL(glfwGetProcAddress) == 0) {
		std::cerr << "Failed to initialize OpenGL context." << std::endl;
		return -1;
	}

	int fbw, fbh;
	glfwGetFramebufferSize(window, &fbw, &fbh);
	windowWidth = fbw; windowHeight = fbh;
	glViewport(0, 0, fbw, fbh);

	glEnable(GL_DEPTH_TEST);
	glEnable(GL_CULL_FACE);

	Renderer renderer;
	PostProcessor post;
	if (!renderer.initialize() || !post.initialize(windowWidth, windowHeight)) {
		std::cerr << "Could not load shaders - check shaders/ directory." << std::endl;
		glfwTerminate();
		return -1;
	}

	BvhScene bvhScene;

	GltfModel finnModel, jakeModel;
	finnModel.load("walking.glb", 175.0f);
	jakeModel.load("running.glb", 110.0f);

	// Load custom GLB prop models (replaces procedural lollipop, candy cane, and lava spires)
	GltfModel lollipopModel, candyCaneModel, volcanoModel;
	lollipopModel.load("lollipop.glb",   160.0f,  55.0f);
	candyCaneModel.load("candy_cane.glb", 145.0f,  50.0f);
	volcanoModel.load("volcano.glb",     220.0f, 135.0f);

	GltfModel *propGltf[NUM_PROPS] = {};
	propGltf[P_LOLLIPOP] = &lollipopModel;
	propGltf[P_CANE]     = &candyCaneModel;
	propGltf[P_VOLCANO]  = &volcanoModel;

	if (lollipopModel.loaded)  PROP_INFO[P_LOLLIPOP].colRadius = glm::clamp(lollipopModel.maxHalfSpanXZ * 0.30f, 8.0f, 22.0f);
	if (candyCaneModel.loaded) PROP_INFO[P_CANE].colRadius     = glm::clamp(candyCaneModel.maxHalfSpanXZ * 0.30f, 8.0f, 22.0f);
	if (volcanoModel.loaded)   PROP_INFO[P_VOLCANO].colRadius  = glm::clamp(volcanoModel.maxHalfSpanXZ * 0.65f, 35.0f, 90.0f);

	float baseMoveSpeed = (finnModel.naturalSpeed > 10.0f)
		? glm::clamp(finnModel.naturalSpeed, 80.0f, 300.0f)
		: DEFAULT_WALK_SPEED;

	float jakeRateScale = 1.0f;
	if (jakeModel.naturalSpeed > 10.0f) {
		jakeRateScale = glm::clamp(baseMoveSpeed / jakeModel.naturalSpeed, 0.70f, 1.35f);
	}

	float autoBaseGap = glm::clamp(finnModel.maxHalfSpanXZ + jakeModel.maxHalfSpanXZ + 130.0f, 220.0f, 380.0f);

	// Build static prop meshes + their triangle BLASes once at startup
	Mesh propMeshes[NUM_PROPS];
	BlasHandle propBlas[NUM_PROPS];
	MeshBuilder (*propBuilders[NUM_PROPS])() = {
		buildCactusBuilder, buildRockBuilder,
		buildTreeBuilder,   buildBushBuilder,
		nullptr,            nullptr,            buildGumdropBuilder,
		buildIceConeBuilder, buildPineBuilder,
		nullptr,            buildLavaBuilder,   buildFireBuilder
	};
	for (int i = 0; i < NUM_PROPS; ++i) {
		if (propGltf[i] != nullptr) {
			if (propGltf[i]->loaded && PROP_INFO[i].shadow) {
				propGltf[i]->buildStaticBlas(bvhScene);
				propBlas[i] = propGltf[i]->blas;
			}
		} else if (propBuilders[i] != nullptr) {
			MeshBuilder mb = propBuilders[i]();
			propMeshes[i] = mb.upload();
			if (PROP_INFO[i].shadow) {
				propBlas[i] = bvhScene.addBlas(mb.extractTriangles());
			}
		}
	}

	// Build dynamic character triangle BLASes after all static props
	bvhScene.markDynamicStart();
	finnModel.buildDynamicBlas(bvhScene);
	jakeModel.buildDynamicBlas(bvhScene);
	bvhScene.uploadInitialBlas();

	std::cout << "BVH ready: " << bvhScene.blasNodes.size() << " BLAS nodes, "
			  << bvhScene.blasTris.size() << " triangles." << std::endl;

	MeshBuilder groundBuilder;
	groundBuilder.addGrid(3000.0f, 1);
	Mesh groundMesh = groundBuilder.upload();

	GLuint textures[NUM_TEXTURES];
	textures[0] = loadTexture("sand.jpg",   genSand);
	textures[1] = loadTexture("grass.jpg",  genGrass);
	textures[2] = loadTexture("candy.jpg",  genCandy);
	textures[3] = loadTexture("snow.jpg",   genSnow);
	textures[4] = loadTexture("lava.jpg",   genLava);
	textures[5] = loadTexture("rock.jpg",   genRock);
	textures[6] = loadTexture("cactus.jpg", genCactus);

	double lastTime = glfwGetTime();
	double fpsWindowStart = glfwGetTime();
	float fTime = 0.0f;
	unsigned long frames = 0;

	glm::vec3 botPosition(0.0f, 0.0f, 0.0f);
	float botYaw = 0.0f;
	float finnAnimTime = 0.0f;
	float jakeAnimTime = 0.0f;

	std::vector<SceneObject> objects;
	RTScene rtScene;

	const char *rtLabels[4] = { "OFF", "LOW", "MED", "HIGH" };

	do {
		if (framebufferResized) {
			post.resize(windowWidth, windowHeight);
			framebufferResized = false;
		}

		double currentTime = glfwGetTime();
		float deltaTime = float(currentTime - lastTime);
		lastTime = currentTime;
		if (deltaTime > 0.1f) deltaTime = 0.1f;

		bool keyW     = glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS;
		bool keyS     = glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS;
		bool keyA     = glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS;
		bool keyD     = glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS;
		bool keyUp    = glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS;
		bool keyDown  = glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS;
		bool keyLeft  = glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS;
		bool keyRight = glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS;

		if (glfwGetKey(window, GLFW_KEY_Z) == GLFW_PRESS) sunAzimuth -= deltaTime * 1.0f;
		if (glfwGetKey(window, GLFW_KEY_X) == GLFW_PRESS) sunAzimuth += deltaTime * 1.0f;

		if (teleportTarget >= 0 && teleportTarget < NUM_REALMS) {
			botPosition = glm::vec3(REALMS[teleportTarget].center.x, 0.0f, REALMS[teleportTarget].center.y);
			botYaw = 0.0f;
			if (freeCamera) {
				freeCamPos = botPosition + glm::vec3(0.0f, 170.0f, 430.0f);
				freeCamYaw = 0.0f;
				freeCamPitch = -0.16f;
			}
		}
		teleportTarget = -1;

		float moveDir = 0.0f;
		if (!freeCamera) {
			bool fwd   = keyW || keyUp;
			bool back  = keyS || keyDown;
			bool turnL = keyA || keyLeft;
			bool turnR = keyD || keyRight;

			if (turnL) botYaw += deltaTime * 1.6f;
			if (turnR) botYaw -= deltaTime * 1.6f;

			moveDir = (fwd ? 1.0f : 0.0f) - (back ? 1.0f : 0.0f);
			if (moveDir == 0.0f && autoWalk && !animateInPlace) moveDir = 1.0f;
		} else {
			if (keyLeft)  freeCamYaw += deltaTime * 1.6f;
			if (keyRight) freeCamYaw -= deltaTime * 1.6f;

			glm::vec3 camDir(
				-sinf(freeCamYaw) * cosf(freeCamPitch),
				sinf(freeCamPitch),
				-cosf(freeCamYaw) * cosf(freeCamPitch)
			);
			glm::vec3 camRight = glm::normalize(glm::cross(camDir, up));

			if (keyW || keyUp)   freeCamPos += camDir * freeCamSpeed * deltaTime;
			if (keyS || keyDown) freeCamPos -= camDir * freeCamSpeed * deltaTime;
			if (keyA)            freeCamPos -= camRight * freeCamSpeed * deltaTime;
			if (keyD)            freeCamPos += camRight * freeCamSpeed * deltaTime;
			if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) freeCamPos.y += freeCamSpeed * deltaTime;
			if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) freeCamPos.y -= freeCamSpeed * deltaTime;
			if (freeCamPos.y < 20.0f) freeCamPos.y = 20.0f;

			if (autoWalk && !animateInPlace) moveDir = 1.0f;
		}

		glm::vec3 botForward(sinf(botYaw), 0.0f, -cosf(botYaw));
		glm::vec3 botRight(cosf(botYaw), 0.0f, sinf(botYaw));

		if (playAnimation && moveDir != 0.0f) {
			botPosition += botForward * moveDir * baseMoveSpeed * playbackSpeed * deltaTime;
			float animStep = moveDir * deltaTime * playbackSpeed;
			finnAnimTime += animStep;
			jakeAnimTime += animStep * jakeRateScale;
		} else if (playAnimation && animateInPlace) {
			float animStep = deltaTime * playbackSpeed;
			finnAnimTime += animStep;
			jakeAnimTime += animStep * jakeRateScale;
		}

		finnModel.update(finnAnimTime);
		jakeModel.update(jakeAnimTime);

		float characterGap = glm::clamp(autoBaseGap + userGapOffset, 120.0f, 700.0f);
		glm::vec3 finnPosition = botPosition - botRight * (characterGap * 0.5f);
		glm::vec3 jakePosition = botPosition + botRight * (characterGap * 0.5f);

		if (!freeCamera) {
			float totalYaw = botYaw + camOrbitYaw;
			glm::vec3 offset(
				-sinf(totalYaw) * cosf(camOrbitPitch) * camDistance,
				sinf(camOrbitPitch) * camDistance,
				cosf(totalYaw) * cosf(camOrbitPitch) * camDistance
			);
			lookat = botPosition + glm::vec3(0.0f, 95.0f, 0.0f);
			eye_center = lookat + offset;
			if (eye_center.y < 18.0f) eye_center.y = 18.0f;
		} else {
			glm::vec3 camDir(
				-sinf(freeCamYaw) * cosf(freeCamPitch),
				sinf(freeCamPitch),
				-cosf(freeCamYaw) * cosf(freeCamPitch)
			);
			eye_center = freeCamPos;
			lookat = freeCamPos + camDir * 100.0f;
		}

		glm::vec3 sceneFocus = freeCamera ? glm::vec3(eye_center.x, 0.0f, eye_center.z) : botPosition;

		objects.clear();
		const float cell = 350.0f;
		int cx = (int)floorf(sceneFocus.x / cell);
		int cz = (int)floorf(sceneFocus.z / cell);
		for (int ix = cx - 5; ix <= cx + 5; ++ix) {
			for (int iz = cz - 5; iz <= cz + 5; ++iz) {
				float px = (ix + hash2(ix + 17, iz)) * cell;
				float pz = (iz + hash2(ix, iz + 31)) * cell;
				float rw[NUM_REALMS];
				realmWeights(px, pz, rw);
				int realm = dominantRealm(rw);

				if (hash2(ix, iz) > REALM_DENSITY[realm]) continue;
				if (nearRealmCenter(px, pz, 300.0f)) continue;

				SceneObject o;
				o.prop = pickProp(realm, hash2(ix + 41, iz + 59));
				o.p = glm::vec3(px, 0.0f, pz);
				const PropInfo &info = PROP_INFO[o.prop];
				o.scale = info.scaleMin + (info.scaleMax - info.scaleMin) * hash2(ix + 5, iz + 5);
				o.yaw = hash2(ix + 3, iz + 11) * 2.0f * PI;
				float shade = 0.85f + 0.30f * hash2(ix + 23, iz + 7);
				o.tint = glm::vec3(shade);
				if (o.prop == P_GUMDROP) o.tint = CANDY_COLORS[(int)(hash2(ix + 23, iz + 7) * 6.0f) % 6];
				o.dist = glm::length(glm::vec2(px - eye_center.x, pz - eye_center.z));
				o.distToFocus = glm::length(glm::vec2(px - sceneFocus.x, pz - sceneFocus.z));
				o.rtOwnerId = 0;
				objects.push_back(o);
			}
		}

		for (const SceneObject &o : objects) {
			float rad = PROP_INFO[o.prop].colRadius * o.scale;
			if (rad <= 0.0f) continue;
			for (int k = 0; k < 2; ++k) {
				glm::vec3 cp = (k == 0) ? finnPosition : jakePosition;
				glm::vec2 d(cp.x - o.p.x, cp.z - o.p.z);
				float len = glm::length(d);
				float charRad = (k == 0) ? 26.0f : 28.0f;
				float minDist = rad + charRad;
				if (len < minDist && len > 1e-3f) {
					glm::vec2 push = d / len * (minDist - len);
					botPosition.x += push.x;
					botPosition.z += push.y;
					finnPosition = botPosition - botRight * (characterGap * 0.5f);
					jakePosition = botPosition + botRight * (characterGap * 0.5f);
				}
			}
		}

		float facingOffset = flipGltfFacing ? 0.0f : PI;
		glm::mat4 finnWorld = glm::translate(glm::mat4(1.0f), finnPosition);
		finnWorld = glm::rotate(finnWorld, -botYaw + facingOffset, glm::vec3(0, 1, 0));

		glm::mat4 jakeWorld = glm::translate(glm::mat4(1.0f), jakePosition);
		jakeWorld = glm::rotate(jakeWorld, -botYaw + facingOffset, glm::vec3(0, 1, 0));

		auto objectModel = [](const SceneObject &o) {
			glm::mat4 m = glm::translate(glm::mat4(1.0f), o.p);
			m = glm::rotate(m, o.yaw, glm::vec3(0, 1, 0));
			return glm::scale(m, glm::vec3(o.scale));
		};

		// Update Two-Level Triangle BVH + Round-Cone GI/Ice/Emissive proxies
		rtScene.clear();
		bvhScene.beginTlas();
		if (rtQuality > 0) {
			bool finnDirty = finnModel.refitDynamicBlas(bvhScene, finnAnimTime);
			bool jakeDirty = jakeModel.refitDynamicBlas(bvhScene, jakeAnimTime);
			if (finnDirty || jakeDirty) {
				bvhScene.uploadDynamicBlas();
			}

			bvhScene.addInstance(finnModel.blas, finnWorld, 0, 1);
			bvhScene.addInstance(jakeModel.blas, jakeWorld, 0, 2);
			for (const SceneObject &o : objects) {
				if (!PROP_INFO[o.prop].shadow || o.distToFocus > 1650.0f) continue;
				int kind = (o.prop == P_ICE_CONE) ? 2 : 0;
				bvhScene.addInstance(propBlas[o.prop], objectModel(o), kind, 0);
			}
			bvhScene.buildAndUploadTlas();

			finnModel.appendRTCapsules(finnWorld, glm::vec3(0.18f, 0.42f, 0.78f), rtScene, 8, 1);
			jakeModel.appendRTCapsules(jakeWorld, glm::vec3(0.92f, 0.68f, 0.06f), rtScene, 8, 2);

			std::vector<SceneObject*> nearest;
			nearest.reserve(objects.size());
			for (SceneObject &o : objects) {
				if (o.distToFocus < 1200.0f) nearest.push_back(&o);
			}
			std::sort(nearest.begin(), nearest.end(),
					  [](const SceneObject *a, const SceneObject *b) { return a->distToFocus < b->distToFocus; });

			int nextPropOwner = 10;
			for (SceneObject *o : nearest) {
				if ((int)rtScene.capA.size() >= MAX_CAPSULES || nextPropOwner >= 99) break;
				o->rtOwnerId = nextPropOwner++;
				addPropRTCapsules(*o, rtScene, propGltf);
			}
		}

		glm::mat4 viewMatrix = glm::lookAt(eye_center, lookat, up);
		glm::mat4 projectionMatrix = glm::perspective(glm::radians(FoV), (float)windowWidth / (float)windowHeight, zNear, zFar);
		glm::mat4 vp = projectionMatrix * viewMatrix;
		glm::vec3 camForward = glm::normalize(lookat - eye_center);

		glm::vec3 sunDirection = glm::normalize(glm::vec3(
			cosf(sunAzimuth) * cosf(SUN_ELEVATION), sinf(SUN_ELEVATION), sinf(sunAzimuth) * cosf(SUN_ELEVATION)));
		float rw[NUM_REALMS];
		realmWeights(sceneFocus.x, sceneFocus.z, rw);
		int currentRealm = dominantRealm(rw);
		Palette pal = blendPalette(rw, sunDirection);

		// ==================== PASS 1: OPAQUE HDR + VIEW NORMALS ====================
		post.beginScene();

		renderer.drawSky(vp, eye_center, sunDirection, pal);
		renderer.beginFrame(viewMatrix, eye_center, sunDirection, pal, (float)currentTime,
							textures, windowWidth, windowHeight, sceneFocus, rtQuality, rtScene, bvhScene);

		renderer.draw(groundMesh, vp, glm::translate(glm::mat4(1.0f), glm::vec3(sceneFocus.x, 0.0f, sceneFocus.z)),
					  glm::vec3(1.0f), MAT_GROUND, 0);

		auto inFrontOfCamera = [&](const SceneObject &o) {
			return glm::dot(o.p - eye_center, camForward) > -250.0f;
		};

		std::vector<const SceneObject*> iceCones;
		for (const SceneObject &o : objects) {
			if (!inFrontOfCamera(o)) continue;
			if (o.prop == P_ICE_CONE) {
				iceCones.push_back(&o);
				continue;
			}
			if (propGltf[o.prop] != nullptr) {
				renderer.drawGltf(*propGltf[o.prop], vp, objectModel(o), false, o.rtOwnerId);
			} else {
				renderer.draw(propMeshes[o.prop], vp, objectModel(o), o.tint, PROP_INFO[o.prop].material, o.rtOwnerId);
			}
		}

		renderer.drawGltf(finnModel, vp, finnWorld, false, 1);
		renderer.drawGltf(jakeModel, vp, jakeWorld, false, 2);

		if (rtQuality == 0) {
			post.setColorOnlyTarget(true);
			glEnable(GL_STENCIL_TEST);
			glStencilFunc(GL_EQUAL, 0, 0xFF);
			glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glDepthMask(GL_FALSE);
			glDisable(GL_CULL_FACE);
			renderer.setShadowPass(true);

			renderer.drawGltf(finnModel, vp, finnWorld, true, 1);
			renderer.drawGltf(jakeModel, vp, jakeWorld, true, 2);
			for (const SceneObject &o : objects) {
				if (!PROP_INFO[o.prop].shadow || o.dist > 1100.0f || !inFrontOfCamera(o)) continue;
				if (propGltf[o.prop] != nullptr) {
					renderer.drawGltf(*propGltf[o.prop], vp, objectModel(o), true, 0);
				} else {
					renderer.draw(propMeshes[o.prop], vp, objectModel(o), o.tint, MAT_VERTEX, 0);
				}
			}

			renderer.setShadowPass(false);
			glEnable(GL_CULL_FACE);
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);
			glDisable(GL_STENCIL_TEST);
			post.setColorOnlyTarget(false);
		}

		// ==================== PASS 2: RAY-TRACED REFRACTIVE ICE CONES ====================
		if (!iceCones.empty()) {
			std::sort(iceCones.begin(), iceCones.end(),
					  [](const SceneObject *a, const SceneObject *b) { return a->dist > b->dist; });
			post.snapshotBackgroundForRefraction();
			renderer.bindBackgroundTexture(post.bgColorTex);
			for (const SceneObject *o : iceCones) {
				renderer.draw(propMeshes[P_ICE_CONE], vp, objectModel(*o), o->tint, MAT_ICE, o->rtOwnerId);
			}
		}

		// ==================== PASS 3: SSAO + SELECTIVE HDR BLOOM + ACES ====================
		post.finishAndPresent(ssaoEnabled, bloomEnabled, projectionMatrix);

		frames++;
		double nowReal = glfwGetTime();                     
		if (nowReal - fpsWindowStart >= 1.0) {
			float fps = (float)(frames / (nowReal - fpsWindowStart));
			frames = 0;
			fpsWindowStart = nowReal;
			std::stringstream stream;
			stream << std::fixed << std::setprecision(1)
				<< "Land of Ooo - " << REALMS[currentRealm].name
				<< " | FPS: " << fps
				<< " | RT(R): " << rtLabels[rtQuality]
				<< " | SSAO(O): " << (ssaoEnabled ? "ON" : "OFF")
				<< " | Bloom(B): " << (bloomEnabled ? "ON" : "OFF")
				<< " | Cam(C): " << (freeCamera ? "Free" : "Orbit");
			glfwSetWindowTitle(window, stream.str().c_str());
		}

		glfwSwapBuffers(window);
		glfwPollEvents();
	} while (!glfwWindowShouldClose(window));

	bvhScene.cleanup();
	post.cleanup();
	renderer.cleanup();
	glfwTerminate();
	return 0;
}

static void framebuffer_size_callback(GLFWwindow *window, int width, int height) {
	if (width <= 0 || height <= 0) return;
	windowWidth = width;
	windowHeight = height;
	glViewport(0, 0, width, height);
	framebufferResized = true;
}

static void mouse_button_callback(GLFWwindow *window, int button, int action, int mods) {
	if (button == GLFW_MOUSE_BUTTON_LEFT) {
		if (action == GLFW_PRESS) {
			mouseDragging = true;
			glfwGetCursorPos(window, &lastMouseX, &lastMouseY);
		} else if (action == GLFW_RELEASE) {
			mouseDragging = false;
		}
	}
}

static void cursor_pos_callback(GLFWwindow *window, double xpos, double ypos) {
	if (!mouseDragging) return;
	float dx = (float)(xpos - lastMouseX);
	float dy = (float)(ypos - lastMouseY);
	lastMouseX = xpos;
	lastMouseY = ypos;

	const float sensitivity = 0.005f;
	if (!freeCamera) {
		camOrbitYaw   -= dx * sensitivity;
		camOrbitPitch += dy * sensitivity;
		camOrbitPitch = glm::clamp(camOrbitPitch, 0.03f, 1.35f);
	} else {
		freeCamYaw   -= dx * sensitivity;
		freeCamPitch -= dy * sensitivity;
		freeCamPitch = glm::clamp(freeCamPitch, -1.45f, 1.45f);
	}
}

static void scroll_callback(GLFWwindow *window, double xoffset, double yoffset) {
	if (!freeCamera) {
		camDistance -= (float)yoffset * 25.0f;
		camDistance = glm::clamp(camDistance, 130.0f, 1200.0f);
	} else {
		freeCamSpeed = glm::clamp(freeCamSpeed + (float)yoffset * 40.0f, 80.0f, 1200.0f);
	}
}

static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode) {
	if (action != GLFW_PRESS) return;

	if (key == GLFW_KEY_C) {
		freeCamera = !freeCamera;
		if (freeCamera) {
			freeCamPos = eye_center;
			glm::vec3 d = glm::normalize(lookat - eye_center);
			freeCamPitch = asinf(glm::clamp(d.y, -0.99f, 0.99f));
			freeCamYaw = atan2f(-d.x, -d.z);
		}
	}
	if (key == GLFW_KEY_P) {
		autoWalk = !autoWalk;
		if (autoWalk) animateInPlace = false;
	}
	if (key == GLFW_KEY_I) {
		animateInPlace = !animateInPlace;
		if (animateInPlace) autoWalk = false;
	}
	if (key == GLFW_KEY_O)             ssaoEnabled = !ssaoEnabled;
	if (key == GLFW_KEY_R)             rtQuality = (rtQuality + 1) % 4;
	if (key == GLFW_KEY_B)             bloomEnabled = !bloomEnabled;
	if (key == GLFW_KEY_MINUS)         userGapOffset -= 30.0f;
	if (key == GLFW_KEY_EQUAL)         userGapOffset += 30.0f;
	if (key == GLFW_KEY_F)             flipGltfFacing = !flipGltfFacing;
	if (key == GLFW_KEY_SPACE)         playAnimation = !playAnimation;
	if (key == GLFW_KEY_RIGHT_BRACKET) playbackSpeed = std::min(playbackSpeed + 0.25f, 4.0f);
	if (key == GLFW_KEY_LEFT_BRACKET)  playbackSpeed = std::max(playbackSpeed - 0.25f, 0.25f);
	if (key >= GLFW_KEY_1 && key <= GLFW_KEY_5) teleportTarget = key - GLFW_KEY_1;
	if (key == GLFW_KEY_ESCAPE)        glfwSetWindowShouldClose(window, GL_TRUE);
}