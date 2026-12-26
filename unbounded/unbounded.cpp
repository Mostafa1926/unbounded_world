#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

// tiny_gltf.h (from Lab 4) loads walking.glb / running.glb and pulls in stb_image.h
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

// ---------------------------------------------------------------------------
// Search paths (assets/ sits right beside shaders/)
// ---------------------------------------------------------------------------
static const std::vector<std::string> SHADER_DIRS  = { "../lab4/shaders/",  "shaders/",  "../shaders/",  "../../shaders/",  "./" };
static const std::vector<std::string> TEXTURE_DIRS = { "../lab4/textures/", "textures/", "../textures/", "../../textures/", "./" };
static const std::vector<std::string> ASSET_DIRS   = { "../lab4/assets/",   "assets/",   "../assets/",   "../../assets/",   "./" };

// ---------------------------------------------------------------------------
// Camera & runtime settings
// ---------------------------------------------------------------------------
static glm::vec3 eye_center(0.0f, 170.0f, 430.0f);
static glm::vec3 lookat(0.0f, 95.0f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 8.0f;
static float zFar = 3500.0f;

// Camera control state (Follow/Orbit mode vs Free-Fly mode)
static bool freeCamera = false;          // Key C toggles Free-Fly vs Follow-Orbit
static float camOrbitYaw = 0.0f;         // Orbit offset around characters (radians)
static float camOrbitPitch = 0.24f;      // Orbit elevation angle (radians)
static float camDistance = 430.0f;       // Slightly wider default so separated pair frames cleanly

static glm::vec3 freeCamPos(0.0f, 170.0f, 430.0f);
static float freeCamYaw = 0.0f;          // 0 = looking along -Z
static float freeCamPitch = -0.16f;
static float freeCamSpeed = 350.0f;

static bool mouseDragging = false;
static double lastMouseX = 0.0, lastMouseY = 0.0;

static bool playAnimation = true;        // Space pauses/resumes animations
static bool autoWalk = false;            // Key P: continuously walk/run forward seamlessly across loops
static bool animateInPlace = false;      // Key I: loop animations in place without world travel
static bool flipGltfFacing = false;      // Key F: flip GLB models 180 deg if exported facing -Z
static bool bloomEnabled = true;         // Key B: toggle screen-space HDR Bloom
static float playbackSpeed = 1.0f;       // Keys [ / ]: adjust playback speed
static float userGapOffset = 0.0f;       // Keys - / =: adjust separation between Finn and Jake live
static int teleportTarget = -1;          // Keys 1-5: jump to a realm

// Sun direction (pointing TOWARDS the sun). Keys Z / X rotate it.
static float sunAzimuth = 2.55f;
static const float SUN_ELEVATION = 0.60f;

static const float DEFAULT_WALK_SPEED = 140.0f;
static const float PI = glm::pi<float>();
static const int MAX_JOINTS = 128;

static float hash2(int x, int z) {
	unsigned int n = (unsigned int)x * 73856093u ^ (unsigned int)z * 19349663u;
	n = (n << 13) ^ n;
	n = n * (n * n * 15731u + 789221u) + 1376312589u;
	return (n & 0x7fffffffu) / float(0x7fffffff);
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
	  glm::vec3(0.60f, 0.74f, 0.90f), glm::vec3(0.12f, 0.30f, 0.66f), glm::vec3(1.00f, 0.90f, 0.74f) * 3.0f, glm::vec3(0.58f, 0.38f, 0.14f), 0.00085f },
	{ "Grasslands",    glm::vec2(0.0f, REALM_SPACING),
	  glm::vec3(0.62f, 0.80f, 0.95f), glm::vec3(0.15f, 0.38f, 0.80f), glm::vec3(1.00f, 0.95f, 0.82f) * 3.0f, glm::vec3(0.12f, 0.30f, 0.06f), 0.00070f },
	{ "Candy Kingdom", glm::vec2(0.0f, -REALM_SPACING),
	  glm::vec3(0.95f, 0.70f, 0.85f), glm::vec3(0.45f, 0.45f, 0.90f), glm::vec3(1.00f, 0.86f, 0.86f) * 3.0f, glm::vec3(0.80f, 0.35f, 0.55f), 0.00090f },
	{ "Ice Kingdom",   glm::vec2(-REALM_SPACING, 0.0f),
	  glm::vec3(0.80f, 0.90f, 1.00f), glm::vec3(0.35f, 0.55f, 0.85f), glm::vec3(0.85f, 0.92f, 1.00f) * 2.8f, glm::vec3(0.75f, 0.82f, 0.92f), 0.00105f },
	{ "Fire Kingdom",  glm::vec2(REALM_SPACING, 0.0f),
	  glm::vec3(0.95f, 0.45f, 0.15f), glm::vec3(0.25f, 0.05f, 0.05f), glm::vec3(1.00f, 0.55f, 0.30f) * 2.6f, glm::vec3(0.12f, 0.06f, 0.05f), 0.00120f },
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
		glm::vec3 skyAvg = glm::mix(r.skyHorizon, r.skyZenith, 0.8f);
		glm::vec3 bounce = r.groundAlbedo * (r.sunColor * std::max(sunDir.y, 0.0f) * 0.8f + skyAvg) * 0.75f;
		p.skyHorizon += w[i] * r.skyHorizon;
		p.skyZenith += w[i] * r.skyZenith;
		p.sunColor += w[i] * r.sunColor;
		p.groundBounce += w[i] * bounce;
		p.fogDensity += w[i] * r.fogDensity;
	}
	return p;
}

// ---------------------------------------------------------------------------
// File & shader loading helpers
// ---------------------------------------------------------------------------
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
		std::cerr << "ERROR: shader file '" << name << "' not found. Searched:";
		for (const std::string &d : SHADER_DIRS) std::cerr << " " << d;
		std::cerr << std::endl;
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

// ---------------------------------------------------------------------------
// Procedural mesh builder (for scenery props and ground)
// ---------------------------------------------------------------------------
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
// GLTF / GLB SKELETAL MODEL LOADER (using tiny_gltf.h from Lab 4)
// - Caches animation keyframes once on load (zero per-frame heap allocs)
// - Detects & cancels baked model-space root motion (no snap-back on loop!)
// - Smoothly crossfades non-looping end poses when needed
// - Measures multi-frame horizontal span so Finn & Jake stay cleanly separated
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
	int path = 0; // 0 = translation, 1 = rotation, 2 = scale
};

struct GltfModel {
	tinygltf::Model model;
	bool loaded = false;
	float duration = 0.0f;

	glm::mat4 normalizeMat = glm::mat4(1.0f);
	glm::mat4 rootCancelMat = glm::mat4(1.0f);
	float normalizeScale = 1.0f;
	float maxHalfSpanXZ = 60.0f;

	// Model-space root motion cancellation & speed metrics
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
	std::vector<GltfAnimSampler> animSamplers;
	std::vector<GltfAnimChannel> animChannels;

	// Cached start-pose values for optional smooth loop crossfade
	std::vector<glm::vec3> startT;
	std::vector<glm::quat> startR;
	std::vector<glm::vec3> startS;
	std::vector<bool> hasAnimT, hasAnimR, hasAnimS;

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

			// Optional smooth crossfade into frame 0 if the end pose doesn't match cleanly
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
						// Skip rootMotionNode translation so forward cancellation stays steady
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

		// Build skeleton-root candidate list (never picks hands/feet!)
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
			// Prefer the candidate with largest horizontal drift (ties go to the root joint added first)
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

	bool load(const std::string &filename, float targetHeight) {
		std::string fullPath;
		if (!findFile(ASSET_DIRS, filename, fullPath)) {
			std::cerr << "WARNING: GLB asset '" << filename << "' not found. Searched:";
			for (const std::string &d : ASSET_DIRS) std::cerr << " " << d;
			std::cerr << std::endl;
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

		// 1. Upload embedded textures
		glTextures.assign(model.textures.size(), 0);
		for (size_t t = 0; t < model.textures.size(); ++t) {
			int imgIdx = model.textures[t].source;
			if (imgIdx < 0 || imgIdx >= (int)model.images.size()) continue;
			const tinygltf::Image &img = model.images[imgIdx];
			if (img.image.empty() || img.width <= 0 || img.height <= 0) continue;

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

		// 2. Build node hierarchy + parent lookup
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

		// 3. Load skins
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

		// 4. Cache animation samplers & channels once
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

		// 5. Build GPU buffers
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

				if (prim.material >= 0 && prim.material < (int)model.materials.size()) {
					const tinygltf::Material &mat = model.materials[prim.material];
					gp.doubleSided = mat.doubleSided;
					const auto &bcf = mat.pbrMetallicRoughness.baseColorFactor;
					if (bcf.size() >= 3) gp.baseColorFactor = glm::vec3((float)bcf[0], (float)bcf[1], (float)bcf[2]);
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

		loaded = !primitives.empty();
		if (!loaded) return false;

		// 6. Measure rough raw height at frame 0, then detect root motion & loop mismatch
		evaluateNodesOnly(0.0f, false, false);
		computeSkinMatrices();
		glm::vec3 b0Min, b0Max;
		computeVertexBounds(b0Min, b0Max, false);
		float rawHeight = std::max(0.0f, b0Max.y - b0Min.y);

		detectRootMotion(rawHeight);
		detectLoopMismatch();

		// 7. Sample 8 stabilized frames across the cycle to compute ground level & true horizontal width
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

		for (auto &gp : primitives) {
			gp.restPositions.clear(); gp.restPositions.shrink_to_fit();
			gp.restJoints.clear();    gp.restJoints.shrink_to_fit();
			gp.restWeights.clear();   gp.restWeights.shrink_to_fit();
		}

		float h = maxY - minY;
		if (h > 1e-4f) {
			normalizeScale = targetHeight / h;
			normalizeMat = glm::scale(glm::mat4(1.0f), glm::vec3(normalizeScale)) *
						   glm::translate(glm::mat4(1.0f), glm::vec3(-centerXZ.x, -minY, -centerXZ.y));
			maxHalfSpanXZ = halfSpan * normalizeScale;
		}
		if (hasRootMotion) {
			naturalCycleDist = glm::length(rootEndModelXZ - rootRefModelXZ) * normalizeScale;
			if (duration > 1e-4f) naturalSpeed = naturalCycleDist / duration;
		}

		update(0.0f);

		std::cout << "Loaded GLB: " << fullPath
				  << " | dur=" << duration << "s"
				  << " | halfSpan=" << maxHalfSpanXZ
				  << " | rootMotion=" << (hasRootMotion ? "YES" : "NO");
		if (hasRootMotion) {
			std::cout << " (node=" << rootMotionNode
					  << ", cycleDist=" << naturalCycleDist
					  << ", speed=" << naturalSpeed << ")";
		}
		std::cout << " | loopFade=" << (needsLoopCrossfade ? "YES" : "NO") << std::endl;
		return true;
	}

	void update(float timeSec) {
		if (!loaded) return;
		evaluateNodesOnly(timeSec, true, true);

		// Cancel horizontal (X/Z) baked root motion in model space so every loop continues cleanly
		// from the exact spot the previous loop ended, while preserving vertical bounce (Y).
		if (hasRootMotion && rootMotionNode >= 0 && rootMotionNode < (int)globalTransforms.size()) {
			glm::vec3 curRoot(globalTransforms[rootMotionNode][3]);
			glm::vec2 deltaXZ(curRoot.x - rootRefModelXZ.x, curRoot.z - rootRefModelXZ.y);
			rootCancelMat = glm::translate(glm::mat4(1.0f), glm::vec3(-deltaXZ.x, 0.0f, -deltaXZ.y));
		} else {
			rootCancelMat = glm::mat4(1.0f);
		}

		computeSkinMatrices();
	}
};

// ---------------------------------------------------------------------------
// Renderer + HDR Bloom & Refraction Post-Processor
// ---------------------------------------------------------------------------
enum Material { MAT_VERTEX = 0, MAT_GROUND = 1, MAT_ROCK = 2, MAT_CACTUS = 3, MAT_EMISSIVE = 4, MAT_GLTF = 5, MAT_ICE = 6 };
static const int NUM_TEXTURES = 7;

struct PostProcessor {
	GLuint sceneFBO = 0, sceneColorTex = 0, depthStencilRBO = 0;
	GLuint bgFBO = 0, bgColorTex = 0;
	GLuint pingpongFBO[2] = { 0, 0 };
	GLuint pingpongTex[2] = { 0, 0 };
	GLuint blurProg = 0, compProg = 0, quadVAO = 0;
	int w = 0, h = 0;

	bool initialize(int width, int height) {
		blurProg = loadProgram("post.vert", "bloom_blur.frag");
		compProg = loadProgram("post.vert", "post_composite.frag");
		if (!blurProg || !compProg) return false;
		glGenVertexArrays(1, &quadVAO);
		resize(width, height);
		return true;
	}

	void destroyBuffers() {
		if (sceneFBO)        { glDeleteFramebuffers(1, &sceneFBO); sceneFBO = 0; }
		if (sceneColorTex)   { glDeleteTextures(1, &sceneColorTex); sceneColorTex = 0; }
		if (depthStencilRBO) { glDeleteRenderbuffers(1, &depthStencilRBO); depthStencilRBO = 0; }
		if (bgFBO)           { glDeleteFramebuffers(1, &bgFBO); bgFBO = 0; }
		if (bgColorTex)      { glDeleteTextures(1, &bgColorTex); bgColorTex = 0; }
		if (pingpongFBO[0])  { glDeleteFramebuffers(2, pingpongFBO); pingpongFBO[0] = pingpongFBO[1] = 0; }
		if (pingpongTex[0])  { glDeleteTextures(2, pingpongTex); pingpongTex[0] = pingpongTex[1] = 0; }
	}

	static GLuint makeHDRTex(int tw, int th) {
		GLuint t = 0;
		glGenTextures(1, &t);
		glBindTexture(GL_TEXTURE_2D, t);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, tw, th, 0, GL_RGBA, GL_FLOAT, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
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
		sceneColorTex = makeHDRTex(w, h);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColorTex, 0);

		glGenRenderbuffers(1, &depthStencilRBO);
		glBindRenderbuffer(GL_RENDERBUFFER, depthStencilRBO);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencilRBO);

		glGenFramebuffers(1, &bgFBO);
		glBindFramebuffer(GL_FRAMEBUFFER, bgFBO);
		bgColorTex = makeHDRTex(w, h);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bgColorTex, 0);

		int bw = std::max(1, w / 2), bh = std::max(1, h / 2);
		glGenFramebuffers(2, pingpongFBO);
		for (int i = 0; i < 2; ++i) {
			pingpongTex[i] = makeHDRTex(bw, bh);
			glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pingpongTex[i], 0);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	void beginScene() {
		glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
		glViewport(0, 0, w, h);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	}

	void snapshotBackgroundForRefraction() {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneFBO);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, bgFBO);
		glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
	}

	void finishAndPresent(bool doBloom) {
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		glBindVertexArray(quadVAO);

		int bw = std::max(1, w / 2), bh = std::max(1, h / 2);
		if (doBloom) {
			glUseProgram(blurProg);
			glUniform1i(glGetUniformLocation(blurProg, "inputTex"), 0);
			glUniform1f(glGetUniformLocation(blurProg, "threshold"), 1.05f);
			glViewport(0, 0, bw, bh);

			glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[0]);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, sceneColorTex);
			glUniform1i(glGetUniformLocation(blurProg, "passType"), 0);
			glDrawArrays(GL_TRIANGLES, 0, 3);

			for (int i = 0; i < 3; ++i) {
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

		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, sceneColorTex);
		glUniform1i(glGetUniformLocation(compProg, "sceneTex"), 0);

		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, pingpongTex[0]);
		glUniform1i(glGetUniformLocation(compProg, "bloomTex"), 1);

		glUniform1i(glGetUniformLocation(compProg, "bloomEnabled"), doBloom ? 1 : 0);
		glUniform1f(glGetUniformLocation(compProg, "bloomStrength"), 0.45f);
		glDrawArrays(GL_TRIANGLES, 0, 3);

		glBindVertexArray(0);
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_CULL_FACE);
	}

	void cleanup() {
		destroyBuffers();
		if (blurProg) glDeleteProgram(blurProg);
		if (compProg) glDeleteProgram(compProg);
		if (quadVAO)  glDeleteVertexArrays(1, &quadVAO);
	}
};

struct Renderer {
	GLuint programID = 0, skyProgramID = 0, skyVAO = 0;
	GLint vpID = -1, modelID = -1, jointsID = -1, skinnedID = -1, materialID = -1, tintID = -1;
	GLint shadowPassID = -1, timeID = -1, camID = -1, sunDirID = -1, sunColorID = -1;
	GLint horizonID = -1, zenithID = -1, bounceID = -1, fogID = -1, realmCenterID = -1;
	GLint albedoTexID = -1, hasAlbedoTexID = -1, bgTexID = -1, screenSizeID = -1;
	GLint texIDs[NUM_TEXTURES];
	GLint skyInvVPID = -1, skyCamID = -1, skySunDirID = -1, skySunColorID = -1, skyHorizonID = -1, skyZenithID = -1;
	glm::vec2 centers[NUM_REALMS];

	bool initialize() {
		programID = loadProgram("realm.vert", "realm.frag");
		skyProgramID = loadProgram("sky.vert", "sky.frag");
		if (!programID || !skyProgramID) return false;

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
		albedoTexID = glGetUniformLocation(programID, "texAlbedo");
		hasAlbedoTexID = glGetUniformLocation(programID, "hasAlbedoTex");
		bgTexID = glGetUniformLocation(programID, "texBg");
		screenSizeID = glGetUniformLocation(programID, "screenSize");

		const char *texNames[NUM_TEXTURES] = { "texGround0", "texGround1", "texGround2", "texGround3", "texGround4", "texRock", "texCactus" };
		for (int i = 0; i < NUM_TEXTURES; ++i) texIDs[i] = glGetUniformLocation(programID, texNames[i]);

		skyInvVPID = glGetUniformLocation(skyProgramID, "invViewProj");
		skyCamID = glGetUniformLocation(skyProgramID, "cameraPos");
		skySunDirID = glGetUniformLocation(skyProgramID, "sunDir");
		skySunColorID = glGetUniformLocation(skyProgramID, "sunColor");
		skyHorizonID = glGetUniformLocation(skyProgramID, "skyHorizon");
		skyZenithID = glGetUniformLocation(skyProgramID, "skyZenith");

		for (int i = 0; i < NUM_REALMS; ++i) centers[i] = REALMS[i].center;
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

	void beginFrame(const glm::vec3 &cameraPos, const glm::vec3 &sunDirection, const Palette &pal, float time,
					const GLuint textures[NUM_TEXTURES], int fbW, int fbH) {
		glUseProgram(programID);
		glUniform3fv(camID, 1, &cameraPos[0]);
		glUniform3fv(sunDirID, 1, &sunDirection[0]);
		glUniform3fv(sunColorID, 1, &pal.sunColor[0]);
		glUniform3fv(horizonID, 1, &pal.skyHorizon[0]);
		glUniform3fv(zenithID, 1, &pal.skyZenith[0]);
		glUniform3fv(bounceID, 1, &pal.groundBounce[0]);
		glUniform1f(fogID, pal.fogDensity);
		glUniform1f(timeID, time);
		glUniform2fv(realmCenterID, NUM_REALMS, &centers[0][0]);
		glUniform2f(screenSizeID, (float)fbW, (float)fbH);
		glUniform1i(shadowPassID, 0);
		glUniform1i(hasAlbedoTexID, 0);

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

	void draw(const Mesh &mesh, const glm::mat4 &vp, const glm::mat4 &model, const glm::vec3 &tint, int material) {
		glUseProgram(programID);
		glUniformMatrix4fv(vpID, 1, GL_FALSE, &vp[0][0]);
		glUniformMatrix4fv(modelID, 1, GL_FALSE, &model[0][0]);
		glUniform3fv(tintID, 1, &tint[0]);
		glUniform1i(materialID, material);
		glUniform1i(skinnedID, 0);
		glUniform1i(hasAlbedoTexID, 0);

		glBindVertexArray(mesh.vao);
		glDrawArrays(GL_TRIANGLES, 0, mesh.vertexCount);
		glBindVertexArray(0);
	}

	void drawGltf(const GltfModel &gltf, const glm::mat4 &vp, const glm::mat4 &worldModel, bool shadowMode) {
		if (!gltf.loaded) return;
		glUseProgram(programID);
		glUniformMatrix4fv(vpID, 1, GL_FALSE, &vp[0][0]);

		// Apply rootCancelMat in model space BEFORE normalizeMat so hips/root stay pinned seamlessly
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
	const glm::vec3 white(0.93f, 0.96f, 1.0f), blue(0.72f, 0.84f, 0.98f);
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
	for (const std::string &dir : TEXTURE_DIRS) {
		int w, h, channels;
		unsigned char *data = stbi_load((dir + file).c_str(), &w, &h, &channels, 3);
		if (data) {
			Image img; img.w = w; img.h = h; img.rgb.assign(data, data + w * h * 3);
			stbi_image_free(data);
			std::cout << "Loaded texture: " << dir + file << std::endl;
			return uploadTexture(img, true);
		}
	}
	return uploadTexture(fallback(), true);
}

// ===========================================================================
// SCENERY PROPS (including Big Transparent Refractive Ice Cones)
// ===========================================================================
enum PropId {
	P_CACTUS = 0, P_ROCK,
	P_TREE, P_BUSH,
	P_LOLLIPOP, P_CANE, P_GUMDROP,
	P_ICE_CONE, P_PINE,
	P_SPIRE, P_LAVA, P_FIRE,
	NUM_PROPS
};

struct PropInfo {
	int material;
	float scaleMin, scaleMax;
	float colRadius;
	bool shadow;
};

static const PropInfo PROP_INFO[NUM_PROPS] = {
	{ MAT_CACTUS,   0.70f,  1.30f, 14.0f, true  },
	{ MAT_ROCK,    30.0f,  80.0f,  0.75f, true  },
	{ MAT_VERTEX,   0.80f,  1.40f, 14.0f, true  },
	{ MAT_VERTEX,   0.80f,  1.40f, 22.0f, true  },
	{ MAT_VERTEX,   0.80f,  1.40f,  7.0f, true  },
	{ MAT_VERTEX,   0.80f,  1.40f,  8.0f, true  },
	{ MAT_VERTEX,   0.70f,  1.50f, 28.0f, true  },
	{ MAT_ICE,      0.85f,  1.65f, 44.0f, true  },
	{ MAT_VERTEX,   0.80f,  1.40f, 20.0f, true  },
	{ MAT_ROCK,     0.80f,  1.50f, 24.0f, true  },
	{ MAT_EMISSIVE, 0.80f,  1.50f,  0.0f, false },
	{ MAT_EMISSIVE, 0.80f,  1.40f, 10.0f, false },
};

static Mesh buildCactus() {
	MeshBuilder b; const glm::vec3 w(1.0f); const SkinFn fn = rigid(0);
	tubeY(b, 0, 0, -3.0f, 130.0f, 11.0f, 10.0f, 0.0f, 0.9f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(-6, 72, 0), glm::vec3(-42.5f, 72, 0), 6.5f, 6.5f, 0.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(-36, 72, 0), glm::vec3(-36, 112.5f, 0), 6.5f, 6.0f, 1.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(6, 54, 0), glm::vec3(42.5f, 54, 0), 6.5f, 6.5f, 0.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	tubeBetween(b, glm::vec3(36, 54, 0), glm::vec3(36, 86.5f, 0), 6.5f, 6.0f, 1.0f, 1.0f, glm::vec2(1.0f), w, fn, 40, 14.0f, 10, 0.07f);
	return b.upload();
}

static Mesh buildRock() {
	MeshBuilder b; const glm::vec3 w(1.0f); const SkinFn fn = rigid(0);
	b.addLathe(glm::vec3(-0.15f, 0.26f, 0.0f), glm::vec3(1.0f, 0.1f, 0.15f), makeProfile(0.30f, 0.5f, 0.5f, 1.0f, 1.0f, 3, 8), glm::vec2(0.74f, 1.0f), w, fn, 36, 3, 0.07f);
	b.addLathe(glm::vec3(0.68f, 0.12f, 0.28f), glm::vec3(0.7f, 0.2f, 0.7f), makeProfile(0.10f, 0.25f, 0.25f, 1.0f, 1.0f, 2, 7), glm::vec2(0.8f, 1.0f), w, fn, 28, 4, 0.08f);
	b.addLathe(glm::vec3(-0.58f, 0.10f, -0.36f), glm::vec3(0.3f, 1.0f, 0.2f), makeProfile(0.0f, 0.20f, 0.20f, 1.0f, 1.0f, 1, 7), glm::vec2(1.0f, 0.8f), w, fn, 24, 5, 0.08f);
	return b.upload();
}

static Mesh buildTree() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	tubeY(b, 0, 0, -3.0f, 85.0f, 9.0f, 6.5f, 0.0f, 0.6f, glm::vec2(1.0f), glm::vec3(0.45f, 0.30f, 0.16f), fn, 16, 14.0f);
	ellipsoid(b, glm::vec3(0, 118, 0), glm::vec3(0, 1, 0), 46.0f, 0.85f, glm::vec2(1.0f), glm::vec3(0.20f, 0.55f, 0.20f), fn, 28);
	ellipsoid(b, glm::vec3(-28, 98, 12), glm::vec3(0, 1, 0), 32.0f, 0.85f, glm::vec2(1.0f), glm::vec3(0.24f, 0.62f, 0.22f), fn, 24);
	ellipsoid(b, glm::vec3(26, 100, -14), glm::vec3(0, 1, 0), 34.0f, 0.85f, glm::vec2(1.0f), glm::vec3(0.18f, 0.50f, 0.18f), fn, 24);
	return b.upload();
}

static Mesh buildBush() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	ellipsoid(b, glm::vec3(0, 16, 0), glm::vec3(0, 1, 0), 24.0f, 0.75f, glm::vec2(1.0f), glm::vec3(0.22f, 0.56f, 0.20f), fn, 24);
	ellipsoid(b, glm::vec3(-20, 12, 8), glm::vec3(0, 1, 0), 17.0f, 0.8f, glm::vec2(1.0f), glm::vec3(0.26f, 0.62f, 0.24f), fn, 20);
	ellipsoid(b, glm::vec3(18, 12, -6), glm::vec3(0, 1, 0), 18.0f, 0.8f, glm::vec2(1.0f), glm::vec3(0.18f, 0.50f, 0.18f), fn, 20);
	return b.upload();
}

static Mesh buildLollipop() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	tubeY(b, 0, 0, -3.0f, 108.0f, 3.6f, 3.6f, 0.0f, 0.0f, glm::vec2(1.0f), glm::vec3(0.98f, 0.96f, 0.94f), fn, 12);
	ellipsoid(b, glm::vec3(0, 128, 0), glm::vec3(0, 0, 1), 26.0f, 0.22f, glm::vec2(1.0f), glm::vec3(0.95f, 0.45f, 0.70f), fn, 32);
	ellipsoid(b, glm::vec3(0, 128, 0), glm::vec3(0, 0, 1), 17.0f, 0.35f, glm::vec2(1.0f), glm::vec3(1.0f, 0.92f, 0.95f), fn, 28);
	return b.upload();
}

static Mesh buildCane() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	const glm::vec3 red(0.90f, 0.10f, 0.18f), white(0.98f, 0.96f, 0.94f);
	for (int i = 0; i < 10; ++i)
		tubeY(b, 0, 0, i * 11.0f, (i + 1) * 11.0f, 5.5f, 5.5f, 0.0f, 0.0f, glm::vec2(1.0f), (i % 2) ? white : red, fn, 16);
	glm::vec3 prev(0.0f, 110.0f, 0.0f);
	for (int i = 1; i <= 6; ++i) {
		float th = PI - PI * (float)i / 6.0f;
		glm::vec3 pt(14.0f + 14.0f * cosf(th), 110.0f + 14.0f * sinf(th), 0.0f);
		tubeBetween(b, prev, pt, 5.5f, 5.5f, 1.0f, 1.0f, glm::vec2(1.0f), (i % 2) ? white : red, fn, 16);
		prev = pt;
	}
	return b.upload();
}

static Mesh buildGumdrop() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	ellipsoid(b, glm::vec3(0, 8, 0), glm::vec3(0, 1, 0), 30.0f, 0.85f, glm::vec2(1.0f), glm::vec3(1.0f), fn, 28);
	return b.upload();
}

static Mesh buildIceCone() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	const glm::vec3 ice(0.80f, 0.94f, 1.0f);
	tubeBetween(b, glm::vec3(0, -4, 0), glm::vec3(0, 260, 0), 48.0f, 1.5f, 0.0f, 0.8f, glm::vec2(1.0f), ice, fn, 28, 26.0f);
	tubeBetween(b, glm::vec3(32, -4, 14), glm::vec3(54, 145, 22), 26.0f, 1.2f, 0.0f, 0.8f, glm::vec2(1.0f), ice, fn, 20, 24.0f);
	tubeBetween(b, glm::vec3(-28, -4, -18), glm::vec3(-46, 120, -28), 22.0f, 1.0f, 0.0f, 0.8f, glm::vec2(1.0f), ice, fn, 20, 24.0f);
	return b.upload();
}

static Mesh buildPine() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	tubeY(b, 0, 0, -3.0f, 44.0f, 5.5f, 4.5f, 0.0f, 0.5f, glm::vec2(1.0f), glm::vec3(0.40f, 0.30f, 0.22f), fn, 10);
	tubeBetween(b, glm::vec3(0, 34, 0), glm::vec3(0, 98, 0), 32.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(0.62f, 0.80f, 0.92f), fn, 20);
	tubeBetween(b, glm::vec3(0, 68, 0), glm::vec3(0, 130, 0), 25.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(0.72f, 0.86f, 0.96f), fn, 20);
	tubeBetween(b, glm::vec3(0, 100, 0), glm::vec3(0, 162, 0), 18.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(0.88f, 0.95f, 1.0f), fn, 20);
	return b.upload();
}

static Mesh buildSpire() {
	MeshBuilder b; const SkinFn fn = rigid(0); const glm::vec3 w(1.0f);
	tubeBetween(b, glm::vec3(0, -3, 0), glm::vec3(0, 150, 0), 24.0f, 2.0f, 0.0f, 0.5f, glm::vec2(1.0f), w, fn, 12, 14.0f);
	tubeBetween(b, glm::vec3(26, -3, 10), glm::vec3(30, 92, 14), 16.0f, 2.0f, 0.0f, 0.5f, glm::vec2(1.0f), w, fn, 12, 14.0f);
	tubeBetween(b, glm::vec3(-22, -3, -8), glm::vec3(-26, 70, -12), 14.0f, 2.0f, 0.0f, 0.5f, glm::vec2(1.0f), w, fn, 12, 14.0f);
	return b.upload();
}

static Mesh buildLava() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	ellipsoid(b, glm::vec3(0, 1.0f, 0), glm::vec3(0, 1, 0), 60.0f, 0.03f, glm::vec2(1.0f, 0.85f), glm::vec3(1.0f, 0.38f, 0.06f), fn, 36);
	return b.upload();
}

static Mesh buildFire() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	tubeBetween(b, glm::vec3(0, 0, 0), glm::vec3(0, 100, 0), 12.0f, 1.5f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(1.0f, 0.35f, 0.05f), fn, 12);
	tubeBetween(b, glm::vec3(16, 0, 6), glm::vec3(20, 70, 8), 9.0f, 1.2f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(1.0f, 0.60f, 0.10f), fn, 12);
	tubeBetween(b, glm::vec3(-14, 0, -8), glm::vec3(-18, 58, -10), 8.0f, 1.2f, 0.0f, 1.0f, glm::vec2(1.0f), glm::vec3(1.0f, 0.80f, 0.20f), fn, 12);
	return b.upload();
}

static const float REALM_DENSITY[NUM_REALMS] = { 0.40f, 0.55f, 0.60f, 0.55f, 0.50f };

static int pickProp(int realm, float u) {
	switch (realm) {
		case REALM_DESERT: return u < 0.55f ? P_CACTUS : P_ROCK;
		case REALM_GRASS:  return u < 0.45f ? P_TREE : P_BUSH;
		case REALM_CANDY:  return u < 0.35f ? P_LOLLIPOP : (u < 0.70f ? P_CANE : P_GUMDROP);
		case REALM_ICE:    return u < 0.72f ? P_ICE_CONE : P_PINE;
		default:           return u < 0.35f ? P_SPIRE : (u < 0.75f ? P_LAVA : P_FIRE);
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
};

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

	// Load Finn (walking.glb) and Jake (running.glb) from assets/
	GltfModel finnModel, jakeModel;
	finnModel.load("walking.glb", 175.0f);
	jakeModel.load("running.glb", 110.0f);

	// Match world travel speed to Finn's extracted walk speed (falls back to 140 u/s)
	float baseMoveSpeed = (finnModel.naturalSpeed > 10.0f)
		? glm::clamp(finnModel.naturalSpeed, 80.0f, 300.0f)
		: DEFAULT_WALK_SPEED;

	// Gently match Jake's animation rate so he keeps lively stride pace alongside Finn
	float jakeRateScale = 1.0f;
	if (jakeModel.naturalSpeed > 10.0f) {
		jakeRateScale = glm::clamp(baseMoveSpeed / jakeModel.naturalSpeed, 0.70f, 1.35f);
	}

	// Compute wide, non-overlapping base separation from both animated bounding boxes
	float autoBaseGap = glm::clamp(finnModel.maxHalfSpanXZ + jakeModel.maxHalfSpanXZ + 130.0f, 220.0f, 380.0f);

	// Scenery meshes
	Mesh propMeshes[NUM_PROPS];
	propMeshes[P_CACTUS]   = buildCactus();
	propMeshes[P_ROCK]     = buildRock();
	propMeshes[P_TREE]     = buildTree();
	propMeshes[P_BUSH]     = buildBush();
	propMeshes[P_LOLLIPOP] = buildLollipop();
	propMeshes[P_CANE]     = buildCane();
	propMeshes[P_GUMDROP]  = buildGumdrop();
	propMeshes[P_ICE_CONE] = buildIceCone();
	propMeshes[P_PINE]     = buildPine();
	propMeshes[P_SPIRE]    = buildSpire();
	propMeshes[P_LAVA]     = buildLava();
	propMeshes[P_FIRE]     = buildFire();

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
	float fTime = 0.0f;
	unsigned long frames = 0;

	glm::vec3 botPosition(0.0f, 0.0f, 0.0f);  // Midpoint anchor between Finn & Jake
	float botYaw = 0.0f;
	float finnAnimTime = 0.0f;
	float jakeAnimTime = 0.0f;

	std::vector<SceneObject> objects;

	do {
		if (framebufferResized) {
			post.resize(windowWidth, windowHeight);
			framebufferResized = false;
		}

		double currentTime = glfwGetTime();
		float deltaTime = float(currentTime - lastTime);
		lastTime = currentTime;
		if (deltaTime > 0.1f) deltaTime = 0.1f;

		// ---- Input ----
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

		// Continuous forward/backward world travel (every loop continues right where the last one ended!)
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

		// Symmetrical separation around botPosition so both models stand cleanly apart
		float characterGap = glm::clamp(autoBaseGap + userGapOffset, 120.0f, 700.0f);
		glm::vec3 finnPosition = botPosition - botRight * (characterGap * 0.5f);
		glm::vec3 jakePosition = botPosition + botRight * (characterGap * 0.5f);

		// Camera matrices (centered on the midpoint between Finn and Jake)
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

		// ---- Infinite foreground scenery around sceneFocus ----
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
				if (o.prop == P_GUMDROP || o.prop == P_LOLLIPOP) o.tint = CANDY_COLORS[(int)(hash2(ix + 23, iz + 7) * 6.0f) % 6];
				if (o.prop == P_SPIRE) o.tint *= 0.40f;
				o.dist = glm::length(glm::vec2(px - eye_center.x, pz - eye_center.z));
				objects.push_back(o);
			}
		}

		// Collision push-out using true separated positions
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

		// ==================== PASS 1: OPAQUE HDR SCENE ====================
		post.beginScene();

		renderer.drawSky(vp, eye_center, sunDirection, pal);
		renderer.beginFrame(eye_center, sunDirection, pal, (float)currentTime, textures, windowWidth, windowHeight);

		renderer.draw(groundMesh, vp, glm::translate(glm::mat4(1.0f), glm::vec3(sceneFocus.x, 0.0f, sceneFocus.z)),
					  glm::vec3(1.0f), MAT_GROUND);

		auto objectModel = [](const SceneObject &o) {
			glm::mat4 m = glm::translate(glm::mat4(1.0f), o.p);
			m = glm::rotate(m, o.yaw, glm::vec3(0, 1, 0));
			return glm::scale(m, glm::vec3(o.scale));
		};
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
			renderer.draw(propMeshes[o.prop], vp, objectModel(o), o.tint, PROP_INFO[o.prop].material);
		}

		renderer.drawGltf(finnModel, vp, finnWorld, false);
		renderer.drawGltf(jakeModel, vp, jakeWorld, false);

		// Stencil-buffered planar shadows
		glEnable(GL_STENCIL_TEST);
		glStencilFunc(GL_EQUAL, 0, 0xFF);
		glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		glDisable(GL_CULL_FACE);
		renderer.setShadowPass(true);

		renderer.drawGltf(finnModel, vp, finnWorld, true);
		renderer.drawGltf(jakeModel, vp, jakeWorld, true);
		for (const SceneObject &o : objects) {
			if (!PROP_INFO[o.prop].shadow || o.dist > 1100.0f || !inFrontOfCamera(o)) continue;
			renderer.draw(propMeshes[o.prop], vp, objectModel(o), o.tint, MAT_VERTEX);
		}

		renderer.setShadowPass(false);
		glEnable(GL_CULL_FACE);
		glDepthMask(GL_TRUE);
		glDisable(GL_BLEND);
		glDisable(GL_STENCIL_TEST);

		// ==================== PASS 2: REFRACTIVE ICE CONES ====================
		if (!iceCones.empty()) {
			std::sort(iceCones.begin(), iceCones.end(),
					  [](const SceneObject *a, const SceneObject *b) { return a->dist > b->dist; });
			post.snapshotBackgroundForRefraction();
			renderer.bindBackgroundTexture(post.bgColorTex);
			for (const SceneObject *o : iceCones) {
				renderer.draw(propMeshes[P_ICE_CONE], vp, objectModel(*o), o->tint, MAT_ICE);
			}
		}

		// ==================== PASS 3: HDR BLOOM + ACES TONE MAP ====================
		post.finishAndPresent(bloomEnabled);

		frames++;
		fTime += deltaTime;
		if (fTime > 1.0f) {
			float fps = frames / fTime;
			frames = 0; fTime = 0;
			std::stringstream stream;
			stream << std::fixed << std::setprecision(1)
				   << "Land of Ooo - " << REALMS[currentRealm].name
				   << " | FPS: " << fps
				   << " | Cam(C): " << (freeCamera ? "Free-Fly" : "Orbit")
				   << " | AutoWalk(P): " << (autoWalk ? "ON" : "OFF")
				   << " | Gap(-/=): " << (int)characterGap
				   << " | Bloom(B): " << (bloomEnabled ? "ON" : "OFF");
			glfwSetWindowTitle(window, stream.str().c_str());
		}

		glfwSwapBuffers(window);
		glfwPollEvents();
	} while (!glfwWindowShouldClose(window));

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
	if (key == GLFW_KEY_MINUS)         userGapOffset -= 30.0f;
	if (key == GLFW_KEY_EQUAL)         userGapOffset += 30.0f;
	if (key == GLFW_KEY_B)             bloomEnabled = !bloomEnabled;
	if (key == GLFW_KEY_F)             flipGltfFacing = !flipGltfFacing;
	if (key == GLFW_KEY_SPACE)         playAnimation = !playAnimation;
	if (key == GLFW_KEY_RIGHT_BRACKET) playbackSpeed = std::min(playbackSpeed + 0.25f, 4.0f);
	if (key == GLFW_KEY_LEFT_BRACKET)  playbackSpeed = std::max(playbackSpeed - 0.25f, 0.25f);
	if (key >= GLFW_KEY_1 && key <= GLFW_KEY_5) teleportTarget = key - GLFW_KEY_1;
	if (key == GLFW_KEY_ESCAPE)        glfwSetWindowShouldClose(window, GL_TRUE);
}