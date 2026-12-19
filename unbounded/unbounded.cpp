#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/constants.hpp>

// stb_image loads the optional textures. Every texture has a procedural fallback,
// so the program also runs when a texture file is missing.
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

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

static GLFWwindow *window;
static int windowWidth = 1024;
static int windowHeight = 768;

static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);
static void framebuffer_size_callback(GLFWwindow *window, int width, int height);

// ---------------------------------------------------------------------------
// Where the shader and texture files are searched for (first match wins).
// Shaders: realm.vert realm.frag sky.vert sky.frag.
// Textures (all optional): sand.jpg grass.jpg candy.jpg snow.jpg lava.jpg rock.jpg cactus.jpg
// ---------------------------------------------------------------------------
static const std::vector<std::string> SHADER_DIRS  = { "../lab4/shaders/", "shaders/", "../shaders/", "../../shaders/", "./" };
static const std::vector<std::string> TEXTURE_DIRS = { "../lab4/textures/", "textures/", "../textures/", "../../textures/", "./" };

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
static glm::vec3 eye_center(0.0f, 140.0f, 300.0f);
static glm::vec3 lookat(0.0f, 90.0f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 10.0f;
static float zFar = 3000.0f;

static bool playAnimation = true;
static float playbackSpeed = 2.0f;
static bool triggerStretch = false;   // key E: make the dog stretch right now
static int teleportTarget = -1;       // keys 1-5: jump to a realm

// Sun direction (pointing TOWARDS the sun). Keys Z / X rotate it.
static float sunAzimuth = 2.55f;
static const float SUN_ELEVATION = 0.60f;

// Ground speed (units/s) per rad/s of walk-cycle phase, so Finn's feet don't slide.
static const float STRIDE_FACTOR = 22.3f;

// How far the dog's body stretches (1.8 = body becomes 2.8x longer at full stretch)
static const float STRETCH_FACTOR = 1.8f;

// Sideways distance between Finn and the dog
static const float DOG_DISTANCE = 75.0f;

static const float PI = glm::pi<float>();

static float hash2(int x, int z) {
	unsigned int n = (unsigned int)x * 73856093u ^ (unsigned int)z * 19349663u;
	n = (n << 13) ^ n;
	n = n * (n * n * 15731u + 789221u) + 1376312589u;
	return (n & 0x7fffffffu) / float(0x7fffffff);
}

static glm::mat4 rotX(float a) { return glm::rotate(glm::mat4(1.0f), a, glm::vec3(1, 0, 0)); }
static glm::mat4 rotY(float a) { return glm::rotate(glm::mat4(1.0f), a, glm::vec3(0, 1, 0)); }

// ===========================================================================
// THE REALMS OF OOO
//
// Five realms are laid out like a compass around the starting point:
//
//                 Candy Kingdom (ahead)
//                        |
//   Ice Kingdom ----- Desert (start) ----- Fire Kingdom
//                        |
//                  Grasslands (behind)
//
// Each realm has its own colours, light, fog, ground texture and scenery.
// While you walk from one realm to the next everything blends smoothly.
// ===========================================================================
enum RealmId { REALM_DESERT = 0, REALM_GRASS, REALM_CANDY, REALM_ICE, REALM_FIRE, NUM_REALMS };

struct Realm {
	const char *name;
	glm::vec2 center;         // x, z in the world
	glm::vec3 skyHorizon;     // linear colours
	glm::vec3 skyZenith;
	glm::vec3 sunColor;
	glm::vec3 groundAlbedo;   // average colour of the ground (tints the light that bounces up from it)
	float fogDensity;
};

static const float REALM_SPACING = 3200.0f;
static const float REALM_BLEND = 350.0f;   // must match REALM_BLEND in realm.frag

static const Realm REALMS[NUM_REALMS] = {
	{ "Desert",        glm::vec2(0.0f, 0.0f),
	  glm::vec3(0.60f, 0.74f, 0.90f), glm::vec3(0.12f, 0.30f, 0.66f), glm::vec3(1.00f, 0.90f, 0.74f) * 3.0f, glm::vec3(0.58f, 0.38f, 0.14f), 0.00085f },
	{ "Grasslands",    glm::vec2(0.0f, REALM_SPACING),
	  glm::vec3(0.62f, 0.80f, 0.95f), glm::vec3(0.15f, 0.38f, 0.80f), glm::vec3(1.00f, 0.95f, 0.82f) * 3.0f, glm::vec3(0.12f, 0.30f, 0.06f), 0.00070f },
	{ "Candy Kingdom", glm::vec2(0.0f, -REALM_SPACING),
	  glm::vec3(0.95f, 0.70f, 0.85f), glm::vec3(0.45f, 0.45f, 0.90f), glm::vec3(1.00f, 0.86f, 0.86f) * 3.0f, glm::vec3(0.80f, 0.35f, 0.55f), 0.00090f },
	{ "Ice Kingdom",   glm::vec2(-REALM_SPACING, 0.0f),
	  glm::vec3(0.80f, 0.90f, 1.00f), glm::vec3(0.35f, 0.55f, 0.85f), glm::vec3(0.85f, 0.92f, 1.00f) * 2.8f, glm::vec3(0.75f, 0.82f, 0.92f), 0.00110f },
	{ "Fire Kingdom",  glm::vec2(REALM_SPACING, 0.0f),
	  glm::vec3(0.95f, 0.45f, 0.15f), glm::vec3(0.25f, 0.05f, 0.05f), glm::vec3(1.00f, 0.55f, 0.30f) * 2.6f, glm::vec3(0.12f, 0.06f, 0.05f), 0.00120f },
};

// Same formula as in realm.frag: the closest realms dominate, with a soft transition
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

// Lighting values blended from the realms around the player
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
		// One-bounce light off the ground: ground colour x (sun + sky light that reaches it)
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
// Loading shader / texture files
// ---------------------------------------------------------------------------
static bool readFirstFound(const std::vector<std::string> &dirs, const std::string &name, std::string &pathOut, std::string &textOut) {
	for (const std::string &dir : dirs) {
		std::ifstream f((dir + name).c_str(), std::ios::in | std::ios::binary);
		if (f.is_open()) {
			std::stringstream ss;
			ss << f.rdbuf();
			textOut = ss.str();
			pathOut = dir + name;
			return true;
		}
	}
	return false;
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
// Mesh building. Every vertex carries: position, normal, colour, uv,
// 4 joint indices and 4 skin weights (19 floats), exactly what skinning needs.
// ---------------------------------------------------------------------------
struct Mesh {
	GLuint vao = 0, vbo = 0;
	int vertexCount = 0;
};

// A vertex is skinned to joint jA with weight (1 - wB) and joint jB with weight wB
struct Skin2 { int jA; int jB; float wB; };
typedef std::function<Skin2(const glm::vec3 &)> SkinFn;

// Whole part follows one joint
static SkinFn rigid(int joint) {
	return [joint](const glm::vec3 &) { return Skin2{ joint, joint, 0.0f }; };
}

// Weight blends from jLow to jHigh as y goes from y0 to y1 (bending limbs, waist)
static SkinFn blendY(int jLow, int jHigh, float y0, float y1) {
	return [=](const glm::vec3 &p) {
		float t = glm::clamp((p.y - y0) / (y1 - y0), 0.0f, 1.0f);
		t = t * t * (3.0f - 2.0f * t);
		return Skin2{ jLow, jHigh, t };
	};
}

// Outline of a surface of revolution: (t = distance along the axis, r = radius) plus the
// outward normal of the outline at that point. One list describes a cylinder, a tapered limb,
// a capsule, an ellipsoid, a dome...
struct ProfilePt { float t, r, nt, nr; };
typedef std::vector<ProfilePt> Profile;

// A tube of length L (radius r0 at the start, r1 at the end) closed by two end caps.
// capScale = how deep the cap is compared to its radius: 1 = hemisphere, 0.5 = flattened dome,
// 0 = flat disc with a hard edge. L = 0 with both caps > 0 gives an ellipsoid.
static Profile makeProfile(float L, float r0, float r1, float cap0, float cap1, int bodyRings, int capRings) {
	Profile P;
	const float HP = glm::half_pi<float>();
	float sideNt = 0.0f, sideNr = 1.0f;
	if (L > 1e-4f) {
		glm::vec2 n = glm::normalize(glm::vec2(r0 - r1, L));
		sideNt = n.x; sideNr = n.y;
	}

	// start cap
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

	// straight (possibly tapered) part; the rings are what lets a skinned limb bend smoothly
	if (L > 1e-4f) {
		int n = std::max(1, bodyRings);
		for (int i = 0; i <= n; ++i) {
			float f = (float)i / (float)n;
			P.push_back({ L * f, glm::mix(r0, r1, f), sideNt, sideNr });
		}
	} else {
		P.push_back({ 0.0f, r0, 0.0f, 1.0f });
	}

	// end cap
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

	// Surface of revolution around the axis through 'base'. 'squash' stretches the circular
	// cross-section into an ellipse (x = first side axis, y = second), 'ribs' adds vertical
	// ridges (cactus). The vertices are skinned with fn(restPosition), like any other part.
	void addLathe(const glm::vec3 &base, const glm::vec3 &axisIn, const Profile &prof, const glm::vec2 &squash,
				  const glm::vec3 &color, const SkinFn &fn, int segs = 24, int ribs = 0, float ribDepth = 0.0f) {
		const glm::vec3 a = glm::normalize(axisIn);
		const glm::vec3 hint = fabsf(a.x) > 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
		const glm::vec3 u = glm::normalize(hint - a * glm::dot(hint, a));
		const glm::vec3 v = glm::cross(a, u);                      // u x v = a  -> counter-clockwise triangles face outwards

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

				// Outline normal, tilted by the ribs, then pushed through the inverse transpose of the squash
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

	// Flat grid in the XZ plane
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
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)(0 * sizeof(float)));  // position
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));  // normal
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float)));  // colour
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, stride, (void*)(9 * sizeof(float)));  // uv
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, (void*)(11 * sizeof(float))); // joint indices
		glEnableVertexAttribArray(4);
		glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, (void*)(15 * sizeof(float))); // joint weights
		glEnableVertexAttribArray(5);
		glBindVertexArray(0);
		return m;
	}
};

// Tube along +Y spanning yBottom..yTop INCLUDING its rounded ends. ringSpacing = distance between
// vertex rings (small for skinned limbs so they bend smoothly, huge for rigid parts).
static void tubeY(MeshBuilder &b, float x, float z, float yBottom, float yTop, float rBottom, float rTop,
				  float capBottom, float capTop, const glm::vec2 &squash, const glm::vec3 &color,
				  const SkinFn &fn, int segs = 24, float ringSpacing = 1e9f, int ribs = 0, float ribDepth = 0.0f) {
	float L = std::max(0.0f, (yTop - yBottom) - capBottom * rBottom - capTop * rTop);
	int rings = std::max(1, (int)ceilf(L / ringSpacing));
	Profile pr = makeProfile(L, rBottom, rTop, capBottom, capTop, rings, 5);
	b.addLathe(glm::vec3(x, yBottom + capBottom * rBottom, z), glm::vec3(0, 1, 0), pr, squash, color, fn, segs, ribs, ribDepth);
}

// Same idea for a tube along an arbitrary direction: from 'from' to 'to' (end caps included)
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

// Ellipsoid centred at 'c' with radius r along the side axes (scaled by squash) and r * depth along 'axis'
static void ellipsoid(MeshBuilder &b, const glm::vec3 &c, const glm::vec3 &axis, float r, float depth,
					  const glm::vec2 &squash, const glm::vec3 &color, const SkinFn &fn, int segs = 24) {
	Profile pr = makeProfile(0.0f, r, r, depth, depth, 1, 7);
	b.addLathe(c, axis, pr, squash, color, fn, segs);
}

// ---------------------------------------------------------------------------
// Renderer: the world shader (characters, ground, scenery) plus a small sky shader.
// The GLSL lives in the shader files, not in this program.
// ---------------------------------------------------------------------------
enum Material { MAT_VERTEX = 0, MAT_GROUND = 1, MAT_ROCK = 2, MAT_CACTUS = 3, MAT_EMISSIVE = 4 };

static const int NUM_TEXTURES = 7;   // sand, grass, candy, snow, lava, rock, cactus

struct Renderer {
	GLuint programID = 0, skyProgramID = 0, skyVAO = 0;
	GLint vpID = -1, modelID = -1, jointsID = -1, skinnedID = -1, materialID = -1, tintID = -1;
	GLint shadowPassID = -1, timeID = -1, camID = -1, sunDirID = -1, sunColorID = -1;
	GLint horizonID = -1, zenithID = -1, bounceID = -1, fogID = -1, realmCenterID = -1;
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
		const char *texNames[NUM_TEXTURES] = { "texGround0", "texGround1", "texGround2", "texGround3", "texGround4", "texRock", "texCactus" };
		for (int i = 0; i < NUM_TEXTURES; ++i) texIDs[i] = glGetUniformLocation(programID, texNames[i]);

		skyInvVPID = glGetUniformLocation(skyProgramID, "invViewProj");
		skyCamID = glGetUniformLocation(skyProgramID, "cameraPos");
		skySunDirID = glGetUniformLocation(skyProgramID, "sunDir");
		skySunColorID = glGetUniformLocation(skyProgramID, "sunColor");
		skyHorizonID = glGetUniformLocation(skyProgramID, "skyHorizon");
		skyZenithID = glGetUniformLocation(skyProgramID, "skyZenith");

		for (int i = 0; i < NUM_REALMS; ++i) centers[i] = REALMS[i].center;

		glGenVertexArrays(1, &skyVAO);   // the sky triangle has no vertex data, but core profile needs a VAO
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

	// Per-frame data: camera, light of the current realm, textures
	void beginFrame(const glm::vec3 &cameraPos, const glm::vec3 &sunDirection, const Palette &pal, float time,
					const GLuint textures[NUM_TEXTURES]) {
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
		glUniform1i(shadowPassID, 0);

		for (int i = 0; i < NUM_TEXTURES; ++i) {
			glActiveTexture(GL_TEXTURE0 + i);
			glBindTexture(GL_TEXTURE_2D, textures[i]);
			glUniform1i(texIDs[i], i);
		}
	}

	void setShadowPass(bool on) {
		glUseProgram(programID);
		glUniform1i(shadowPassID, on ? 1 : 0);
	}

	void draw(const Mesh &mesh, const glm::mat4 &vp, const glm::mat4 &model, const glm::vec3 &tint,
			  int material, const std::vector<glm::mat4> *joints) {
		glUseProgram(programID);
		glUniformMatrix4fv(vpID, 1, GL_FALSE, &vp[0][0]);
		glUniformMatrix4fv(modelID, 1, GL_FALSE, &model[0][0]);
		glUniform3fv(tintID, 1, &tint[0]);
		glUniform1i(materialID, material);

		if (joints) {
			glUniform1i(skinnedID, 1);
			glUniformMatrix4fv(jointsID, (GLsizei)joints->size(), GL_FALSE, &(*joints)[0][0][0]);
		} else {
			glUniform1i(skinnedID, 0);
		}

		glBindVertexArray(mesh.vao);
		glDrawArrays(GL_TRIANGLES, 0, mesh.vertexCount);
		glBindVertexArray(0);
	}

	void cleanup() {
		glDeleteProgram(programID);
		glDeleteProgram(skyProgramID);
	}
};

// ---------------------------------------------------------------------------
// Textures. Each one is loaded from a file when it exists; otherwise a tileable
// procedural stand-in is generated, so the scene always looks reasonable.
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

// Tileable value noise: the lattice wraps every 'period' cells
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
		norm += amp;
		amp *= 0.5f;
		per *= 2;
	}
	return sum / norm;
}

static Image genSand() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 sand(0.86f, 0.72f, 0.46f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float grain = hash2(x, y);
		float ripple = 0.5f + 0.5f * sinf(2.0f * PI * (4.0f * u + 2.0f * v + 0.6f * tileFbm(u, v, 4, 2)));
		float shade = 0.80f + 0.20f * tileFbm(u, v, 8, 4) + 0.07f * grain + 0.05f * ripple;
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
		float t = glm::clamp(0.30f + 0.60f * n + 0.20f * blades, 0.0f, 1.0f);
		img.set(x, y, glm::mix(dark, light, t) * (0.92f + 0.08f * hash2(x, y)));
	}
	return img;
}

// Pink frosting with lighter swirls
static Image genCandy() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 pink(0.95f, 0.52f, 0.74f), cream(1.0f, 0.84f, 0.91f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float swirl = 0.5f + 0.5f * sinf(2.0f * PI * (3.0f * u + 2.0f * v + 1.2f * tileFbm(u, v, 3, 3)));
		float t = glm::smoothstep(0.35f, 0.75f, swirl);
		img.set(x, y, glm::mix(pink, cream, t) * (0.95f + 0.05f * hash2(x, y)));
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
		if (hash2(x * 3 + 1, y * 5 + 2) > 0.992f) c = glm::vec3(1.0f);   // sparkles
		img.set(x, y, c);
	}
	return img;
}

// Dark volcanic rock with glowing cracks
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
		glm::vec3 c = glm::mix(dark, light, base) * (1.0f - 0.55f * crack) * (0.93f + 0.07f * hash2(x, y));
		img.set(x, y, c);
	}
	return img;
}

// Vertical ribs (10 around the trunk, like the cactus mesh) with pale spine clusters on the crests
static Image genCactus() {
	Image img; const int S = 256; img.resize(S, S);
	const glm::vec3 green(0.20f, 0.44f, 0.20f), greenLight(0.34f, 0.58f, 0.28f), spine(0.88f, 0.84f, 0.62f);
	for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x) {
		float u = (float)x / S, v = (float)y / S;
		float rib = 0.5f + 0.5f * cosf(2.0f * PI * 10.0f * u);
		glm::vec3 c = glm::mix(green, greenLight, rib * rib) * (0.88f + 0.18f * tileFbm(u, v, 8, 3));
		float crestDist = fabsf(fmodf(u * 10.0f + 0.5f, 1.0f) - 0.5f) / 10.0f * S;      // pixels from the crest line
		float row = fabsf(fmodf(v * 16.0f, 1.0f) - 0.5f) / 16.0f * S;                     // pixels from the row centre
		float dotMask = glm::clamp(1.0f - (crestDist * crestDist + row * row) / 5.0f, 0.0f, 1.0f);
		c = glm::mix(c, spine, dotMask);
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
	glTexParameterf(GL_TEXTURE_2D, 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */, 8.0f);   // sharper at grazing angles
	glGetError();                                                                       // (ignore if unsupported)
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
	std::cout << "No " << file << " found - using a procedural stand-in" << std::endl;
	return uploadTexture(fallback(), true);
}

struct Joint {
	const char *name;
	int parent;
	glm::vec3 rest; // position in the bind pose (standing at the origin, feet on y = 0, facing -Z)
};

// ===========================================================================
// FINN: skeleton + skinned mesh + procedural walk cycle
// ===========================================================================
enum FinnJoint {
	HIPS = 0, SPINE, HEAD,
	L_UP_ARM, L_LO_ARM, R_UP_ARM, R_LO_ARM,
	L_UP_LEG, L_LO_LEG, R_UP_LEG, R_LO_LEG,
	NUM_JOINTS
};

struct FinnCharacter {
	Mesh mesh;

	const Joint joints[NUM_JOINTS] = {
		{ "Hips",       -1,        glm::vec3(  0.0f,  98.0f, 0.0f) },
		{ "Spine",      HIPS,      glm::vec3(  0.0f, 108.0f, 0.0f) },
		{ "Head",       SPINE,     glm::vec3(  0.0f, 150.0f, 0.0f) },
		{ "L_UpperArm", SPINE,     glm::vec3(-26.0f, 146.0f, 0.0f) },
		{ "L_LowerArm", L_UP_ARM,  glm::vec3(-26.0f, 114.0f, 0.0f) },
		{ "R_UpperArm", SPINE,     glm::vec3( 26.0f, 146.0f, 0.0f) },
		{ "R_LowerArm", R_UP_ARM,  glm::vec3( 26.0f, 114.0f, 0.0f) },
		{ "L_UpperLeg", HIPS,      glm::vec3(-10.0f,  98.0f, 0.0f) },
		{ "L_LowerLeg", L_UP_LEG,  glm::vec3(-10.0f,  53.0f, 0.0f) },
		{ "R_UpperLeg", HIPS,      glm::vec3( 10.0f,  98.0f, 0.0f) },
		{ "R_LowerLeg", R_UP_LEG,  glm::vec3( 10.0f,  53.0f, 0.0f) },
	};

	// Final matrices sent to the vertex shader: globalTransform * inverseBindMatrix
	std::vector<glm::mat4> jointMatrices = std::vector<glm::mat4>(NUM_JOINTS, glm::mat4(1.0f));

	void initialize() {
		const glm::vec3 shirt(0.20f, 0.45f, 0.75f);
		const glm::vec3 shorts(0.05f, 0.09f, 0.35f);  // dark blue
		const glm::vec3 skin(0.95f, 0.78f, 0.64f);
		const glm::vec3 shoes(0.04f, 0.04f, 0.04f);   // black
		const glm::vec3 white(0.96f, 0.96f, 0.96f);   // hat + bag
		const glm::vec3 black(0.04f, 0.04f, 0.05f);
		const glm::vec3 hair(0.95f, 0.80f, 0.25f);
		const glm::vec3 belt(0.10f, 0.08f, 0.06f);

		MeshBuilder b;
		const SkinFn waist = blendY(HIPS, SPINE, 100.0f, 116.0f);

		// Torso: a tapered elliptical cylinder, bends smoothly between Hips and Spine around the waist
		tubeY(b, 0, 0, 98.0f, 148.0f, 17.5f, 19.5f, 0.0f, 0.55f, glm::vec2(1.0f, 0.60f), shirt, waist, 28, 3.0f);
		tubeY(b, 0, 0, 96.0f, 104.0f, 18.6f, 18.6f, 0.0f, 0.0f, glm::vec2(1.0f, 0.62f), belt, rigid(HIPS), 28);

		// Shorts: pelvis + one rounded leg per side
		tubeY(b, 0, 0, 80.0f, 99.0f, 18.0f, 18.0f, 0.5f, 0.0f, glm::vec2(1.0f, 0.66f), shorts, rigid(HIPS), 28);

		// White bag on his back
		ellipsoid(b, glm::vec3(0, 128, 16), glm::vec3(0, 1, 0), 11.5f, 1.3f, glm::vec2(1.1f, 0.6f), white, rigid(SPINE), 28);

		// Head (faces -Z): rounded head, eyes, mouth, hair at the back
		const glm::vec3 headC(0, 163, 0);
		ellipsoid(b, headC, glm::vec3(0, 1, 0), 14.0f, 1.0f, glm::vec2(1.05f, 0.95f), skin, rigid(HEAD), 32);
		auto headFrontZ = [&](float x, float y) {      // z of the head surface at (x, y), facing -Z
			float nx = x / 14.7f, ny = (y - headC.y) / 14.0f;
			return -13.3f * sqrtf(std::max(0.0f, 1.0f - nx * nx - ny * ny));
		};
		for (int side = -1; side <= 1; side += 2) {
			float ex = 5.6f * side;
			ellipsoid(b, glm::vec3(ex, 161.0f, headFrontZ(ex, 161.0f) + 0.5f), glm::vec3(0, 0, 1), 2.1f, 0.8f,
					  glm::vec2(1.0f, 1.6f), black, rigid(HEAD), 16);
		}
		ellipsoid(b, glm::vec3(0, 153.5f, headFrontZ(0.0f, 153.5f) + 0.6f), glm::vec3(0, 0, 1), 3.6f, 0.5f,
				  glm::vec2(1.25f, 0.42f), black, rigid(HEAD), 16);
		ellipsoid(b, glm::vec3(0, 157.0f, 8.0f), glm::vec3(0, 1, 0), 12.5f, 0.7f, glm::vec2(1.1f, 0.76f), hair, rigid(HEAD), 28);

		// White hat with bear ears
		ellipsoid(b, glm::vec3(0, 172.0f, 0.3f), glm::vec3(0, 1, 0), 16.2f, 0.83f, glm::vec2(1.0f, 0.96f), white, rigid(HEAD), 32);
		for (int side = -1; side <= 1; side += 2) {
			ellipsoid(b, glm::vec3(10.8f * side, 183.3f, -1.5f), glm::vec3(0, 0, 1), 5.0f, 0.55f, glm::vec2(1.0f, 1.0f), white, rigid(HEAD), 20);
		}

		// Arms: short sleeves + thin bare arm skinned across the elbow so it bends smoothly, round hands
		for (int side = -1; side <= 1; side += 2) {
			float x = 26.0f * side;
			int upA = side < 0 ? L_UP_ARM : R_UP_ARM;
			int loA = side < 0 ? L_LO_ARM : R_LO_ARM;
			tubeY(b, x, 0, 123.0f, 150.0f, 6.6f, 6.2f, 0.0f, 0.7f, glm::vec2(1.0f), shirt, rigid(upA), 20);
			tubeY(b, x, 0, 76.0f, 130.0f, 3.5f, 3.7f, 0.9f, 0.6f, glm::vec2(1.0f), skin, blendY(loA, upA, 106.0f, 122.0f), 16, 2.4f);
			ellipsoid(b, glm::vec3(x, 79.5f, 0), glm::vec3(0, 1, 0), 5.0f, 1.0f, glm::vec2(1.0f), skin, rigid(loA), 16);
		}

		// Legs: dark blue shorts, thin bare legs skinned across the knee, rounded black shoes
		for (int side = -1; side <= 1; side += 2) {
			float x = 10.0f * side;
			int upL = side < 0 ? L_UP_LEG : R_UP_LEG;
			int loL = side < 0 ? L_LO_LEG : R_LO_LEG;
			tubeY(b, x, 0, 62.0f, 99.0f, 9.4f, 8.8f, 0.0f, 0.6f, glm::vec2(1.0f, 1.05f), shorts, rigid(upL), 24);
			tubeY(b, x, 0, 6.0f, 72.0f, 4.8f, 4.9f, 0.8f, 0.5f, glm::vec2(1.0f), skin, blendY(loL, upL, 46.0f, 60.0f), 18, 2.6f);
			Profile foot = makeProfile(14.0f, 5.8f, 5.8f, 1.0f, 1.0f, 1, 6);
			b.addLathe(glm::vec3(x, 4.8f, -13.0f), glm::vec3(0, 0, 1), foot, glm::vec2(1.1f, 0.83f), shoes, rigid(loL), 24);
		}

		mesh = b.upload();
		pose(0.0f, 0.0f);
	}

	// phase = position in the walk cycle (radians), blend = 0 (standing) .. 1 (full walk)
	void pose(float phase, float blend) {
		const float A = blend;
		const float s = sinf(phase);

		glm::mat4 R[NUM_JOINTS];
		for (int i = 0; i < NUM_JOINTS; ++i) R[i] = glm::mat4(1.0f);

		// Body: lowest at heel strike, highest when the legs pass each other
		glm::vec3 hipsOffset(0.0f, 3.6f * (cosf(2.0f * phase) - 1.0f) * A, 0.0f);

		// Counter-rotation of hips, shoulders and head, plus a slight forward lean
		R[HIPS]  = rotY(-0.10f * s * A);
		R[SPINE] = rotY( 0.18f * s * A) * rotX(-0.06f * A);
		R[HEAD]  = rotY(-0.08f * s * A) * rotX( 0.06f * A);

		// Legs: thigh swings (positive = forward), knee bends while the leg swings forward
		auto leg = [&](float p, int upper, int lower) {
			R[upper] = rotX(0.40f * sinf(p) * A);
			float f = glm::max(0.0f, cosf(p));
			R[lower] = rotX(-(0.08f + 0.85f * f * f) * A);
		};
		leg(phase, L_UP_LEG, L_LO_LEG);
		leg(phase + PI, R_UP_LEG, R_LO_LEG);

		// Arms swing opposite to the leg on the same side; elbow bends when the arm is forward
		auto arm = [&](float p, int upper, int lower) {
			R[upper] = rotX(-0.45f * sinf(p) * A);
			R[lower] = rotX((0.15f + 0.50f * glm::max(0.0f, -sinf(p))) * A);
		};
		arm(phase, L_UP_ARM, L_LO_ARM);
		arm(phase + PI, R_UP_ARM, R_LO_ARM);

		// Forward kinematics: global = parentGlobal * T(offset from parent) * R
		glm::mat4 global[NUM_JOINTS];
		for (int j = 0; j < NUM_JOINTS; ++j) {
			glm::vec3 offset = joints[j].parent < 0
				? joints[j].rest + hipsOffset
				: joints[j].rest - joints[joints[j].parent].rest;
			glm::mat4 local = glm::translate(glm::mat4(1.0f), offset) * R[j];
			global[j] = joints[j].parent < 0 ? local : global[joints[j].parent] * local;

			// The bind pose has no rotation, so the inverse bind matrix is just a translation
			jointMatrices[j] = global[j] * glm::translate(glm::mat4(1.0f), -joints[j].rest);
		}
	}
};

// ===========================================================================
// THE DOG: yellow quadruped. Its body is a long rounded tube skinned across three
// spine joints, so moving the joints apart stretches the whole body.
// ===========================================================================
enum DogJoint {
	D_PELVIS = 0, D_MID, D_CHEST, D_HEAD, D_TAIL,
	D_BL_UP, D_BL_LO, D_BR_UP, D_BR_LO,
	D_FL_UP, D_FL_LO, D_FR_UP, D_FR_LO,
	D_NUM
};

struct DogCharacter {
	Mesh mesh;

	const Joint joints[D_NUM] = {
		{ "Pelvis",  -1,        glm::vec3(  0.0f, 50.0f,  24.0f) },
		{ "Mid",     D_PELVIS,  glm::vec3(  0.0f, 50.0f,   0.0f) },
		{ "Chest",   D_MID,     glm::vec3(  0.0f, 50.0f, -24.0f) },
		{ "Head",    D_CHEST,   glm::vec3(  0.0f, 58.0f, -36.0f) },
		{ "Tail",    D_PELVIS,  glm::vec3(  0.0f, 54.0f,  32.0f) },
		{ "BL_Up",   D_PELVIS,  glm::vec3( -9.0f, 46.0f,  24.0f) },
		{ "BL_Low",  D_BL_UP,   glm::vec3( -9.0f, 26.0f,  24.0f) },
		{ "BR_Up",   D_PELVIS,  glm::vec3(  9.0f, 46.0f,  24.0f) },
		{ "BR_Low",  D_BR_UP,   glm::vec3(  9.0f, 26.0f,  24.0f) },
		{ "FL_Up",   D_CHEST,   glm::vec3( -9.0f, 46.0f, -24.0f) },
		{ "FL_Low",  D_FL_UP,   glm::vec3( -9.0f, 26.0f, -24.0f) },
		{ "FR_Up",   D_CHEST,   glm::vec3(  9.0f, 46.0f, -24.0f) },
		{ "FR_Low",  D_FR_UP,   glm::vec3(  9.0f, 26.0f, -24.0f) },
	};

	std::vector<glm::mat4> jointMatrices = std::vector<glm::mat4>(D_NUM, glm::mat4(1.0f));

	void initialize() {
		const glm::vec3 yellow(0.98f, 0.80f, 0.12f);
		const glm::vec3 darkYellow(0.88f, 0.64f, 0.06f);
		const glm::vec3 black(0.04f, 0.04f, 0.05f);

		MeshBuilder b;

		// Body: weights run along Z between Pelvis (back), Mid and Chest (front)
		SkinFn bodyFn = [](const glm::vec3 &p) {
			if (p.z >= 0.0f) {
				float t = glm::clamp(p.z / 24.0f, 0.0f, 1.0f);
				return Skin2{ D_MID, D_PELVIS, t };
			}
			float t = glm::clamp((p.z + 24.0f) / 24.0f, 0.0f, 1.0f);
			return Skin2{ D_CHEST, D_MID, t };
		};
		{
			// capsule along Z from the rump (+Z) to the chest (-Z); plenty of rings so the stretch stays smooth
			Profile body = makeProfile(44.0f, 11.0f, 11.0f, 1.0f, 1.0f, 26, 7);
			b.addLathe(glm::vec3(0, 50, -22), glm::vec3(0, 0, 1), body, glm::vec2(1.0f, 1.04f), yellow, bodyFn, 32);
		}

		// Head, snout, nose, eyes, floppy ears
		ellipsoid(b, glm::vec3(0, 62, -44), glm::vec3(0, 0, 1), 9.5f, 1.1f, glm::vec2(1.0f, 0.95f), yellow, rigid(D_HEAD), 28);
		ellipsoid(b, glm::vec3(0, 58.5f, -58), glm::vec3(0, 0, 1), 5.4f, 1.3f, glm::vec2(1.0f, 0.82f), yellow, rigid(D_HEAD), 20);
		ellipsoid(b, glm::vec3(0, 60.5f, -64.2f), glm::vec3(0, 0, 1), 2.8f, 0.8f, glm::vec2(1.1f, 0.8f), black, rigid(D_HEAD), 16);
		for (int side = -1; side <= 1; side += 2) {
			ellipsoid(b, glm::vec3(5.0f * side, 66.5f, -51.4f), glm::vec3(0, 0, 1), 2.2f, 0.8f, glm::vec2(1.0f, 1.4f), black, rigid(D_HEAD), 14);
			ellipsoid(b, glm::vec3(10.2f * side, 61.0f, -42.0f), glm::vec3(0, 1, 0), 3.4f, 1.8f, glm::vec2(0.55f, 1.7f), darkYellow, rigid(D_HEAD), 16);
		}

		// Tail (wags): two curved capsules
		tubeBetween(b, glm::vec3(0, 56, 31), glm::vec3(0, 60, 43), 2.8f, 2.4f, 1.0f, 1.0f, glm::vec2(1.0f), yellow, rigid(D_TAIL), 14);
		tubeBetween(b, glm::vec3(0, 60, 43), glm::vec3(0, 73, 47), 2.4f, 2.2f, 1.0f, 1.0f, glm::vec2(1.0f), darkYellow, rigid(D_TAIL), 14);

		// Legs: round tubes skinned across the knee, plus a rounded paw
		struct LegDef { float x, z; int up, lo; };
		const LegDef legs[4] = {
			{ -9.0f,  24.0f, D_BL_UP, D_BL_LO },
			{  9.0f,  24.0f, D_BR_UP, D_BR_LO },
			{ -9.0f, -24.0f, D_FL_UP, D_FL_LO },
			{  9.0f, -24.0f, D_FR_UP, D_FR_LO },
		};
		for (const LegDef &l : legs) {
			tubeY(b, l.x, l.z, 2.0f, 50.0f, 4.2f, 4.9f, 0.7f, 0.5f, glm::vec2(1.0f), yellow, blendY(l.lo, l.up, 20.0f, 32.0f), 18, 2.6f);
			Profile paw = makeProfile(4.0f, 4.6f, 4.6f, 1.0f, 1.0f, 1, 6);
			b.addLathe(glm::vec3(l.x, 3.4f, l.z - 4.0f), glm::vec3(0, 0, 1), paw, glm::vec2(1.0f, 0.74f), darkYellow, rigid(l.lo), 20);
		}

		mesh = b.upload();
		pose(0.0f, 0.0f, 0.0f, 0.0f);
	}

	// phase = FINN'S walk phase (the dog copies it), blend = Finn's walk blend,
	// clock = real time (tail wag), stretch = 0 (normal) .. 1 (fully stretched)
	void pose(float phase, float blend, float clock, float stretch) {
		const float A = blend;

		// The dog's legs are shorter, so its gait runs at twice Finn's rate to keep the same ground speed
		const float dp = 2.0f * phase;
		const float sd = sinf(dp);

		glm::mat4 R[D_NUM];
		for (int i = 0; i < D_NUM; ++i) R[i] = glm::mat4(1.0f);

		// Stretch: the spine joints move apart; the pelvis moves back so the middle stays in place
		const float extend = 1.0f + STRETCH_FACTOR * stretch;
		const float addedLength = 48.0f * (extend - 1.0f);
		glm::vec3 rootOffset(0.0f, 1.9f * (cosf(2.0f * dp) - 1.0f) * A, addedLength * 0.5f);

		// Body wiggle, head nod, tail wag
		R[D_PELVIS] = rotY(-0.05f * sd * A);
		R[D_CHEST]  = rotY( 0.05f * sd * A);
		R[D_HEAD]   = rotX(0.06f * sinf(2.0f * dp) * A) * rotY(-0.05f * sd * A);
		float wag = 0.45f * sinf(clock * 9.0f) * (0.5f + 0.5f * A);
		R[D_TAIL]   = rotY(wag) * rotX(-0.30f);

		// Trot: diagonal legs move together (front-left with back-right)
		auto leg = [&](float p, int upper, int lower) {
			R[upper] = rotX(0.43f * sinf(p) * A);
			float f = glm::max(0.0f, cosf(p));
			R[lower] = rotX(-(0.10f + 0.90f * f * f) * A);
		};
		leg(dp,      D_FL_UP, D_FL_LO);
		leg(dp,      D_BR_UP, D_BR_LO);
		leg(dp + PI, D_FR_UP, D_FR_LO);
		leg(dp + PI, D_BL_UP, D_BL_LO);

		glm::mat4 global[D_NUM];
		for (int j = 0; j < D_NUM; ++j) {
			glm::vec3 offset;
			if (joints[j].parent < 0) {
				offset = joints[j].rest + rootOffset;
			} else {
				offset = joints[j].rest - joints[joints[j].parent].rest;
				if (j == D_MID || j == D_CHEST) offset.z *= extend;   // the stretch
			}
			glm::mat4 local = glm::translate(glm::mat4(1.0f), offset) * R[j];
			global[j] = joints[j].parent < 0 ? local : global[joints[j].parent] * local;

			glm::mat4 M = global[j];
			if (j == D_MID) {
				// Squash and stretch: the middle of the body gets thinner as it gets longer
				float thin = 1.0f - 0.30f * stretch;
				M = M * glm::scale(glm::mat4(1.0f), glm::vec3(thin, thin, 1.0f));
			}
			jointMatrices[j] = M * glm::translate(glm::mat4(1.0f), -joints[j].rest);
		}
	}
};

// ===========================================================================
// SCENERY. Every prop is built once at a fixed size and placed with a model matrix.
// ===========================================================================
enum PropId {
	P_CACTUS = 0, P_ROCK,                   // Desert
	P_TREE, P_BUSH,                         // Grasslands
	P_LOLLIPOP, P_CANE, P_GUMDROP,          // Candy Kingdom
	P_CRYSTAL, P_PINE,                      // Ice Kingdom
	P_SPIRE, P_LAVA, P_FIRE,                // Fire Kingdom
	NUM_PROPS
};

struct PropInfo {
	int material;
	float scaleMin, scaleMax;   // random size of each instance
	float colRadius;            // collision radius at scale 1 (0 = you can walk through it)
	bool shadow;
};

static const PropInfo PROP_INFO[NUM_PROPS] = {
	{ MAT_CACTUS,   0.70f,  1.30f, 14.0f, true  },   // cactus (mesh is 130 tall)
	{ MAT_ROCK,    30.0f,  80.0f,  0.75f, true  },   // rock (unit mesh: the scale is its size)
	{ MAT_VERTEX,   0.80f,  1.40f, 14.0f, true  },   // tree
	{ MAT_VERTEX,   0.80f,  1.40f, 22.0f, true  },   // bush
	{ MAT_VERTEX,   0.80f,  1.40f,  7.0f, true  },   // lollipop tree
	{ MAT_VERTEX,   0.80f,  1.40f,  8.0f, true  },   // candy cane
	{ MAT_VERTEX,   0.70f,  1.50f, 28.0f, true  },   // gumdrop
	{ MAT_VERTEX,   0.70f,  1.40f, 24.0f, true  },   // ice crystal
	{ MAT_VERTEX,   0.80f,  1.40f, 20.0f, true  },   // frosted pine
	{ MAT_ROCK,     0.80f,  1.50f, 24.0f, true  },   // volcanic spire
	{ MAT_EMISSIVE, 0.80f,  1.50f,  0.0f, false },   // lava pool
	{ MAT_EMISSIVE, 0.80f,  1.40f, 10.0f, false },   // fire pillar
};

static const float CACTUS_HEIGHT = 130.0f;

static Mesh buildCactus() {
	MeshBuilder b;
	const glm::vec3 white(1.0f);          // the texture provides the colour
	const SkinFn fn = rigid(0);
	const int ribs = 10; const float depth = 0.07f;
	tubeY(b, 0, 0, -3.0f, CACTUS_HEIGHT, 11.0f, 10.0f, 0.0f, 0.9f, glm::vec2(1.0f), white, fn, 40, 14.0f, ribs, depth);
	// arms: horizontal piece ends in a round elbow, the vertical piece continues from it
	tubeBetween(b, glm::vec3(-6, 72, 0), glm::vec3(-42.5f, 72, 0), 6.5f, 6.5f, 0.0f, 1.0f, glm::vec2(1.0f), white, fn, 40, 14.0f, ribs, depth);
	tubeBetween(b, glm::vec3(-36, 72, 0), glm::vec3(-36, 112.5f, 0), 6.5f, 6.0f, 1.0f, 1.0f, glm::vec2(1.0f), white, fn, 40, 14.0f, ribs, depth);
	tubeBetween(b, glm::vec3(6, 54, 0), glm::vec3(42.5f, 54, 0), 6.5f, 6.5f, 0.0f, 1.0f, glm::vec2(1.0f), white, fn, 40, 14.0f, ribs, depth);
	tubeBetween(b, glm::vec3(36, 54, 0), glm::vec3(36, 86.5f, 0), 6.5f, 6.0f, 1.0f, 1.0f, glm::vec2(1.0f), white, fn, 40, 14.0f, ribs, depth);
	return b.upload();
}

// Unit-size rock cluster: one big lumpy stone and two small ones next to it
static Mesh buildRock() {
	MeshBuilder b;
	const glm::vec3 white(1.0f);
	const SkinFn fn = rigid(0);
	{
		Profile p = makeProfile(0.30f, 0.5f, 0.5f, 1.0f, 1.0f, 3, 8);
		b.addLathe(glm::vec3(0, 0.30f, 0) - glm::vec3(0.15f, 0.04f, 0.0f), glm::vec3(1.0f, 0.1f, 0.15f), p, glm::vec2(0.74f, 1.0f), white, fn, 36, 3, 0.07f);
	}
	{
		Profile p = makeProfile(0.10f, 0.25f, 0.25f, 1.0f, 1.0f, 2, 7);
		b.addLathe(glm::vec3(0.68f, 0.12f, 0.28f), glm::vec3(0.7f, 0.2f, 0.7f), p, glm::vec2(0.8f, 1.0f), white, fn, 28, 4, 0.08f);
	}
	{
		Profile p = makeProfile(0.0f, 0.20f, 0.20f, 1.0f, 1.0f, 1, 7);
		b.addLathe(glm::vec3(-0.58f, 0.10f, -0.36f), glm::vec3(0.3f, 1.0f, 0.2f), p, glm::vec2(1.0f, 0.8f), white, fn, 24, 5, 0.08f);
	}
	return b.upload();
}

// Grasslands: a round, leafy tree and a low bush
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

// Candy Kingdom: lollipop tree, candy cane, gumdrop (the gumdrop and lollipop get a random candy colour)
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
	const float R = 5.5f;
	for (int i = 0; i < 10; ++i) {
		tubeY(b, 0, 0, i * 11.0f, (i + 1) * 11.0f, R, R, 0.0f, 0.0f, glm::vec2(1.0f), (i % 2) ? white : red, fn, 16);
	}
	glm::vec3 prev(0.0f, 110.0f, 0.0f);          // the hook
	for (int i = 1; i <= 6; ++i) {
		float th = PI - PI * (float)i / 6.0f;
		glm::vec3 pt(14.0f + 14.0f * cosf(th), 110.0f + 14.0f * sinf(th), 0.0f);
		tubeBetween(b, prev, pt, R, R, 1.0f, 1.0f, glm::vec2(1.0f), (i % 2) ? white : red, fn, 16);
		prev = pt;
	}
	return b.upload();
}

static Mesh buildGumdrop() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	ellipsoid(b, glm::vec3(0, 8, 0), glm::vec3(0, 1, 0), 30.0f, 0.85f, glm::vec2(1.0f), glm::vec3(1.0f), fn, 28);
	return b.upload();
}

// Ice Kingdom: crystal cluster and a frosted pine
static Mesh buildCrystal() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	const glm::vec3 ice(0.68f, 0.88f, 1.0f), ice2(0.85f, 0.95f, 1.0f);
	tubeBetween(b, glm::vec3(0, -3, 0), glm::vec3(4, 118, 2), 11.0f, 1.2f, 0.0f, 1.0f, glm::vec2(1.0f), ice, fn, 6);
	tubeBetween(b, glm::vec3(14, -3, 6), glm::vec3(34, 78, 14), 8.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), ice2, fn, 6);
	tubeBetween(b, glm::vec3(-14, -3, -4), glm::vec3(-30, 64, -12), 8.0f, 1.0f, 0.0f, 1.0f, glm::vec2(1.0f), ice2, fn, 6);
	tubeBetween(b, glm::vec3(6, -3, -16), glm::vec3(10, 46, -22), 6.0f, 0.8f, 0.0f, 1.0f, glm::vec2(1.0f), ice, fn, 6);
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

// Fire Kingdom: volcanic rock spires, a glowing lava pool and a fire pillar
static Mesh buildSpire() {
	MeshBuilder b; const SkinFn fn = rigid(0);
	const glm::vec3 white(1.0f);          // rock texture, darkened by the instance tint
	tubeBetween(b, glm::vec3(0, -3, 0), glm::vec3(0, 150, 0), 24.0f, 2.0f, 0.0f, 0.5f, glm::vec2(1.0f), white, fn, 12, 14.0f);
	tubeBetween(b, glm::vec3(26, -3, 10), glm::vec3(30, 92, 14), 16.0f, 2.0f, 0.0f, 0.5f, glm::vec2(1.0f), white, fn, 12, 14.0f);
	tubeBetween(b, glm::vec3(-22, -3, -8), glm::vec3(-26, 70, -12), 14.0f, 2.0f, 0.0f, 0.5f, glm::vec2(1.0f), white, fn, 12, 14.0f);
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

// Which props appear in which realm, and how crowded each realm is
static const float REALM_DENSITY[NUM_REALMS] = { 0.40f, 0.55f, 0.60f, 0.50f, 0.50f };

static int pickProp(int realm, float u) {
	switch (realm) {
		case REALM_DESERT: return u < 0.55f ? P_CACTUS : P_ROCK;
		case REALM_GRASS:  return u < 0.45f ? P_TREE : P_BUSH;
		case REALM_CANDY:  return u < 0.35f ? P_LOLLIPOP : (u < 0.70f ? P_CANE : P_GUMDROP);
		case REALM_ICE:    return u < 0.45f ? P_CRYSTAL : P_PINE;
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
	float dist;     // distance to Finn
};

int main(void)
{
	if (!glfwInit())
	{
		std::cerr << "Failed to initialize GLFW." << std::endl;
		return -1;
	}

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // For MacOS
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_SAMPLES, 4);                     // smooth edges (MSAA); set to 0 if your GPU is slow
	glfwWindowHint(GLFW_STENCIL_BITS, 8);                // needed by the shadows

	window = glfwCreateWindow(windowWidth, windowHeight, "Land of Ooo", NULL, NULL);
	if (window == NULL)
	{
		std::cerr << "Failed to open a GLFW window." << std::endl;
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(window);
	glfwSetKeyCallback(window, key_callback);
	glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);

	int version = gladLoadGL(glfwGetProcAddress);
	if (version == 0)
	{
		std::cerr << "Failed to initialize OpenGL context." << std::endl;
		return -1;
	}

	int fbw, fbh;
	glfwGetFramebufferSize(window, &fbw, &fbh);
	framebuffer_size_callback(window, fbw, fbh);

	glEnable(GL_DEPTH_TEST);
	glEnable(GL_CULL_FACE);
	glEnable(GL_MULTISAMPLE);

	Renderer renderer;
	if (!renderer.initialize()) {
		std::cerr << "Could not load the shaders - see the messages above." << std::endl;
		glfwTerminate();
		return -1;
	}

	FinnCharacter finn;
	finn.initialize();
	DogCharacter dog;
	dog.initialize();

	// Scenery meshes
	Mesh propMeshes[NUM_PROPS];
	propMeshes[P_CACTUS] = buildCactus();
	propMeshes[P_ROCK] = buildRock();
	propMeshes[P_TREE] = buildTree();
	propMeshes[P_BUSH] = buildBush();
	propMeshes[P_LOLLIPOP] = buildLollipop();
	propMeshes[P_CANE] = buildCane();
	propMeshes[P_GUMDROP] = buildGumdrop();
	propMeshes[P_CRYSTAL] = buildCrystal();
	propMeshes[P_PINE] = buildPine();
	propMeshes[P_SPIRE] = buildSpire();
	propMeshes[P_LAVA] = buildLava();
	propMeshes[P_FIRE] = buildFire();

	// The ground is one big flat square that follows the player; textures use world coordinates
	MeshBuilder groundBuilder;
	groundBuilder.addGrid(2800.0f, 1);
	Mesh groundMesh = groundBuilder.upload();

	// Textures (files if present, procedural stand-ins otherwise). Order matches the shader.
	GLuint textures[NUM_TEXTURES];
	textures[0] = loadTexture("sand.jpg", genSand);
	textures[1] = loadTexture("grass.jpg", genGrass);
	textures[2] = loadTexture("candy.jpg", genCandy);
	textures[3] = loadTexture("snow.jpg", genSnow);
	textures[4] = loadTexture("lava.jpg", genLava);
	textures[5] = loadTexture("rock.jpg", genRock);
	textures[6] = loadTexture("cactus.jpg", genCactus);

	double lastTime = glfwGetTime();
	float fTime = 0.0f;
	unsigned long frames = 0;

	// Character state (shared by Finn and the dog)
	glm::vec3 botPosition(0.0f, 0.0f, 0.0f);
	float botYaw = 0.0f;
	float walkPhase = 0.0f;
	float walkBlend = 0.0f;

	float clockTime = 0.0f;       // real time, for the tail wag
	float stretchClock = 6.5f;    // the dog stretches when this is in [0, 3.5) of every 10 s cycle

	std::vector<SceneObject> objects;

	do
	{
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

		double currentTime = glfwGetTime();
		float deltaTime = float(currentTime - lastTime);
		lastTime = currentTime;
		if (deltaTime > 0.1f) deltaTime = 0.1f;

		// ---- Input: W/S walk, A/D or Left/Right turn, Z/X rotate the sun, 1-5 jump to a realm ----
		bool keyForward  = glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS;
		bool keyBackward = glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS;
		bool keyLeft     = glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS;
		bool keyRight    = glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS;

		if (glfwGetKey(window, GLFW_KEY_Z) == GLFW_PRESS) sunAzimuth -= deltaTime * 1.0f;
		if (glfwGetKey(window, GLFW_KEY_X) == GLFW_PRESS) sunAzimuth += deltaTime * 1.0f;

		if (teleportTarget >= 0 && teleportTarget < NUM_REALMS) {
			botPosition = glm::vec3(REALMS[teleportTarget].center.x, 0.0f, REALMS[teleportTarget].center.y);
			botYaw = 0.0f;
		}
		teleportTarget = -1;

		if (keyLeft)  botYaw += deltaTime * 1.5f;
		if (keyRight) botYaw -= deltaTime * 1.5f;

		// Walking direction (yaw = 0 walks towards -Z, the way the characters face)
		glm::vec3 forward(sinf(botYaw), 0.0f, -cosf(botYaw));
		glm::vec3 rightDir(cosf(botYaw), 0.0f, sinf(botYaw));

		float dir = (keyForward ? 1.0f : 0.0f) - (keyBackward ? 1.0f : 0.0f);
		bool moving = (dir != 0.0f) && playAnimation;

		// Walk cycle speed and ground speed are linked, so the feet don't slide
		float phaseRate = 3.0f * playbackSpeed;
		float walkSpeed = STRIDE_FACTOR * phaseRate;

		if (moving) {
			walkPhase += dir * phaseRate * deltaTime;
			botPosition += forward * dir * walkSpeed * deltaTime;
		}

		// Ease into / out of the walk pose
		float target = moving ? 1.0f : 0.0f;
		walkBlend += (target - walkBlend) * glm::min(1.0f, deltaTime * 8.0f);

		// ---- Dog stretch schedule: every 10 s the dog stretches for 3.5 s (or press E) ----
		clockTime += deltaTime;
		stretchClock += deltaTime;
		if (triggerStretch) { stretchClock = 10.0f; triggerStretch = false; }
		stretchClock = fmodf(stretchClock, 10.0f);
		float stretch = 0.0f;
		if (stretchClock < 3.5f) {
			float x = stretchClock / 3.5f;
			auto sstep = [](float e0, float e1, float v) {
				float t = glm::clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
				return t * t * (3.0f - 2.0f * t);
			};
			stretch = sstep(0.0f, 0.3f, x) * (1.0f - sstep(0.7f, 1.0f, x));   // grow, hold, shrink
		}

		// ---- Scenery around Finn: which prop stands where depends on the realm there ----
		objects.clear();
		const float cell = 350.0f;
		int cx = (int)floorf(botPosition.x / cell);
		int cz = (int)floorf(botPosition.z / cell);
		for (int ix = cx - 5; ix <= cx + 5; ++ix) {
			for (int iz = cz - 5; iz <= cz + 5; ++iz) {
				float px = (ix + hash2(ix + 17, iz)) * cell;
				float pz = (iz + hash2(ix, iz + 31)) * cell;
				float rw[NUM_REALMS];
				realmWeights(px, pz, rw);
				int realm = dominantRealm(rw);

				if (hash2(ix, iz) > REALM_DENSITY[realm]) continue;
				if (nearRealmCenter(px, pz, 300.0f)) continue;           // keep the arrival points clear

				SceneObject o;
				o.prop = pickProp(realm, hash2(ix + 41, iz + 59));
				o.p = glm::vec3(px, 0.0f, pz);
				const PropInfo &info = PROP_INFO[o.prop];
				o.scale = info.scaleMin + (info.scaleMax - info.scaleMin) * hash2(ix + 5, iz + 5);
				o.yaw = hash2(ix + 3, iz + 11) * 2.0f * PI;
				float shade = 0.85f + 0.30f * hash2(ix + 23, iz + 7);
				o.tint = glm::vec3(shade);
				if (o.prop == P_GUMDROP || o.prop == P_LOLLIPOP) o.tint = CANDY_COLORS[(int)(hash2(ix + 23, iz + 7) * 6.0f) % 6];
				if (o.prop == P_SPIRE) o.tint *= 0.40f;                   // dark volcanic rock
				o.dist = glm::length(glm::vec2(px - botPosition.x, pz - botPosition.z));
				objects.push_back(o);
			}
		}

		// ---- Don't walk through things: push Finn (and the dog beside him) out of props ----
		for (const SceneObject &o : objects) {
			float rad = PROP_INFO[o.prop].colRadius * o.scale;
			if (rad <= 0.0f) continue;
			for (int k = 0; k < 2; ++k) {
				glm::vec2 q(botPosition.x, botPosition.z);
				if (k == 1) q += glm::vec2(rightDir.x, rightDir.z) * DOG_DISTANCE;
				glm::vec2 d = q - glm::vec2(o.p.x, o.p.z);
				float len = glm::length(d);
				float minDist = rad + (k == 1 ? 26.0f : 16.0f);
				if (len < minDist && len > 1e-3f) {
					glm::vec2 push = d / len * (minDist - len);
					botPosition.x += push.x;
					botPosition.z += push.y;
				}
			}
		}

		// Both characters use the SAME walk phase and blend, so every step, stop and reversal matches
		finn.pose(walkPhase, walkBlend);
		dog.pose(walkPhase, walkBlend, clockTime, stretch);

		// ---- Placement and camera (the world is flat, so the ground is at y = 0) ----
		glm::vec3 dogPosition = botPosition + rightDir * DOG_DISTANCE;

		glm::mat4 botModel = glm::translate(glm::mat4(1.0f), botPosition);
		botModel = glm::rotate(botModel, -botYaw, glm::vec3(0, 1, 0));
		glm::mat4 dogModel = glm::translate(glm::mat4(1.0f), dogPosition);
		dogModel = glm::rotate(dogModel, -botYaw, glm::vec3(0, 1, 0));

		eye_center = botPosition - forward * 300.0f + glm::vec3(0.0f, 140.0f, 0.0f);
		lookat = botPosition + glm::vec3(0.0f, 90.0f, 0.0f);
		glm::mat4 viewMatrix = glm::lookAt(eye_center, lookat, up);
		glm::mat4 projectionMatrix = glm::perspective(glm::radians(FoV), (float)windowWidth / (float)windowHeight, zNear, zFar);
		glm::mat4 vp = projectionMatrix * viewMatrix;
		glm::vec3 camForward = glm::normalize(lookat - eye_center);

		// ---- Light of the realm Finn is in ----
		glm::vec3 sunDirection = glm::normalize(glm::vec3(
			cosf(sunAzimuth) * cosf(SUN_ELEVATION), sinf(SUN_ELEVATION), sinf(sunAzimuth) * cosf(SUN_ELEVATION)));
		float rw[NUM_REALMS];
		realmWeights(botPosition.x, botPosition.z, rw);
		int currentRealm = dominantRealm(rw);
		Palette pal = blendPalette(rw, sunDirection);

		// ---- Sky first (no depth), then the scene ----
		renderer.drawSky(vp, eye_center, sunDirection, pal);
		renderer.beginFrame(eye_center, sunDirection, pal, (float)currentTime, textures);

		// ---- Ground ----
		renderer.draw(groundMesh, vp, glm::translate(glm::mat4(1.0f), glm::vec3(botPosition.x, 0.0f, botPosition.z)),
					  glm::vec3(1.0f), MAT_GROUND, nullptr);

		// ---- Scenery (skip what is behind the camera) ----
		auto objectModel = [](const SceneObject &o) {
			glm::mat4 m = glm::translate(glm::mat4(1.0f), o.p);
			m = glm::rotate(m, o.yaw, glm::vec3(0, 1, 0));
			return glm::scale(m, glm::vec3(o.scale));
		};
		auto inFrontOfCamera = [&](const SceneObject &o) {
			return glm::dot(o.p - eye_center, camForward) > -150.0f;
		};
		for (const SceneObject &o : objects) {
			if (!inFrontOfCamera(o)) continue;
			renderer.draw(propMeshes[o.prop], vp, objectModel(o), o.tint, PROP_INFO[o.prop].material, nullptr);
		}

		// ---- Finn and the dog (drawn with skinning) ----
		renderer.draw(finn.mesh, vp, botModel, glm::vec3(1.0f), MAT_VERTEX, &finn.jointMatrices);
		renderer.draw(dog.mesh, vp, dogModel, glm::vec3(1.0f), MAT_VERTEX, &dog.jointMatrices);

		// ---- Shadows: every object is flattened onto the ground along the sun's rays and drawn
		//      as a translucent dark shape. The stencil test makes overlapping parts darken only
		//      once, so a limb crossing the body doesn't leave a darker patch. ----
		glEnable(GL_STENCIL_TEST);
		glStencilFunc(GL_EQUAL, 0, 0xFF);
		glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		glDisable(GL_CULL_FACE);
		renderer.setShadowPass(true);

		renderer.draw(finn.mesh, vp, botModel, glm::vec3(1.0f), MAT_VERTEX, &finn.jointMatrices);
		renderer.draw(dog.mesh, vp, dogModel, glm::vec3(1.0f), MAT_VERTEX, &dog.jointMatrices);
		for (const SceneObject &o : objects) {
			if (!PROP_INFO[o.prop].shadow || o.dist > 1000.0f || !inFrontOfCamera(o)) continue;
			renderer.draw(propMeshes[o.prop], vp, objectModel(o), o.tint, MAT_VERTEX, nullptr);
		}

		renderer.setShadowPass(false);
		glEnable(GL_CULL_FACE);
		glDepthMask(GL_TRUE);
		glDisable(GL_BLEND);
		glDisable(GL_STENCIL_TEST);

		// FPS tracking
		frames++;
		fTime += deltaTime;
		if (fTime > 2.0f) {
			float fps = frames / fTime;
			frames = 0;
			fTime = 0;

			std::stringstream stream;
			stream << std::fixed << std::setprecision(1)
				   << "Land of Ooo - " << REALMS[currentRealm].name << " | FPS: " << fps
				   << " | W/S walk | A/D turn | 1-5 realms | Z/X sun | E stretch";
			glfwSetWindowTitle(window, stream.str().c_str());
		}

		glfwSwapBuffers(window);
		glfwPollEvents();

	} while (!glfwWindowShouldClose(window));

	renderer.cleanup();
	glfwTerminate();
	return 0;
}

static void framebuffer_size_callback(GLFWwindow *window, int width, int height)
{
	if (width <= 0 || height <= 0) return;
	windowWidth = width;
	windowHeight = height;
	glViewport(0, 0, width, height);
}

static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode)
{
	if (action != GLFW_PRESS) return;

	if (key == GLFW_KEY_UP) {
		playbackSpeed += 1.0f;
		if (playbackSpeed > 10.0f) playbackSpeed = 10.0f;
	}

	if (key == GLFW_KEY_DOWN) {
		playbackSpeed -= 1.0f;
		if (playbackSpeed < 1.0f) playbackSpeed = 1.0f;
	}

	if (key == GLFW_KEY_SPACE)
		playAnimation = !playAnimation;

	if (key == GLFW_KEY_E)
		triggerStretch = true;

	if (key >= GLFW_KEY_1 && key <= GLFW_KEY_5)
		teleportTarget = key - GLFW_KEY_1;

	if (key == GLFW_KEY_ESCAPE)
		glfwSetWindowShouldClose(window, GL_TRUE);
}