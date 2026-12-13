#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/constants.hpp>

// stb_image is only used to (optionally) load ../lab4/textures/sand.jpg.
// If the file is missing, a procedural sand texture is generated instead.
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <render/shader.h>

#include <vector>
#include <string>
#include <sstream>
#include <iostream>
#include <iomanip>
#define _USE_MATH_DEFINES
#include <math.h>

static GLFWwindow *window;
static int windowWidth = 1024;
static int windowHeight = 768;

static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);

// ---------------------------------------------------------------------------
// Camera / world settings
// ---------------------------------------------------------------------------
static glm::vec3 eye_center(0.0f, 140.0f, 300.0f);
static glm::vec3 lookat(0.0f, 90.0f, 0.0f);
static glm::vec3 up(0.0f, 1.0f, 0.0f);
static float FoV = 45.0f;
static float zNear = 10.0f;
static float zFar = 2500.0f;

static glm::vec3 skyColor(0.60f, 0.78f, 0.95f);

static bool playAnimation = true;
static float playbackSpeed = 2.0f;

static float hash2(int x, int z) {
	unsigned int n = (unsigned int)x * 73856093u ^ (unsigned int)z * 19349663u;
	n = (n << 13) ^ n;
	n = n * (n * n * 15731u + 789221u) + 1376312589u;
	return (n & 0x7fffffffu) / float(0x7fffffff);
}

// ---------------------------------------------------------------------------
// Mesh building. Every vertex carries: position, normal, colour,
// 4 joint indices and 4 skin weights (17 floats), exactly what skinning needs.
// ---------------------------------------------------------------------------
struct Mesh {
	GLuint vao = 0, vbo = 0;
	int vertexCount = 0;
};

struct MeshBuilder {
	std::vector<float> data;

	void vertex(const glm::vec3 &p, const glm::vec3 &n, const glm::vec3 &c, int jA, int jB, float wB) {
		data.push_back(p.x); data.push_back(p.y); data.push_back(p.z);
		data.push_back(n.x); data.push_back(n.y); data.push_back(n.z);
		data.push_back(c.x); data.push_back(c.y); data.push_back(c.z);
		data.push_back((float)jA); data.push_back((float)jB); data.push_back(0.0f); data.push_back(0.0f);
		data.push_back(1.0f - wB); data.push_back(wB); data.push_back(0.0f); data.push_back(0.0f);
	}

	// A box (only rectangles!). Its side faces are cut into 'ny' rings along Y.
	// Each vertex is skinned to joint jA (low y) and jB (high y), blended smoothly
	// between y0 and y1. Use jA == jB for a rigid part.
	void addBox(const glm::vec3 &c, const glm::vec3 &s, const glm::vec3 &color,
				int jA, int jB, float y0, float y1, int ny) {
		glm::vec3 h = s * 0.5f;

		auto weight = [&](float y) {
			if (y1 <= y0) return y >= y0 ? 1.0f : 0.0f;
			float t = glm::clamp((y - y0) / (y1 - y0), 0.0f, 1.0f);
			return t * t * (3.0f - 2.0f * t);
		};
		auto V = [&](const glm::vec3 &p, const glm::vec3 &n) {
			vertex(p, n, color, jA, jB, weight(p.y));
		};
		auto quad = [&](const glm::vec3 &p00, const glm::vec3 &p10, const glm::vec3 &p11, const glm::vec3 &p01, const glm::vec3 &n) {
			V(p00, n); V(p10, n); V(p11, n);
			V(p00, n); V(p11, n); V(p01, n);
		};

		// Four side faces
		const glm::vec3 normals[4] = { glm::vec3(1, 0, 0), glm::vec3(-1, 0, 0), glm::vec3(0, 0, 1), glm::vec3(0, 0, -1) };
		for (const glm::vec3 &n : normals) {
			glm::vec3 u = glm::cross(glm::vec3(0, 1, 0), n);
			float hu = fabsf(u.x) * h.x + fabsf(u.z) * h.z;
			glm::vec3 fc(c.x + n.x * h.x, 0.0f, c.z + n.z * h.z);
			auto P = [&](float su, float y) { return glm::vec3(fc.x + u.x * su, y, fc.z + u.z * su); };

			for (int k = 0; k < ny; ++k) {
				float ya = c.y - h.y + s.y * (float)k / (float)ny;
				float yb = c.y - h.y + s.y * (float)(k + 1) / (float)ny;
				quad(P(-hu, ya), P(hu, ya), P(hu, yb), P(-hu, yb), n);
			}
		}

		// Top and bottom caps
		float yt = c.y + h.y, yb = c.y - h.y;
		quad(glm::vec3(c.x - h.x, yt, c.z + h.z), glm::vec3(c.x + h.x, yt, c.z + h.z),
			 glm::vec3(c.x + h.x, yt, c.z - h.z), glm::vec3(c.x - h.x, yt, c.z - h.z), glm::vec3(0, 1, 0));
		quad(glm::vec3(c.x - h.x, yb, c.z - h.z), glm::vec3(c.x + h.x, yb, c.z - h.z),
			 glm::vec3(c.x + h.x, yb, c.z + h.z), glm::vec3(c.x - h.x, yb, c.z + h.z), glm::vec3(0, -1, 0));
	}

	Mesh upload() {
		Mesh m;
		m.vertexCount = (int)(data.size() / 17);
		glGenVertexArrays(1, &m.vao);
		glGenBuffers(1, &m.vbo);
		glBindVertexArray(m.vao);
		glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
		glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(float), data.data(), GL_STATIC_DRAW);

		const GLsizei stride = 17 * sizeof(float);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)(0 * sizeof(float)));  // position
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));  // normal
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float)));  // colour
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)(9 * sizeof(float)));  // joint indices
		glEnableVertexAttribArray(3);
		glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, (void*)(13 * sizeof(float))); // joint weights
		glEnableVertexAttribArray(4);
		glBindVertexArray(0);
		return m;
	}
};

// ---------------------------------------------------------------------------
// Renderer: one shader for the skinned character and for static world objects
// ---------------------------------------------------------------------------
struct Renderer {
	GLuint programID = 0;
	GLint mvpID, modelID, jointsID, skinnedID, texID, useTexID, uvScaleID, tintID;
	GLint lightID, shadowID, camID, fogID, blobID;

	const std::string vertexShader = R"(
		#version 330 core
		layout(location = 0) in vec3 vertexPosition;
		layout(location = 1) in vec3 vertexNormal;
		layout(location = 2) in vec3 vertexColor;
		layout(location = 3) in vec4 vertexJoints;
		layout(location = 4) in vec4 vertexWeights;

		uniform mat4 MVP;
		uniform mat4 MODEL;
		uniform mat4 jointMatrices[16];
		uniform int skinned;

		out vec3 worldPosition;
		out vec3 worldNormal;
		out vec3 baseColor;

		void main() {
			vec4 pos = vec4(vertexPosition, 1.0);
			vec3 nrm = vertexNormal;
			if (skinned == 1) {
				// Linear blend skinning
				mat4 skin =
					vertexWeights.x * jointMatrices[int(vertexJoints.x + 0.5)] +
					vertexWeights.y * jointMatrices[int(vertexJoints.y + 0.5)] +
					vertexWeights.z * jointMatrices[int(vertexJoints.z + 0.5)] +
					vertexWeights.w * jointMatrices[int(vertexJoints.w + 0.5)];
				pos = skin * pos;
				nrm = mat3(skin) * vertexNormal;
			}
			worldPosition = vec3(MODEL * pos);
			worldNormal = normalize(mat3(MODEL) * nrm);
			baseColor = vertexColor;
			gl_Position = MVP * pos;
		}
	)";

	const std::string fragmentShader = R"(
		#version 330 core
		in vec3 worldPosition;
		in vec3 worldNormal;
		in vec3 baseColor;
		out vec4 finalColor;

		uniform sampler2D tex;
		uniform int useTexture;
		uniform float uvScale;
		uniform vec3 tint;
		uniform vec3 lightPosition;
		uniform vec3 shadowCenter;
		uniform vec3 cameraPos;
		uniform vec3 fogColor;
		uniform float blobStrength;

		void main() {
			vec3 base = baseColor * tint;
			if (useTexture == 1) {
				base = texture(tex, worldPosition.xz * uvScale).rgb * tint;
			}

			vec3 N = normalize(worldNormal);
			vec3 L = normalize(lightPosition - worldPosition);
			float diffuse = max(dot(N, L), 0.0);
			vec3 color = base * (0.40 + 0.60 * diffuse);

			// Soft blob shadow under the character (ground only)
			float d = length(worldPosition.xz - shadowCenter.xz);
			float blob = 1.0 - smoothstep(20.0, 70.0, d);
			color *= 1.0 - blob * blobStrength;

			// Distance fog
			float dist = length(cameraPos - worldPosition);
			float fog = smoothstep(500.0, 1600.0, dist);
			color = mix(color, fogColor, fog);

			finalColor = vec4(color, 1.0);
		}
	)";

	void initialize() {
		programID = LoadShadersFromString(vertexShader, fragmentShader);
		mvpID = glGetUniformLocation(programID, "MVP");
		modelID = glGetUniformLocation(programID, "MODEL");
		jointsID = glGetUniformLocation(programID, "jointMatrices");
		skinnedID = glGetUniformLocation(programID, "skinned");
		texID = glGetUniformLocation(programID, "tex");
		useTexID = glGetUniformLocation(programID, "useTexture");
		uvScaleID = glGetUniformLocation(programID, "uvScale");
		tintID = glGetUniformLocation(programID, "tint");
		lightID = glGetUniformLocation(programID, "lightPosition");
		shadowID = glGetUniformLocation(programID, "shadowCenter");
		camID = glGetUniformLocation(programID, "cameraPos");
		fogID = glGetUniformLocation(programID, "fogColor");
		blobID = glGetUniformLocation(programID, "blobStrength");
	}

	void beginFrame(const glm::vec3 &lightPos, const glm::vec3 &shadowCenter, const glm::vec3 &cameraPos) {
		glUseProgram(programID);
		glUniform3fv(lightID, 1, &lightPos[0]);
		glUniform3fv(shadowID, 1, &shadowCenter[0]);
		glUniform3fv(camID, 1, &cameraPos[0]);
		glUniform3fv(fogID, 1, &skyColor[0]);
		glUniform1i(texID, 0);
	}

	void draw(const Mesh &mesh, const glm::mat4 &vp, const glm::mat4 &model,
			  const glm::vec3 &tint, GLuint texture, float uvScale, float blobStrength,
			  const std::vector<glm::mat4> *joints) {
		glm::mat4 mvp = vp * model;
		glUseProgram(programID);
		glUniformMatrix4fv(mvpID, 1, GL_FALSE, &mvp[0][0]);
		glUniformMatrix4fv(modelID, 1, GL_FALSE, &model[0][0]);
		glUniform3fv(tintID, 1, &tint[0]);
		glUniform1f(uvScaleID, uvScale);
		glUniform1f(blobID, blobStrength);

		if (joints) {
			glUniform1i(skinnedID, 1);
			glUniformMatrix4fv(jointsID, (GLsizei)joints->size(), GL_FALSE, &(*joints)[0][0][0]);
		} else {
			glUniform1i(skinnedID, 0);
		}

		if (texture) {
			glUniform1i(useTexID, 1);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, texture);
		} else {
			glUniform1i(useTexID, 0);
		}

		glBindVertexArray(mesh.vao);
		glDrawArrays(GL_TRIANGLES, 0, mesh.vertexCount);
		glBindVertexArray(0);
	}

	void cleanup() {
		glDeleteProgram(programID);
	}
};

// ---------------------------------------------------------------------------
// Sand texture: loads ../lab4/textures/sand.jpg, or generates a tileable one
// ---------------------------------------------------------------------------
static GLuint loadSandTexture(const char *path) {
	GLuint tex;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

	int w, h, channels;
	unsigned char *data = stbi_load(path, &w, &h, &channels, 3);
	if (data) {
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, data);
		stbi_image_free(data);
		std::cout << "Loaded texture: " << path << std::endl;
	} else {
		std::cout << "No " << path << " found - generating a procedural sand texture" << std::endl;
		const int S = 256;
		std::vector<unsigned char> pixels(S * S * 3);
		const glm::vec3 sand(0.86f, 0.72f, 0.46f);
		for (int y = 0; y < S; ++y) {
			for (int x = 0; x < S; ++x) {
				float n = hash2(x, y);
				float ripple = 0.5f + 0.5f * sinf(2.0f * 3.14159265f * (4.0f * x + 2.0f * y) / S); // tiles seamlessly
				float shade = 0.84f + 0.10f * n + 0.06f * ripple;
				glm::vec3 c = glm::clamp(sand * shade, 0.0f, 1.0f);
				int i = (y * S + x) * 3;
				pixels[i + 0] = (unsigned char)(c.r * 255.0f);
				pixels[i + 1] = (unsigned char)(c.g * 255.0f);
				pixels[i + 2] = (unsigned char)(c.b * 255.0f);
			}
		}
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, S, S, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
	}

	glGenerateMipmap(GL_TEXTURE_2D);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	return tex;
}

// ---------------------------------------------------------------------------
// The box character: skeleton + skinned mesh + procedural walk cycle
// ---------------------------------------------------------------------------
enum JointId {
	HIPS = 0, SPINE, HEAD,
	L_UP_ARM, L_LO_ARM, R_UP_ARM, R_LO_ARM,
	L_UP_LEG, L_LO_LEG, R_UP_LEG, R_LO_LEG,
	NUM_JOINTS
};

struct Joint {
	const char *name;
	int parent;
	glm::vec3 rest; // position in the bind pose (character stands at the origin, feet on y = 0, faces -Z)
};

struct BoxCharacter {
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

	// Ground speed (units/s) per rad/s of walk-cycle phase, so the feet don't slide.
	// Derived from leg length 90 and thigh swing +-0.40 rad. Tweak if you see sliding.
	static constexpr float strideFactor = 22.3f;

	void initialize() {
		const glm::vec3 shirt(0.20f, 0.45f, 0.75f);
		const glm::vec3 pants(0.25f, 0.25f, 0.32f);
		const glm::vec3 skin(0.93f, 0.75f, 0.60f);
		const glm::vec3 shoes(0.35f, 0.22f, 0.12f);
		const glm::vec3 visor(0.08f, 0.08f, 0.10f);
		const glm::vec3 pack(0.75f, 0.35f, 0.15f);
		const glm::vec3 belt(0.15f, 0.10f, 0.05f);

		MeshBuilder b;

		// Torso: bends smoothly between Hips and Spine around the waist
		b.addBox(glm::vec3(0, 122, 0), glm::vec3(40, 56, 22), shirt, HIPS, SPINE, 100.0f, 116.0f, 10);
		b.addBox(glm::vec3(0, 100, 0), glm::vec3(42, 6, 24), belt, HIPS, HIPS, 0, 0, 1);
		b.addBox(glm::vec3(0, 128, 16), glm::vec3(26, 34, 10), pack, SPINE, SPINE, 0, 0, 1);   // backpack: shows which way is "back"

		// Head (faces -Z) with a visor on the front
		b.addBox(glm::vec3(0, 164, 0), glm::vec3(28, 28, 26), skin, HEAD, HEAD, 0, 0, 1);
		b.addBox(glm::vec3(0, 167, -13.5f), glm::vec3(22, 8, 3), visor, HEAD, HEAD, 0, 0, 1);

		// Arms: one tall box each, skinned across the elbow so it bends smoothly
		for (int side = -1; side <= 1; side += 2) {
			float x = 26.0f * side;
			int up = side < 0 ? L_UP_ARM : R_UP_ARM;
			int lo = side < 0 ? L_LO_ARM : R_LO_ARM;
			b.addBox(glm::vec3(x, 118, 0), glm::vec3(10, 60, 10), shirt, lo, up, 106.0f, 122.0f, 10);
			b.addBox(glm::vec3(x, 82, 0), glm::vec3(11, 12, 11), skin, lo, lo, 0, 0, 1);           // hand
		}

		// Legs: one tall box each, skinned across the knee
		for (int side = -1; side <= 1; side += 2) {
			float x = 10.0f * side;
			int up = side < 0 ? L_UP_LEG : R_UP_LEG;
			int lo = side < 0 ? L_LO_LEG : R_LO_LEG;
			b.addBox(glm::vec3(x, 54, 0), glm::vec3(14, 92, 16), pants, lo, up, 46.0f, 60.0f, 16);
			b.addBox(glm::vec3(x, 4, -6), glm::vec3(14, 8, 26), shoes, lo, lo, 0, 0, 1);            // foot
		}

		mesh = b.upload();
		pose(0.0f, 0.0f);
	}

	static glm::mat4 rotX(float a) { return glm::rotate(glm::mat4(1.0f), a, glm::vec3(1, 0, 0)); }
	static glm::mat4 rotY(float a) { return glm::rotate(glm::mat4(1.0f), a, glm::vec3(0, 1, 0)); }

	// phase = position in the walk cycle (radians), blend = 0 (standing) .. 1 (full walk)
	void pose(float phase, float blend) {
		const float PI = glm::pi<float>();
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

	window = glfwCreateWindow(windowWidth, windowHeight, "Desert Walk", NULL, NULL);
	if (window == NULL)
	{
		std::cerr << "Failed to open a GLFW window." << std::endl;
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(window);
	glfwSetKeyCallback(window, key_callback);

	int version = gladLoadGL(glfwGetProcAddress);
	if (version == 0)
	{
		std::cerr << "Failed to initialize OpenGL context." << std::endl;
		return -1;
	}

	glClearColor(skyColor.r, skyColor.g, skyColor.b, 1.0f);
	glEnable(GL_DEPTH_TEST);
	glEnable(GL_CULL_FACE);

	Renderer renderer;
	renderer.initialize();

	BoxCharacter character;
	character.initialize();

	// Unit cube used for the ground, cacti and rocks
	MeshBuilder cubeBuilder;
	cubeBuilder.addBox(glm::vec3(0.0f), glm::vec3(1.0f), glm::vec3(1.0f), 0, 0, 0.0f, 0.0f, 1);
	Mesh cubeMesh = cubeBuilder.upload();

	GLuint sandTex = loadSandTexture("../lab4/textures/sand.jpg");

	glm::mat4 viewMatrix, projectionMatrix;
	projectionMatrix = glm::perspective(glm::radians(FoV), (float)windowWidth / windowHeight, zNear, zFar);

	double lastTime = glfwGetTime();
	float fTime = 0.0f;
	unsigned long frames = 0;

	// Character state
	glm::vec3 botPosition(0.0f, 0.0f, 0.0f);
	float botYaw = 0.0f;
	float walkPhase = 0.0f;
	float walkBlend = 0.0f;

	do
	{
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		double currentTime = glfwGetTime();
		float deltaTime = float(currentTime - lastTime);
		lastTime = currentTime;
		if (deltaTime > 0.1f) deltaTime = 0.1f;

		// ---- Input: W/S walk forward/backward, A/D or Left/Right turn ----
		bool keyForward  = glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS;
		bool keyBackward = glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS;
		bool keyLeft     = glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS;
		bool keyRight    = glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS;

		if (keyLeft)  botYaw += deltaTime * 1.5f;
		if (keyRight) botYaw -= deltaTime * 1.5f;

		// Walking direction (yaw = 0 walks towards -Z, the way the character faces)
		glm::vec3 forward(sinf(botYaw), 0.0f, -cosf(botYaw));

		float dir = (keyForward ? 1.0f : 0.0f) - (keyBackward ? 1.0f : 0.0f);
		bool moving = (dir != 0.0f) && playAnimation;

		// Walk cycle speed and ground speed are linked, so the feet don't slide
		float phaseRate = 3.0f * playbackSpeed;
		float walkSpeed = BoxCharacter::strideFactor * phaseRate;

		if (moving) {
			walkPhase += dir * phaseRate * deltaTime;
			botPosition += forward * dir * walkSpeed * deltaTime;
		}

		// Ease into / out of the walk pose
		float target = moving ? 1.0f : 0.0f;
		walkBlend += (target - walkBlend) * glm::min(1.0f, deltaTime * 8.0f);

		character.pose(walkPhase, walkBlend);

		// ---- Third-person camera that follows behind ----
		eye_center = botPosition - forward * 300.0f + glm::vec3(0.0f, 140.0f, 0.0f);
		lookat = botPosition + glm::vec3(0.0f, 90.0f, 0.0f);
		viewMatrix = glm::lookAt(eye_center, lookat, up);
		glm::mat4 vp = projectionMatrix * viewMatrix;

		// Sun follows the character so the lighting stays consistent
		glm::vec3 lightPosition = botPosition + glm::vec3(-275.0f, 500.0f, 800.0f);
		renderer.beginFrame(lightPosition, botPosition, eye_center);

		// ---- Ground: endless sand (texture coordinates come from world position) ----
		glm::mat4 groundModel = glm::translate(glm::mat4(1.0f), glm::vec3(botPosition.x, -2.0f, botPosition.z));
		groundModel = glm::scale(groundModel, glm::vec3(4000.0f, 4.0f, 4000.0f));
		renderer.draw(cubeMesh, vp, groundModel, glm::vec3(1.0f), sandTex, 0.01f, 0.5f, nullptr);

		// ---- Cacti and rocks scattered by grid cell (same objects every time you pass) ----
		auto cube = [&](const glm::vec3 &pos, const glm::vec3 &scale, const glm::vec3 &color, float rotY) {
			glm::mat4 m = glm::translate(glm::mat4(1.0f), pos);
			if (rotY != 0.0f) m = glm::rotate(m, rotY, glm::vec3(0, 1, 0));
			m = glm::scale(m, scale);
			renderer.draw(cubeMesh, vp, m, color, 0, 0.0f, 0.0f, nullptr);
		};

		const float cell = 350.0f;
		const glm::vec3 green(0.20f, 0.45f, 0.22f);
		const glm::vec3 rockColor(0.50f, 0.42f, 0.36f);
		int cx = (int)floorf(botPosition.x / cell);
		int cz = (int)floorf(botPosition.z / cell);
		for (int ix = cx - 5; ix <= cx + 5; ++ix) {
			for (int iz = cz - 5; iz <= cz + 5; ++iz) {
				float r = hash2(ix, iz);
				if (r > 0.45f) continue;

				glm::vec3 p((ix + hash2(ix + 17, iz)) * cell, 0.0f, (iz + hash2(ix, iz + 31)) * cell);
				if (glm::length(glm::vec2(p.x - botPosition.x, p.z - botPosition.z)) < 80.0f) continue;

				if (r < 0.25f) {
					float h = 90.0f + 80.0f * hash2(ix + 5, iz + 5);
					cube(p + glm::vec3(0.0f,   h * 0.5f,          0.0f), glm::vec3(22.0f, h,     22.0f), green, 0.0f);
					cube(p + glm::vec3(-24.0f, h * 0.55f,         0.0f), glm::vec3(30.0f, 14.0f, 14.0f), green, 0.0f);
					cube(p + glm::vec3(-36.0f, h * 0.55f + 20.0f, 0.0f), glm::vec3(14.0f, 40.0f, 14.0f), green, 0.0f);
					cube(p + glm::vec3( 24.0f, h * 0.40f,         0.0f), glm::vec3(30.0f, 14.0f, 14.0f), green, 0.0f);
					cube(p + glm::vec3( 36.0f, h * 0.40f + 18.0f, 0.0f), glm::vec3(14.0f, 36.0f, 14.0f), green, 0.0f);
				} else {
					float s = 30.0f + 50.0f * hash2(ix + 9, iz + 3);
					cube(p + glm::vec3(0.0f, s * 0.35f, 0.0f), glm::vec3(s * 1.3f, s * 0.7f, s), rockColor, hash2(ix, iz + 7) * 6.28f);
				}
			}
		}

		// ---- The character (drawn with skinning) ----
		glm::mat4 botModel = glm::translate(glm::mat4(1.0f), botPosition);
		botModel = glm::rotate(botModel, -botYaw, glm::vec3(0, 1, 0));
		renderer.draw(character.mesh, vp, botModel, glm::vec3(1.0f), 0, 0.0f, 0.0f, &character.jointMatrices);

		// FPS tracking
		frames++;
		fTime += deltaTime;
		if (fTime > 2.0f) {
			float fps = frames / fTime;
			frames = 0;
			fTime = 0;

			std::stringstream stream;
			stream << std::fixed << std::setprecision(2)
				   << "Desert Walk | FPS: " << fps
				   << " | W/S walk | A/D or Left/Right turn | Up/Down speed | Space pause";
			glfwSetWindowTitle(window, stream.str().c_str());
		}

		glfwSwapBuffers(window);
		glfwPollEvents();

	} while (!glfwWindowShouldClose(window));

	renderer.cleanup();
	glfwTerminate();
	return 0;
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

	if (key == GLFW_KEY_ESCAPE)
		glfwSetWindowShouldClose(window, GL_TRUE);
}