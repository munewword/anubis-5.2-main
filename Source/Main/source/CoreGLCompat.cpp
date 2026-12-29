#define CORE_GL_COMPAT_IMPLEMENTATION
#include "stdafx.h"

#undef glBegin
#undef glEnd
#undef glColor3f
#undef glColor3fv
#undef glColor3ub
#undef glColor4f
#undef glColor4ub
#undef glTexCoord2f
#undef glVertex2f
#undef glVertex2i
#undef glVertex3f
#undef glVertex3fv
#undef glNormal3f
#undef glMatrixMode
#undef glLoadIdentity
#undef glPushMatrix
#undef glPopMatrix
#undef glTranslatef
#undef glRotatef
#undef glScalef
#undef glOrtho
#undef gluPerspective
#undef gluOrtho2D
#undef glGetFloatv
#undef glEnable
#undef glDisable
#undef glAlphaFunc
#undef glFogf
#undef glFogfv
#undef glTexEnvi
#undef glTexEnvf
#undef glTexParameteri
#undef glPolygonMode
#undef glBindTexture
#undef glDeleteTextures
#undef glBlendFunc
#undef glDepthMask
#undef glDepthFunc
#undef glFrontFace
#undef glStencilFunc
#undef glStencilOp
#undef glColorMask
#undef glLineWidth
#undef glPointSize
#undef glViewport
#undef glClear
#undef glFlush
#undef glUseProgram
#undef glDrawRangeElements
#undef glReadPixels
#undef glTexImage2D
#undef glTexSubImage2D
#undef glPushAttrib
#undef glPopAttrib
#undef glEnableClientState
#undef glDisableClientState
#undef glVertexPointer
#undef glDrawArrays

#include "CoreGLCompat.h"
#if jdk_shader_local330
#include "New_ModelBMD.h"
#endif
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstring>

#ifndef ENABLE_FLUSH_ORIGIN_TELEMETRY
#define ENABLE_FLUSH_ORIGIN_TELEMETRY 0
#endif

#ifndef ENABLE_VBO_RING_WRAP_RESET
#define ENABLE_VBO_RING_WRAP_RESET 1
#endif
#ifndef ENABLE_GL_STATE_CACHE_V2
#define ENABLE_GL_STATE_CACHE_V2 1
#endif
#ifndef ENABLE_BATCH_QUAD_FAST
#define ENABLE_BATCH_QUAD_FAST 1
#endif

namespace
{
	struct CoreVertex
	{
		float position[3];
		float color[4];
		float texCoord[2];
	};

	struct ClientVertexArray
	{
		bool enabled;
		GLint size;
		GLenum type;
		GLsizei stride;
		const unsigned char* pointer;

		ClientVertexArray() : enabled(false), size(3), type(GL_FLOAT), stride(0), pointer(NULL) {}
	};

	GLuint g_program = 0;
	GLuint g_vao = 0;
	GLuint g_vbo = 0;
	const size_t STREAM_BUFFER_SIZE = 16 * 1024 * 1024;   // 16.777.216 B = 466.033 vertices (36 B)
	size_t g_streamOffset = 0;
	size_t g_vboCapacity = 0;
	GLuint g_currentProgram = 0;
	bool g_initialized = false;
	bool g_insideBegin = false;
	GLenum g_primitive = GL_TRIANGLES;
	std::vector<CoreVertex> g_vertices;
	std::vector<CoreVertex> g_drawVertices;
	std::vector<CoreVertex> g_clientVertices;
	std::vector<CoreVertex> g_pendingVertices;
	GLenum g_pendingPrimitive = GL_TRIANGLES;
	GLuint g_boundTexture2D = 0;
	bool g_textureBindingKnown = false;
	std::unordered_map<GLenum, bool> g_capabilityState;
#if ENABLE_GL_STATE_CACHE_V2
	bool g_capBlend = false;
	bool g_capCull = false;
	bool g_capDepth = false;
	bool g_capStencil = false;
#endif
	unsigned long long g_flushPendingCallCount = 0;
	unsigned long long g_drawCallCount = 0;
	unsigned long long g_vboReallocationCount = 0;

	// Flush origin tags: enum definida fora do guard para que os call sites
	// (FlushTracked) compilem com a telemetria desligada (macro = 0).
	enum FlushOriginTag
	{
		FLUSH_ORIGIN_TEXTURE = 0,   // BindTexture, DeleteTextures, TexImage2D, TexSubImage2D, TexParameteri
		FLUSH_ORIGIN_BLEND = 1,     // BlendFunc, AlphaFunc
		FLUSH_ORIGIN_CAP_TEX2D = 2, // Enable/Disable GL_TEXTURE_2D
		FLUSH_ORIGIN_CAP_ALPHA = 3, // Enable/Disable GL_ALPHA_TEST
		FLUSH_ORIGIN_CAP_FOG = 4,   // Enable/Disable GL_FOG, Fogf, Fogfv
		FLUSH_ORIGIN_CAP_OTHER = 5, // Enable/Disable generico (g_capabilityState), TexEnvi, Clear
		FLUSH_ORIGIN_END = 6,       // End (troca de primitivo / limite batch)
		FLUSH_ORIGIN_PROGRAM_MATRIX = 7, // UseProgram, LoadIdentity, PopMatrix, Translatef, Rotatef, Scalef, Ortho, Perspective, Viewport
		FLUSH_ORIGIN_OTHER = 8,     // PushAttrib, PopAttrib, DrawRangeElements, DrawArrays, ReadPixels, PushMatrix, LineWidth, PointSize, PolygonMode, DepthMask, DepthFunc, FrontFace, StencilFunc, StencilOp, ColorMask, Shutdown
		FLUSH_ORIGIN_COUNT = 9
	};

#if ENABLE_FLUSH_ORIGIN_TELEMETRY
	unsigned long long g_flushOriginCounts[FLUSH_ORIGIN_COUNT] = { 0 };
	int g_flushOriginTag = FLUSH_ORIGIN_OTHER;
	unsigned long long g_flushOriginLastSampleMs = 0;

	void SetFlushOriginTag(int tag) { g_flushOriginTag = tag; }

	// Etapa 5a: sub-contadores por capability dentro de FLUSH_ORIGIN_CAP_OTHER.
	enum FlushCapSubTag
	{
		CAPSUB_BLEND = 0,      // GL_BLEND
		CAPSUB_CULLFACE = 1,   // GL_CULL_FACE
		CAPSUB_DEPTHTEST = 2,  // GL_DEPTH_TEST
		CAPSUB_STENCILTEST = 3,// GL_STENCIL_TEST
		CAPSUB_TEXENVI = 4,    // TexEnvi (GL_TEXTURE_ENV_MODE)
		CAPSUB_CLEAR = 5,      // Clear
		CAPSUB_OTHER_CAP = 6,  // demais capabilities genericas
		CAPSUB_COUNT = 7
	};
	unsigned long long g_flushCapSubCounts[CAPSUB_COUNT] = { 0 };
	int g_flushCapSubTag = CAPSUB_OTHER_CAP;

	int MapCapabilityToCapSub(GLenum capability)
	{
		switch (capability)
		{
		case GL_BLEND: return CAPSUB_BLEND;
		case GL_CULL_FACE: return CAPSUB_CULLFACE;
		case GL_DEPTH_TEST: return CAPSUB_DEPTHTEST;
		case GL_STENCIL_TEST: return CAPSUB_STENCILTEST;
		default: return CAPSUB_OTHER_CAP;
		}
	}

	void SampleFlushOrigins()
	{
		const unsigned long long nowMs = GetTickCount64();
		const unsigned long long deltaMs = nowMs - g_flushOriginLastSampleMs;
		if (deltaMs < 1000)
			return;
		g_flushOriginLastSampleMs = nowMs;
		char buf[512];
		sprintf(buf, "FLUSH ORIGINS/s: Tex %llu | Blend %llu | CapTex2D %llu | CapAlpha %llu | CapFog %llu | CapOther %llu | End %llu | Prog/Mtx %llu | Other %llu (delta %llums)",
			g_flushOriginCounts[FLUSH_ORIGIN_TEXTURE], g_flushOriginCounts[FLUSH_ORIGIN_BLEND],
			g_flushOriginCounts[FLUSH_ORIGIN_CAP_TEX2D], g_flushOriginCounts[FLUSH_ORIGIN_CAP_ALPHA],
			g_flushOriginCounts[FLUSH_ORIGIN_CAP_FOG], g_flushOriginCounts[FLUSH_ORIGIN_CAP_OTHER],
			g_flushOriginCounts[FLUSH_ORIGIN_END], g_flushOriginCounts[FLUSH_ORIGIN_PROGRAM_MATRIX],
			g_flushOriginCounts[FLUSH_ORIGIN_OTHER], deltaMs);
		OutputDebugStringA(buf);
		OutputDebugStringA("\n");
		char subBuf[384];
		sprintf(subBuf, "CAPOTHER SUB/s: Blend %llu | CullFace %llu | DepthTest %llu | StencilTest %llu | TexEnvi %llu | Clear %llu | OtherCap %llu",
			g_flushCapSubCounts[CAPSUB_BLEND], g_flushCapSubCounts[CAPSUB_CULLFACE],
			g_flushCapSubCounts[CAPSUB_DEPTHTEST], g_flushCapSubCounts[CAPSUB_STENCILTEST],
			g_flushCapSubCounts[CAPSUB_TEXENVI], g_flushCapSubCounts[CAPSUB_CLEAR],
			g_flushCapSubCounts[CAPSUB_OTHER_CAP]);
		OutputDebugStringA(subBuf);
		OutputDebugStringA("\n");
		for (int i = 0; i < CAPSUB_COUNT; ++i)
			g_flushCapSubCounts[i] = 0;
		for (int i = 0; i < FLUSH_ORIGIN_COUNT; ++i)
			g_flushOriginCounts[i] = 0;
	}

	void FlushTracked(int tag)
	{
		SetFlushOriginTag(tag);
		CoreGLCompat::FlushPending();
	}

	void FlushTrackedCap(GLenum capability)
	{
		g_flushOriginTag = FLUSH_ORIGIN_CAP_OTHER;
		g_flushCapSubTag = MapCapabilityToCapSub(capability);
		CoreGLCompat::FlushPending();
	}
	void FlushTrackedCapTexEnvi()
	{
		g_flushOriginTag = FLUSH_ORIGIN_CAP_OTHER;
		g_flushCapSubTag = CAPSUB_TEXENVI;
		CoreGLCompat::FlushPending();
	}
	void FlushTrackedClear()
	{
		g_flushOriginTag = FLUSH_ORIGIN_CAP_OTHER;
		g_flushCapSubTag = CAPSUB_CLEAR;
		CoreGLCompat::FlushPending();
	}
#else
	inline void FlushTracked(int)
	{
		CoreGLCompat::FlushPending();
	}
	inline void FlushTrackedCap(GLenum)
	{
		CoreGLCompat::FlushPending();
	}
	inline void FlushTrackedCapTexEnvi()
	{
		CoreGLCompat::FlushPending();
	}
	inline void FlushTrackedClear()
	{
		CoreGLCompat::FlushPending();
	}
#endif

	struct PipelineState
	{
		bool blendKnown;
		GLenum blendSource;
		GLenum blendDestination;
		bool depthMaskKnown;
		GLboolean depthMask;
		bool depthFuncKnown;
		GLenum depthFunc;
		bool frontFaceKnown;
		GLenum frontFace;
		bool stencilFuncKnown;
		GLenum stencilFunction;
		GLint stencilReference;
		GLuint stencilMask;
		bool stencilOpKnown;
		GLenum stencilFail;
		GLenum stencilDepthFail;
		GLenum stencilDepthPass;
		bool colorMaskKnown;
		GLboolean colorMask[4];
		bool lineWidthKnown;
		GLfloat lineWidth;
		bool pointSizeKnown;
		GLfloat pointSize;
		bool viewportKnown;
		GLint viewport[4];
		bool polygonModeKnown;
		GLenum polygonMode;

		PipelineState()
			: blendKnown(false), blendSource(GL_ONE), blendDestination(GL_ZERO),
			depthMaskKnown(false), depthMask(GL_TRUE), depthFuncKnown(false), depthFunc(GL_LESS),
			frontFaceKnown(false), frontFace(GL_CCW), stencilFuncKnown(false),
			stencilFunction(GL_ALWAYS), stencilReference(0), stencilMask(~0u),
			stencilOpKnown(false), stencilFail(GL_KEEP), stencilDepthFail(GL_KEEP),
			stencilDepthPass(GL_KEEP), colorMaskKnown(false), lineWidthKnown(false),
			lineWidth(1.0f), pointSizeKnown(false), pointSize(1.0f), viewportKnown(false),
			polygonModeKnown(false), polygonMode(GL_FILL)
		{
			colorMask[0] = colorMask[1] = colorMask[2] = colorMask[3] = GL_TRUE;
			viewport[0] = viewport[1] = viewport[2] = viewport[3] = 0;
		}
	} g_pipelineState;

	struct ImmediateUniformLocations
	{
		GLint projection;
		GLint modelView;
		GLint texture;
		GLint textureEnabled;
		GLint alphaTestEnabled;
		GLint alphaReference;
		GLint textureEnvironment;
		GLint fogEnabled;
		GLint fogColor;
		GLint fogStart;
		GLint fogEnd;
	} g_uniforms;

	bool g_matrixUniformsDirty = true;
	bool g_stateUniformsDirty = true;
	unsigned long long g_fogVersion = 1;
	unsigned long long g_immediateFogVersion = 0;

	struct FogUniformState
	{
		GLint enabled;
		GLint color;
		GLint start;
		GLint end;
		bool initialized;
		unsigned long long appliedVersion;

		FogUniformState() : enabled(-1), color(-1), start(-1), end(-1), initialized(false), appliedVersion(0) {}
	};
	std::unordered_map<GLuint, FogUniformState> g_fogUniformCache;

	glm::mat4 g_projection(1.0f);
	glm::mat4 g_modelView(1.0f);
	std::vector<glm::mat4> g_projectionStack;
	std::vector<glm::mat4> g_modelViewStack;
	GLenum g_matrixMode = GL_MODELVIEW;

	float g_color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	float g_texCoord[2] = { 0.0f, 0.0f };
	bool g_textureEnabled = false;
	bool g_alphaTestEnabled = false;
	bool g_fogEnabled = false;
	float g_alphaReference = 0.0f;
	GLint g_textureEnvironment = GL_MODULATE;
	float g_fogColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	float g_fogStart = 1200.0f;
	float g_fogEnd = 2700.0f;
	float g_fogDensity = 1.0f;
	ClientVertexArray g_clientVertexArray;

	struct AttributeState
	{
		bool textureEnabled;
		bool alphaTestEnabled;
		bool fogEnabled;
		bool blendEnabled;
		bool depthTestEnabled;
		bool cullFaceEnabled;
		bool stencilTestEnabled;
		GLboolean depthMask;
		GLint blendSource;
		GLint blendDestination;
		GLint textureBinding;
		GLint textureEnvironment;
		float alphaReference;
		float color[4];
		glm::mat4 projection;
		glm::mat4 modelView;
	};
	std::vector<AttributeState> g_attributeStack;

	void MarkMatrixDirty()
	{
		g_matrixUniformsDirty = true;
	}

	void MarkStateDirty()
	{
		g_stateUniformsDirty = true;
	}

	void MarkFogDirty()
	{
		++g_fogVersion;
		if (g_fogVersion == 0)
			g_fogVersion = 1;
	}

	glm::mat4& CurrentMatrix()
	{
		return (g_matrixMode == GL_PROJECTION) ? g_projection : g_modelView;
	}

	std::vector<glm::mat4>& CurrentMatrixStack()
	{
		return (g_matrixMode == GL_PROJECTION) ? g_projectionStack : g_modelViewStack;
	}

	GLuint CompileShader(GLenum type, const char* source)
	{
		GLuint shader = glCreateShader(type);
		glShaderSource(shader, 1, &source, NULL);
		glCompileShader(shader);

		GLint compiled = GL_FALSE;
		glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
		if (compiled == GL_FALSE)
		{
			glDeleteShader(shader);
			return 0;
		}

		return shader;
	}

	bool BuildProgram()
	{
		static const char* vertexSource =
			"#version 330 core\n"
			"layout(location=0) in vec3 aPosition;\n"
			"layout(location=1) in vec4 aColor;\n"
			"layout(location=2) in vec2 aTexCoord;\n"
			"uniform mat4 uProjection;\n"
			"uniform mat4 uModelView;\n"
			"out vec4 vColor;\n"
			"out vec2 vTexCoord;\n"
			"out float vFogDepth;\n"
			"void main(){\n"
			" vec4 viewPosition=uModelView*vec4(aPosition,1.0);\n"
			" gl_Position=uProjection*viewPosition;\n"
			" vColor=aColor;\n"
			" vTexCoord=aTexCoord;\n"
			" vFogDepth=abs(viewPosition.z);\n"
			"}\n";

		static const char* fragmentSource =
			"#version 330 core\n"
			"in vec4 vColor;\n"
			"in vec2 vTexCoord;\n"
			"in float vFogDepth;\n"
			"uniform sampler2D uTexture;\n"
			"uniform bool uTextureEnabled;\n"
			"uniform bool uAlphaTestEnabled;\n"
			"uniform float uAlphaReference;\n"
			"uniform int uTextureEnvironment;\n"
			"uniform bool uFogEnabled;\n"
			"uniform vec4 uFogColor;\n"
			"uniform float uFogStart;\n"
			"uniform float uFogEnd;\n"
			"out vec4 FragColor;\n"
			"void main(){\n"
			" vec4 result=vColor;\n"
			" if(uTextureEnabled){\n"
			"  vec4 texel=texture(uTexture,vTexCoord);\n"
			"  if(uTextureEnvironment==1) result=texel;\n"
			"  else if(uTextureEnvironment==2) result=clamp(texel+vColor,0.0,1.0);\n"
			"  else result=texel*vColor;\n"
			" }\n"
			" if(uAlphaTestEnabled && result.a<=uAlphaReference) discard;\n"
			" if(uFogEnabled){\n"
			"  float fogFactor=clamp((uFogEnd-vFogDepth)/max(uFogEnd-uFogStart,0.0001),0.0,1.0);\n"
			"  result=mix(uFogColor,result,fogFactor);\n"
			" }\n"
			" FragColor=result;\n"
			"}\n";

		GLuint vertexShader = CompileShader(GL_VERTEX_SHADER, vertexSource);
		GLuint fragmentShader = CompileShader(GL_FRAGMENT_SHADER, fragmentSource);
		if (vertexShader == 0 || fragmentShader == 0)
		{
			if (vertexShader != 0) glDeleteShader(vertexShader);
			if (fragmentShader != 0) glDeleteShader(fragmentShader);
			return false;
		}

		g_program = glCreateProgram();
		glAttachShader(g_program, vertexShader);
		glAttachShader(g_program, fragmentShader);
		glLinkProgram(g_program);
		glDeleteShader(vertexShader);
		glDeleteShader(fragmentShader);

		GLint linked = GL_FALSE;
		glGetProgramiv(g_program, GL_LINK_STATUS, &linked);
		return linked == GL_TRUE;
	}

	void AppendVertex(float x, float y, float z)
	{
		if (!g_insideBegin)
			return;

		CoreVertex vertex;
		vertex.position[0] = x;
		vertex.position[1] = y;
		vertex.position[2] = z;
		memcpy(vertex.color, g_color, sizeof(g_color));
		memcpy(vertex.texCoord, g_texCoord, sizeof(g_texCoord));
		g_vertices.push_back(vertex);
	}

	void AppendTriangle(const CoreVertex& a, const CoreVertex& b, const CoreVertex& c)
	{
		g_drawVertices.push_back(a);
		g_drawVertices.push_back(b);
		g_drawVertices.push_back(c);
	}

	void AppendLine(const CoreVertex& a, const CoreVertex& b)
	{
		g_drawVertices.push_back(a);
		g_drawVertices.push_back(b);
	}

	GLenum ConvertPrimitive(const CoreVertex*& drawData, size_t& drawCount)
	{
		g_drawVertices.clear();
		const CoreVertex* const src = g_vertices.data();
		const size_t vertexCount = g_vertices.size();

		if (g_primitive == GL_QUADS)
		{
			const size_t quadCount = vertexCount / 4;
			g_drawVertices.resize(quadCount * 6);
			CoreVertex* dst = g_drawVertices.data();
			size_t o = 0;
			for (size_t i = 0; i + 3 < vertexCount; i += 4)
			{
				dst[o] = src[i];
				dst[o + 1] = src[i + 1];
				dst[o + 2] = src[i + 2];
				dst[o + 3] = src[i];
				dst[o + 4] = src[i + 2];
				dst[o + 5] = src[i + 3];
				o += 6;
			}
			drawData = g_drawVertices.data();
			drawCount = g_drawVertices.size();
			return GL_TRIANGLES;
		}

		if (g_primitive == GL_QUAD_STRIP)
		{
			const size_t quadCount = (vertexCount >= 4) ? ((vertexCount - 4) / 2 + 1) : 0;
			g_drawVertices.resize(quadCount * 6);
			CoreVertex* dst = g_drawVertices.data();
			size_t o = 0;
			for (size_t i = 0; i + 3 < vertexCount; i += 2)
			{
				dst[o] = src[i];
				dst[o + 1] = src[i + 1];
				dst[o + 2] = src[i + 3];
				dst[o + 3] = src[i];
				dst[o + 4] = src[i + 3];
				dst[o + 5] = src[i + 2];
				o += 6;
			}
			drawData = g_drawVertices.data();
			drawCount = g_drawVertices.size();
			return GL_TRIANGLES;
		}

		if (g_primitive == GL_POLYGON)
		{
			const size_t triCount = (vertexCount > 2) ? (vertexCount - 2) : 0;
			g_drawVertices.resize(triCount * 3);
			CoreVertex* dst = g_drawVertices.data();
			size_t o = 0;
			for (size_t i = 1; i + 1 < vertexCount; ++i)
			{
				dst[o] = src[0];
				dst[o + 1] = src[i];
				dst[o + 2] = src[i + 1];
				o += 3;
			}
			drawData = g_drawVertices.data();
			drawCount = g_drawVertices.size();
			return GL_TRIANGLES;
		}

		if (g_primitive == GL_TRIANGLE_FAN)
		{
			const size_t triCount = (vertexCount > 2) ? (vertexCount - 2) : 0;
			g_drawVertices.resize(triCount * 3);
			CoreVertex* dst = g_drawVertices.data();
			size_t o = 0;
			for (size_t i = 1; i + 1 < vertexCount; ++i)
			{
				dst[o] = src[0];
				dst[o + 1] = src[i];
				dst[o + 2] = src[i + 1];
				o += 3;
			}
			drawData = g_drawVertices.data();
			drawCount = g_drawVertices.size();
			return GL_TRIANGLES;
		}

		if (g_primitive == GL_TRIANGLE_STRIP)
		{
			const size_t triCount = (vertexCount > 2) ? (vertexCount - 2) : 0;
			g_drawVertices.resize(triCount * 3);
			CoreVertex* dst = g_drawVertices.data();
			size_t o = 0;
			for (size_t i = 0; i + 2 < vertexCount; ++i)
			{
				if ((i & 1) == 0)
				{
					dst[o] = src[i];
					dst[o + 1] = src[i + 1];
					dst[o + 2] = src[i + 2];
				}
				else
				{
					dst[o] = src[i + 1];
					dst[o + 1] = src[i];
					dst[o + 2] = src[i + 2];
				}
				o += 3;
			}
			drawData = g_drawVertices.data();
			drawCount = g_drawVertices.size();
			return GL_TRIANGLES;
		}

		if (g_primitive == GL_LINE_STRIP || g_primitive == GL_LINE_LOOP)
		{
			const bool lineLoop = (g_primitive == GL_LINE_LOOP);
			const size_t segmentCount = (vertexCount > 1) ? (vertexCount - 1) : 0;
			const size_t closingSegments = (lineLoop && vertexCount > 2) ? 1 : 0;
			g_drawVertices.resize((segmentCount + closingSegments) * 2);
			CoreVertex* dst = g_drawVertices.data();
			size_t o = 0;
			for (size_t i = 0; i + 1 < vertexCount; ++i)
			{
				dst[o] = src[i];
				dst[o + 1] = src[i + 1];
				o += 2;
			}
			if (lineLoop && vertexCount > 2)
			{
				dst[o] = src[vertexCount - 1];
				dst[o + 1] = src[0];
				o += 2;
			}
			drawData = g_drawVertices.data();
			drawCount = g_drawVertices.size();
			return GL_LINES;
		}

		drawData = g_vertices.data();
		drawCount = g_vertices.size();
		return g_primitive;
	}

	void UploadCommonUniforms()
	{
		if (g_matrixUniformsDirty)
		{
			glUniformMatrix4fv(g_uniforms.projection, 1, GL_FALSE, glm::value_ptr(g_projection));
			glUniformMatrix4fv(g_uniforms.modelView, 1, GL_FALSE, glm::value_ptr(g_modelView));
			g_matrixUniformsDirty = false;
		}

		if (g_stateUniformsDirty)
		{
			int textureEnvironment = 0;
			if (g_textureEnvironment == GL_REPLACE) textureEnvironment = 1;
			else if (g_textureEnvironment == GL_ADD) textureEnvironment = 2;

			glUniform1i(g_uniforms.textureEnabled, g_textureEnabled ? 1 : 0);
			glUniform1i(g_uniforms.alphaTestEnabled, g_alphaTestEnabled ? 1 : 0);
			glUniform1f(g_uniforms.alphaReference, g_alphaReference);
			glUniform1i(g_uniforms.textureEnvironment, textureEnvironment);
			g_stateUniformsDirty = false;
		}

		if (g_immediateFogVersion != g_fogVersion)
		{
			glUniform1i(g_uniforms.fogEnabled, g_fogEnabled ? 1 : 0);
			glUniform4fv(g_uniforms.fogColor, 1, g_fogColor);
			glUniform1f(g_uniforms.fogStart, g_fogStart);
			glUniform1f(g_uniforms.fogEnd, g_fogEnd);
			g_immediateFogVersion = g_fogVersion;
		}
	}

	bool EnsureVboCapacity(size_t needed)
	{
		if (needed <= g_vboCapacity)
			return false;
		const size_t newSize = (needed > STREAM_BUFFER_SIZE) ? needed : static_cast<size_t>(STREAM_BUFFER_SIZE);
		glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
		glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(newSize), NULL, GL_STREAM_DRAW);
		g_vboCapacity = newSize;
		++g_vboReallocationCount;
		return true;
	}

	void DrawVertexBuffer(GLenum mode, const CoreVertex* vertices, size_t count)
	{
		if (!g_initialized || vertices == NULL || count == 0)
			return;

		GLEW_GET_FUN(__glewUseProgram)(g_program);
		g_currentProgram = g_program;
		UploadCommonUniforms();
		glBindVertexArray(g_vao);
		glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
		const size_t uploadSize = count * sizeof(CoreVertex);
		if (uploadSize > STREAM_BUFFER_SIZE)
		{
			if (!EnsureVboCapacity(uploadSize))
			{
				glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(g_vboCapacity), NULL, GL_STREAM_DRAW);
				++g_vboReallocationCount;
			}
			glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(uploadSize), vertices);
			glDrawArrays(mode, 0, static_cast<GLsizei>(count));
			++g_drawCallCount;
			g_streamOffset = 0;
		}
		else
		{
			const size_t ringLimit = (g_vboCapacity > 0) ? g_vboCapacity : STREAM_BUFFER_SIZE;
			if (g_streamOffset + uploadSize > ringLimit)
			{
#if ENABLE_VBO_RING_WRAP_RESET
				// Ring wrap: rewind only; the 16 MB storage persists and prior glDrawArrays
				// calls consumed the old contents (driver snapshots at call time), so
				// overwriting from offset 0 is safe. No realloc here, therefore
				// g_vboReallocationCount is NOT incremented (VBOalloc/f then counts only the
				// large-buffer realloc paths in EnsureVboCapacity and the >16MB branch).
				g_streamOffset = 0;
#else
				glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(ringLimit), NULL, GL_STREAM_DRAW);
				++g_vboReallocationCount;
				g_streamOffset = 0;
#endif
			}

			glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(g_streamOffset), uploadSize, vertices);
			const GLint firstVertex = static_cast<GLint>(g_streamOffset / sizeof(CoreVertex));
			glDrawArrays(mode, firstVertex, static_cast<GLsizei>(count));
			++g_drawCallCount;
			g_streamOffset += uploadSize;
		}

		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glBindVertexArray(0);
		GLEW_GET_FUN(__glewUseProgram)(0);
		g_currentProgram = 0;
#if jdk_shader_local330
		OGL330MODEL::InvalidateShaderCache();
#endif
	}

	bool IsLegacyCapability(GLenum capability)
	{
		return capability == GL_TEXTURE_2D ||
			capability == GL_ALPHA_TEST ||
			capability == GL_FOG ||
			capability == GL_LIGHTING ||
			capability == GL_POINT_SMOOTH ||
			capability == GL_VERTEX_PROGRAM_ARB ||
			capability == GL_FRAGMENT_PROGRAM_ARB;
	}
}

bool CoreGLCompat::Initialize()
{
	if (g_initialized)
		return true;
	if (!BuildProgram())
		return false;

	glGenVertexArrays(1, &g_vao);
	glGenBuffers(1, &g_vbo);
	glBindVertexArray(g_vao);
	glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
	glBufferData(GL_ARRAY_BUFFER, STREAM_BUFFER_SIZE, NULL, GL_STREAM_DRAW);
	g_vboCapacity = STREAM_BUFFER_SIZE;
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(CoreVertex), reinterpret_cast<void*>(offsetof(CoreVertex, position)));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(CoreVertex), reinterpret_cast<void*>(offsetof(CoreVertex, color)));
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(CoreVertex), reinterpret_cast<void*>(offsetof(CoreVertex, texCoord)));
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindVertexArray(0);

	g_uniforms.projection = glGetUniformLocation(g_program, "uProjection");
	g_uniforms.modelView = glGetUniformLocation(g_program, "uModelView");
	g_uniforms.texture = glGetUniformLocation(g_program, "uTexture");
	g_uniforms.textureEnabled = glGetUniformLocation(g_program, "uTextureEnabled");
	g_uniforms.alphaTestEnabled = glGetUniformLocation(g_program, "uAlphaTestEnabled");
	g_uniforms.alphaReference = glGetUniformLocation(g_program, "uAlphaReference");
	g_uniforms.textureEnvironment = glGetUniformLocation(g_program, "uTextureEnvironment");
	g_uniforms.fogEnabled = glGetUniformLocation(g_program, "uFogEnabled");
	g_uniforms.fogColor = glGetUniformLocation(g_program, "uFogColor");
	g_uniforms.fogStart = glGetUniformLocation(g_program, "uFogStart");
	g_uniforms.fogEnd = glGetUniformLocation(g_program, "uFogEnd");

	GLEW_GET_FUN(__glewUseProgram)(g_program);
	g_currentProgram = g_program;
	glUniform1i(g_uniforms.texture, 0);
	GLEW_GET_FUN(__glewUseProgram)(0);
	g_currentProgram = 0;

#if ENABLE_GL_STATE_CACHE_V2
	g_capBlend   = (glIsEnabled(GL_BLEND)        == GL_TRUE);
	g_capCull    = (glIsEnabled(GL_CULL_FACE)    == GL_TRUE);
	g_capDepth   = (glIsEnabled(GL_DEPTH_TEST)   == GL_TRUE);
	g_capStencil = (glIsEnabled(GL_STENCIL_TEST) == GL_TRUE);
#endif

	g_vertices.reserve(4096);
	g_drawVertices.reserve(6144);
	g_clientVertices.reserve(4096);
	g_pendingVertices.reserve(65536);
	g_streamOffset = 0;
	g_matrixUniformsDirty = true;
	g_stateUniformsDirty = true;
	g_immediateFogVersion = 0;
	g_fogUniformCache.clear();
	g_initialized = true;
	return true;
}

void CoreGLCompat::Shutdown()
{
	FlushPending();
	if (g_vbo != 0) glDeleteBuffers(1, &g_vbo);
	if (g_vao != 0) glDeleteVertexArrays(1, &g_vao);
	if (g_program != 0) glDeleteProgram(g_program);
	g_vbo = 0;
	g_vao = 0;
	g_program = 0;
	g_vboCapacity = 0;
	g_currentProgram = 0;
	g_streamOffset = 0;
	g_pendingVertices.clear();
	g_capabilityState.clear();
#if ENABLE_GL_STATE_CACHE_V2
	g_capBlend = g_capCull = g_capDepth = g_capStencil = false;
#endif
	g_textureBindingKnown = false;
	g_pipelineState = PipelineState();
	g_fogUniformCache.clear();
	g_initialized = false;
}

bool CoreGLCompat::IsInitialized()
{
	return g_initialized;
}

unsigned long long CoreGLCompat::GetFlushPendingCallCount() { return g_flushPendingCallCount; }

unsigned long long CoreGLCompat::GetDrawCallCount() { return g_drawCallCount; }

unsigned long long CoreGLCompat::GetVboReallocationCount() { return g_vboReallocationCount; }

void CoreGLCompat::FlushPending()
{
	if (g_pendingVertices.empty())
	{
#if ENABLE_FLUSH_ORIGIN_TELEMETRY
		g_flushOriginTag = FLUSH_ORIGIN_OTHER;
#endif
		return;
	}

	++g_flushPendingCallCount;
#if ENABLE_FLUSH_ORIGIN_TELEMETRY
	++g_flushOriginCounts[g_flushOriginTag];
	if (g_flushOriginTag == FLUSH_ORIGIN_CAP_OTHER)
		++g_flushCapSubCounts[g_flushCapSubTag];
	g_flushOriginTag = FLUSH_ORIGIN_OTHER;
	g_flushCapSubTag = CAPSUB_OTHER_CAP;
	SampleFlushOrigins();
#endif
	DrawVertexBuffer(g_pendingPrimitive, g_pendingVertices.data(), g_pendingVertices.size());
	g_pendingVertices.clear();
}

void CoreGLCompat::Begin(GLenum mode)
{
	g_insideBegin = true;
	g_primitive = mode;
	g_vertices.clear();
}

void CoreGLCompat::End()
{
	if (!g_insideBegin)
		return;
	g_insideBegin = false;
	const CoreVertex* drawData = NULL;
	size_t drawCount = 0;
	GLenum mode = ConvertPrimitive(drawData, drawCount);
	if (drawData == NULL || drawCount == 0)
		return;

	if (!g_pendingVertices.empty() && g_pendingPrimitive != mode)
		FlushTracked(FLUSH_ORIGIN_END);
	if (g_pendingVertices.empty())
		g_pendingPrimitive = mode;

	g_pendingVertices.insert(g_pendingVertices.end(), drawData, drawData + drawCount);
	if (g_pendingVertices.size() >= 65536)
		FlushTracked(FLUSH_ORIGIN_END);
}

// Etapa 8p-B1b: API aditiva de batch raw com semantics de push_back. Escreve
// triangulos GL_TRIANGLES direto em g_pendingVertices, replicando exatamente o
// conteudo que o caminho glBegin(GL_QUADS)/4x(TexCoord2f+Vertex3fv)/glEnd
// produziria via End(). Um flush intermediario nunca descarta geometria: no
// limite de 65536 vertices faz flush e os push_back continuam na ordem.
// Sem macros: nenhum codigo existente chama estas funcoes.

bool CoreGLCompat::BatchOpen(int nQuads)
{
	if (nQuads < 0)
		return false;
	// Mesmo flush do End(): se o primitivo pendente for diferente, flush antes (FLUSH_ORIGIN_END).
	if (!g_pendingVertices.empty() && g_pendingPrimitive != GL_TRIANGLES)
		FlushTracked(FLUSH_ORIGIN_END);
	// Bloqueia qualquer AppendVertex acidental enquanto o batch esta aberto.
	g_insideBegin = false;
	g_pendingPrimitive = GL_TRIANGLES;
	// So reserva; nenhum vertice e escrito e nenhum resize e feito aqui.
	g_pendingVertices.reserve(g_pendingVertices.size() + (size_t)nQuads * 6);
	return true;
}

void CoreGLCompat::BatchQuad(const float* p0, const float* p1, const float* p2, const float* p3,
	float u0, float v0, float u1, float v1, float u2, float v2, float u3, float v3,
	float cr, float cg, float cb)
{
#if ENABLE_BATCH_QUAD_FAST
	// Mesma permutacao de 6 vertices do ramo GL_QUADS de ConvertPrimitive: 0,1,2,0,2,3,
	// escrita direta sem arrays locais nem loop indexado (mesmo conteudo, mesma ordem).
	// Antes da escrita: no limite de 65536 vertices faz flush (mesma origem do End()).
	// Flush nunca descarta geometria; os 6 vertices seguem na mesma ordem.
	size_t base = g_pendingVertices.size();
	if (base + 6 > 65536)
	{
		FlushTracked(FLUSH_ORIGIN_END);
		base = g_pendingVertices.size();	// [8t-fix] flush limpou o vetor: re-ler
	}
	// Resize unico (BatchOpen ja reservou a capacidade): CoreVertex e POD, o memset do
	// value-init (~216 B) e desprezivel frente a 6 push_back com capacity check;
	// todos os 9 campos de cada vertice sao sobrescritos logo abaixo.
	g_pendingVertices.resize(base + 6);
	CoreVertex* d = &g_pendingVertices[base];
	// v0 = p0
	d[0].position[0] = p0[0];
	d[0].position[1] = p0[1];
	d[0].position[2] = p0[2];
	d[0].color[0] = cr;
	d[0].color[1] = cg;
	d[0].color[2] = cb;
	// O caminho glColor3f preserva o alpha atual (g_color[3]); replica exatamente isso.
	d[0].color[3] = g_color[3];
	d[0].texCoord[0] = u0;
	d[0].texCoord[1] = v0;
	// v1 = p1
	d[1].position[0] = p1[0];
	d[1].position[1] = p1[1];
	d[1].position[2] = p1[2];
	d[1].color[0] = cr;
	d[1].color[1] = cg;
	d[1].color[2] = cb;
	d[1].color[3] = g_color[3];
	d[1].texCoord[0] = u1;
	d[1].texCoord[1] = v1;
	// v2 = p2
	d[2].position[0] = p2[0];
	d[2].position[1] = p2[1];
	d[2].position[2] = p2[2];
	d[2].color[0] = cr;
	d[2].color[1] = cg;
	d[2].color[2] = cb;
	d[2].color[3] = g_color[3];
	d[2].texCoord[0] = u2;
	d[2].texCoord[1] = v2;
	// v3 = p0 (repetido)
	d[3].position[0] = p0[0];
	d[3].position[1] = p0[1];
	d[3].position[2] = p0[2];
	d[3].color[0] = cr;
	d[3].color[1] = cg;
	d[3].color[2] = cb;
	d[3].color[3] = g_color[3];
	d[3].texCoord[0] = u0;
	d[3].texCoord[1] = v0;
	// v4 = p2 (repetido)
	d[4].position[0] = p2[0];
	d[4].position[1] = p2[1];
	d[4].position[2] = p2[2];
	d[4].color[0] = cr;
	d[4].color[1] = cg;
	d[4].color[2] = cb;
	d[4].color[3] = g_color[3];
	d[4].texCoord[0] = u2;
	d[4].texCoord[1] = v2;
	// v5 = p3
	d[5].position[0] = p3[0];
	d[5].position[1] = p3[1];
	d[5].position[2] = p3[2];
	d[5].color[0] = cr;
	d[5].color[1] = cg;
	d[5].color[2] = cb;
	d[5].color[3] = g_color[3];
	d[5].texCoord[0] = u3;
	d[5].texCoord[1] = v3;
#else
	// Mesma permutacao de 6 vertices do ramo GL_QUADS de ConvertPrimitive: 0,1,2,0,2,3.
	static const int order[6] = { 0, 1, 2, 0, 2, 3 };
	const float* pos[4] = { p0, p1, p2, p3 };
	const float uvs[4][2] = { { u0, v0 }, { u1, v1 }, { u2, v2 }, { u3, v3 } };

	// Antes do push: no limite de 65536 vertices faz flush (mesma origem do End()).
	// Flush nunca descarta geometria; os push_back seguem na ordem original.
	if (g_pendingVertices.size() + 6 > 65536)
		FlushTracked(FLUSH_ORIGIN_END);

	for (int i = 0; i < 6; ++i)
	{
		const int k = order[i];
		CoreVertex v;
		v.position[0] = pos[k][0];
		v.position[1] = pos[k][1];
		v.position[2] = pos[k][2];
		v.color[0] = cr;
		v.color[1] = cg;
		v.color[2] = cb;
		// O caminho glColor3f preserva o alpha atual (g_color[3]); replica exatamente isso.
		v.color[3] = g_color[3];
		v.texCoord[0] = uvs[k][0];
		v.texCoord[1] = uvs[k][1];
		g_pendingVertices.push_back(v);
	}
#endif
}

void CoreGLCompat::BatchClose(int usedQuads)
{
	// Sem escrita propria: vertices ja foram push_back'ados por BatchQuad.
	// Mesmo cap do End(): se o lote usou vertices e o buffer atingiu o limite, flush.
	if (usedQuads > 0 && g_pendingVertices.size() >= 65536)
		FlushTracked(FLUSH_ORIGIN_END);
	// g_insideBegin ja fica false (definido em BatchOpen); um End() posterior e no-op.
}

void CoreGLCompat::BatchColor(float* pr, float* pg, float* pb)
{
	// Cor corrente do caminho legacy (a mesma fonte usada pelos vertices de End()).
	// Permite ao call site ler a cor residual de g_color sem replica-la manualmente.
	if (pr) *pr = g_color[0];
	if (pg) *pg = g_color[1];
	if (pb) *pb = g_color[2];
}

void CoreGLCompat::Color3f(GLfloat r, GLfloat g, GLfloat b) { Color4f(r, g, b, g_color[3]); }
void CoreGLCompat::Color3fv(const GLfloat* value) { if (value) Color3f(value[0], value[1], value[2]); }
void CoreGLCompat::Color3ub(GLubyte r, GLubyte g, GLubyte b) { Color3f(r / 255.0f, g / 255.0f, b / 255.0f); }
void CoreGLCompat::Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { g_color[0] = r; g_color[1] = g; g_color[2] = b; g_color[3] = a; }
void CoreGLCompat::Color4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) { Color4f(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f); }
void CoreGLCompat::TexCoord2f(GLfloat u, GLfloat v) { g_texCoord[0] = u; g_texCoord[1] = v; }
void CoreGLCompat::Vertex2f(GLfloat x, GLfloat y) { AppendVertex(x, y, 0.0f); }
void CoreGLCompat::Vertex2i(GLint x, GLint y) { AppendVertex(static_cast<float>(x), static_cast<float>(y), 0.0f); }
void CoreGLCompat::Vertex3f(GLfloat x, GLfloat y, GLfloat z) { AppendVertex(x, y, z); }
void CoreGLCompat::Vertex3fv(const GLfloat* value) { if (value) AppendVertex(value[0], value[1], value[2]); }
void CoreGLCompat::Normal3f(GLfloat, GLfloat, GLfloat) {}

void CoreGLCompat::MatrixMode(GLenum mode) { if (mode == GL_MODELVIEW || mode == GL_PROJECTION) g_matrixMode = mode; }
void CoreGLCompat::LoadIdentity()
{
	const glm::mat4 next(1.0f);
	if (std::memcmp(&next, &CurrentMatrix(), sizeof(glm::mat4)) == 0)
		return;
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	CurrentMatrix() = next;
	MarkMatrixDirty();
}
void CoreGLCompat::PushMatrix() { CurrentMatrixStack().push_back(CurrentMatrix()); }
void CoreGLCompat::PopMatrix()
{
	if (CurrentMatrixStack().empty())
		return;
	const glm::mat4 next = CurrentMatrixStack().back();
	CurrentMatrixStack().pop_back();
	if (std::memcmp(&next, &CurrentMatrix(), sizeof(glm::mat4)) == 0)
		return;
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	CurrentMatrix() = next;
	MarkMatrixDirty();
}
void CoreGLCompat::Translatef(GLfloat x, GLfloat y, GLfloat z)
{
	const glm::mat4 next = glm::translate(CurrentMatrix(), glm::vec3(x, y, z));
	if (std::memcmp(&next, &CurrentMatrix(), sizeof(glm::mat4)) == 0)
		return;
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	CurrentMatrix() = next;
	MarkMatrixDirty();
}
void CoreGLCompat::Rotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z)
{
	const glm::mat4 next = glm::rotate(CurrentMatrix(), glm::radians(angle), glm::vec3(x, y, z));
	if (std::memcmp(&next, &CurrentMatrix(), sizeof(glm::mat4)) == 0)
		return;
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	CurrentMatrix() = next;
	MarkMatrixDirty();
}
void CoreGLCompat::Scalef(GLfloat x, GLfloat y, GLfloat z)
{
	const glm::mat4 next = glm::scale(CurrentMatrix(), glm::vec3(x, y, z));
	if (std::memcmp(&next, &CurrentMatrix(), sizeof(glm::mat4)) == 0)
		return;
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	CurrentMatrix() = next;
	MarkMatrixDirty();
}
void CoreGLCompat::Ortho(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble zNear, GLdouble zFar)
{
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	CurrentMatrix() *= glm::ortho(static_cast<float>(left), static_cast<float>(right), static_cast<float>(bottom),
		static_cast<float>(top), static_cast<float>(zNear), static_cast<float>(zFar));
	MarkMatrixDirty();
}
void CoreGLCompat::Perspective(GLdouble fovY, GLdouble aspect, GLdouble zNear, GLdouble zFar)
{
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	CurrentMatrix() *= glm::perspective(glm::radians(static_cast<float>(fovY)), static_cast<float>(aspect),
		static_cast<float>(zNear), static_cast<float>(zFar));
	MarkMatrixDirty();
}
void CoreGLCompat::Ortho2D(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top) { Ortho(left, right, bottom, top, -1.0, 1.0); }
void CoreGLCompat::GetFloatv(GLenum pname, GLfloat* values)
{
	if (!values) return;
	if (pname == GL_MODELVIEW_MATRIX) memcpy(values, glm::value_ptr(g_modelView), sizeof(float) * 16);
	else if (pname == GL_PROJECTION_MATRIX) memcpy(values, glm::value_ptr(g_projection), sizeof(float) * 16);
	else if (pname == GL_CURRENT_COLOR) memcpy(values, g_color, sizeof(g_color));
	else glGetFloatv(pname, values);
}

void CoreGLCompat::Enable(GLenum capability)
{
	if (capability == GL_TEXTURE_2D)
	{
		if (!g_textureEnabled) { FlushTracked(FLUSH_ORIGIN_CAP_TEX2D); g_textureEnabled = true; MarkStateDirty(); }
	}
	else if (capability == GL_ALPHA_TEST)
	{
		if (!g_alphaTestEnabled) { FlushTracked(FLUSH_ORIGIN_CAP_ALPHA); g_alphaTestEnabled = true; MarkStateDirty(); }
	}
	else if (capability == GL_FOG)
	{
		if (!g_fogEnabled) { FlushTracked(FLUSH_ORIGIN_CAP_FOG); g_fogEnabled = true; MarkFogDirty(); }
	}
	else if (!IsLegacyCapability(capability))
	{
#if ENABLE_GL_STATE_CACHE_V2
		if (capability == GL_BLEND)            { if (g_capBlend) return; else g_capBlend = true; }
		else if (capability == GL_CULL_FACE)   { if (g_capCull) return; else g_capCull = true; }
		else if (capability == GL_DEPTH_TEST)  { if (g_capDepth) return; else g_capDepth = true; }
		else if (capability == GL_STENCIL_TEST){ if (g_capStencil) return; else g_capStencil = true; }
#endif
		std::unordered_map<GLenum, bool>::iterator it = g_capabilityState.find(capability);
		if (it == g_capabilityState.end() || !it->second)
		{
			FlushTrackedCap(capability);
			glEnable(capability);
			g_capabilityState[capability] = true;
		}
	}
}
void CoreGLCompat::Disable(GLenum capability)
{
	if (capability == GL_TEXTURE_2D)
	{
		if (g_textureEnabled) { FlushTracked(FLUSH_ORIGIN_CAP_TEX2D); g_textureEnabled = false; MarkStateDirty(); }
	}
	else if (capability == GL_ALPHA_TEST)
	{
		if (g_alphaTestEnabled) { FlushTracked(FLUSH_ORIGIN_CAP_ALPHA); g_alphaTestEnabled = false; MarkStateDirty(); }
	}
	else if (capability == GL_FOG)
	{
		if (g_fogEnabled) { FlushTracked(FLUSH_ORIGIN_CAP_FOG); g_fogEnabled = false; MarkFogDirty(); }
	}
	else if (!IsLegacyCapability(capability))
	{
#if ENABLE_GL_STATE_CACHE_V2
		if (capability == GL_BLEND)            { if (!g_capBlend) return; else g_capBlend = false; }
		else if (capability == GL_CULL_FACE)   { if (!g_capCull) return; else g_capCull = false; }
		else if (capability == GL_DEPTH_TEST)  { if (!g_capDepth) return; else g_capDepth = false; }
		else if (capability == GL_STENCIL_TEST){ if (!g_capStencil) return; else g_capStencil = false; }
#endif
		std::unordered_map<GLenum, bool>::iterator it = g_capabilityState.find(capability);
		if (it == g_capabilityState.end() || it->second)
		{
			FlushTrackedCap(capability);
			glDisable(capability);
			g_capabilityState[capability] = false;
		}
	}
}
void CoreGLCompat::AlphaFunc(GLenum, GLfloat reference)
{
	if (g_alphaReference != reference)
	{
		FlushTracked(FLUSH_ORIGIN_BLEND);
		g_alphaReference = reference;
		MarkStateDirty();
	}
}
void CoreGLCompat::Fogf(GLenum pname, GLfloat value)
{
	bool changed = false;
	if (pname == GL_FOG_START && g_fogStart != value) { g_fogStart = value; changed = true; }
	else if (pname == GL_FOG_END && g_fogEnd != value) { g_fogEnd = value; changed = true; }
	else if (pname == GL_FOG_DENSITY && g_fogDensity != value) { g_fogDensity = value; changed = true; }
	if (changed) { FlushTracked(FLUSH_ORIGIN_CAP_FOG); MarkFogDirty(); }
}
void CoreGLCompat::Fogfv(GLenum pname, const GLfloat* values)
{
	if (pname == GL_FOG_COLOR && values && memcmp(g_fogColor, values, sizeof(g_fogColor)) != 0)
	{
		FlushTracked(FLUSH_ORIGIN_CAP_FOG);
		memcpy(g_fogColor, values, sizeof(g_fogColor));
		MarkFogDirty();
	}
}
void CoreGLCompat::TexEnvi(GLenum, GLenum pname, GLint value)
{
	if (pname == GL_TEXTURE_ENV_MODE && g_textureEnvironment != value)
	{
		FlushTrackedCapTexEnvi();
		g_textureEnvironment = value;
		MarkStateDirty();
	}
}
void CoreGLCompat::TexEnvf(GLenum, GLenum pname, GLfloat value) { TexEnvi(GL_TEXTURE_ENV, pname, static_cast<GLint>(value)); }
void CoreGLCompat::TexParameteri(GLenum target, GLenum pname, GLint value)
{
	FlushTracked(FLUSH_ORIGIN_TEXTURE);
	if (value == GL_CLAMP) value = GL_CLAMP_TO_EDGE;
	glTexParameteri(target, pname, value);
}
void CoreGLCompat::PolygonMode(GLenum, GLenum mode)
{
	if (!g_pipelineState.polygonModeKnown || g_pipelineState.polygonMode != mode)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glPolygonMode(GL_FRONT_AND_BACK, mode);
		g_pipelineState.polygonMode = mode;
		g_pipelineState.polygonModeKnown = true;
	}
}
void CoreGLCompat::BindTexture(GLenum target, GLuint texture)
{
	if (target != GL_TEXTURE_2D || !g_textureBindingKnown || g_boundTexture2D != texture)
	{
		FlushTracked(FLUSH_ORIGIN_TEXTURE);
		glBindTexture(target, texture);
		if (target == GL_TEXTURE_2D)
		{
			g_boundTexture2D = texture;
			g_textureBindingKnown = true;
		}
	}
}
GLuint CoreGLCompat::GetBoundTexture2D()
{
	return g_textureBindingKnown ? g_boundTexture2D : 0;
}
void CoreGLCompat::DeleteTextures(GLsizei count, const GLuint* textures)
{
	FlushTracked(FLUSH_ORIGIN_TEXTURE);
	glDeleteTextures(count, textures);
	if (g_textureBindingKnown && textures)
	{
		for (GLsizei i = 0; i < count; ++i)
		{
			if (textures[i] == g_boundTexture2D)
			{
				g_boundTexture2D = 0;
				g_textureBindingKnown = false;
				break;
			}
		}
	}
}
void CoreGLCompat::BlendFunc(GLenum source, GLenum destination)
{
	if (!g_pipelineState.blendKnown || g_pipelineState.blendSource != source || g_pipelineState.blendDestination != destination)
	{
		FlushTracked(FLUSH_ORIGIN_BLEND);
		glBlendFunc(source, destination);
		g_pipelineState.blendSource = source;
		g_pipelineState.blendDestination = destination;
		g_pipelineState.blendKnown = true;
	}
}
void CoreGLCompat::DepthMask(GLboolean enabled)
{
	if (!g_pipelineState.depthMaskKnown || g_pipelineState.depthMask != enabled)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glDepthMask(enabled);
		g_pipelineState.depthMask = enabled;
		g_pipelineState.depthMaskKnown = true;
	}
}
void CoreGLCompat::DepthFunc(GLenum function)
{
	if (!g_pipelineState.depthFuncKnown || g_pipelineState.depthFunc != function)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glDepthFunc(function);
		g_pipelineState.depthFunc = function;
		g_pipelineState.depthFuncKnown = true;
	}
}
void CoreGLCompat::FrontFace(GLenum mode)
{
	if (!g_pipelineState.frontFaceKnown || g_pipelineState.frontFace != mode)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glFrontFace(mode);
		g_pipelineState.frontFace = mode;
		g_pipelineState.frontFaceKnown = true;
	}
}
void CoreGLCompat::StencilFunc(GLenum function, GLint reference, GLuint mask)
{
	if (!g_pipelineState.stencilFuncKnown || g_pipelineState.stencilFunction != function ||
		g_pipelineState.stencilReference != reference || g_pipelineState.stencilMask != mask)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glStencilFunc(function, reference, mask);
		g_pipelineState.stencilFunction = function;
		g_pipelineState.stencilReference = reference;
		g_pipelineState.stencilMask = mask;
		g_pipelineState.stencilFuncKnown = true;
	}
}
void CoreGLCompat::StencilOp(GLenum stencilFail, GLenum depthFail, GLenum depthPass)
{
	if (!g_pipelineState.stencilOpKnown || g_pipelineState.stencilFail != stencilFail ||
		g_pipelineState.stencilDepthFail != depthFail || g_pipelineState.stencilDepthPass != depthPass)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glStencilOp(stencilFail, depthFail, depthPass);
		g_pipelineState.stencilFail = stencilFail;
		g_pipelineState.stencilDepthFail = depthFail;
		g_pipelineState.stencilDepthPass = depthPass;
		g_pipelineState.stencilOpKnown = true;
	}
}
void CoreGLCompat::ColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha)
{
	if (!g_pipelineState.colorMaskKnown || g_pipelineState.colorMask[0] != red ||
		g_pipelineState.colorMask[1] != green || g_pipelineState.colorMask[2] != blue ||
		g_pipelineState.colorMask[3] != alpha)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glColorMask(red, green, blue, alpha);
		g_pipelineState.colorMask[0] = red;
		g_pipelineState.colorMask[1] = green;
		g_pipelineState.colorMask[2] = blue;
		g_pipelineState.colorMask[3] = alpha;
		g_pipelineState.colorMaskKnown = true;
	}
}
void CoreGLCompat::LineWidth(GLfloat width)
{
	if (!g_pipelineState.lineWidthKnown || g_pipelineState.lineWidth != width)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glLineWidth(width);
		g_pipelineState.lineWidth = width;
		g_pipelineState.lineWidthKnown = true;
	}
}
void CoreGLCompat::PointSize(GLfloat size)
{
	if (!g_pipelineState.pointSizeKnown || g_pipelineState.pointSize != size)
	{
		FlushTracked(FLUSH_ORIGIN_OTHER);
		glPointSize(size);
		g_pipelineState.pointSize = size;
		g_pipelineState.pointSizeKnown = true;
	}
}
void CoreGLCompat::Viewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
	if (!g_pipelineState.viewportKnown || g_pipelineState.viewport[0] != x || g_pipelineState.viewport[1] != y ||
		g_pipelineState.viewport[2] != width || g_pipelineState.viewport[3] != height)
	{
		FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
		glViewport(x, y, width, height);
		g_pipelineState.viewport[0] = x;
		g_pipelineState.viewport[1] = y;
		g_pipelineState.viewport[2] = width;
		g_pipelineState.viewport[3] = height;
		g_pipelineState.viewportKnown = true;
	}
}
void CoreGLCompat::Clear(GLbitfield mask) { FlushTrackedClear(); glClear(mask); }
void CoreGLCompat::Flush() { FlushPending(); glFlush(); }
void CoreGLCompat::UseProgram(GLuint program)
{
	if (g_currentProgram == program)
		return;
	FlushTracked(FLUSH_ORIGIN_PROGRAM_MATRIX);
	g_currentProgram = program;
	GLEW_GET_FUN(__glewUseProgram)(program);
}
void CoreGLCompat::DrawRangeElements(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type, const void* indices)
{
	FlushTracked(FLUSH_ORIGIN_OTHER);
	GLEW_GET_FUN(__glewDrawRangeElements)(mode, start, end, count, type, indices);
}
void CoreGLCompat::ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels)
{
	FlushTracked(FLUSH_ORIGIN_OTHER);
	glReadPixels(x, y, width, height, format, type, pixels);
}
void CoreGLCompat::TexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height,
	GLint border, GLenum format, GLenum type, const void* pixels)
{
	FlushTracked(FLUSH_ORIGIN_TEXTURE);
	if (internalFormat == 3) internalFormat = GL_RGB8;
	else if (internalFormat == 4) internalFormat = GL_RGBA8;
	glTexImage2D(target, level, internalFormat, width, height, border, format, type, pixels);
}
void CoreGLCompat::TexSubImage2D(GLenum target, GLint level, GLint xOffset, GLint yOffset, GLsizei width, GLsizei height,
	GLenum format, GLenum type, const void* pixels)
{
	FlushTracked(FLUSH_ORIGIN_TEXTURE);
	glTexSubImage2D(target, level, xOffset, yOffset, width, height, format, type, pixels);
}

void CoreGLCompat::PushAttrib(GLbitfield)
{
	FlushTracked(FLUSH_ORIGIN_OTHER);
	AttributeState state;
	state.textureEnabled = g_textureEnabled;
	state.alphaTestEnabled = g_alphaTestEnabled;
	state.fogEnabled = g_fogEnabled;
	state.blendEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
	state.depthTestEnabled = glIsEnabled(GL_DEPTH_TEST) == GL_TRUE;
	state.cullFaceEnabled = glIsEnabled(GL_CULL_FACE) == GL_TRUE;
	state.stencilTestEnabled = glIsEnabled(GL_STENCIL_TEST) == GL_TRUE;
	glGetBooleanv(GL_DEPTH_WRITEMASK, &state.depthMask);
	glGetIntegerv(GL_BLEND_SRC_RGB, &state.blendSource);
	glGetIntegerv(GL_BLEND_DST_RGB, &state.blendDestination);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &state.textureBinding);
	state.textureEnvironment = g_textureEnvironment;
	state.alphaReference = g_alphaReference;
	memcpy(state.color, g_color, sizeof(g_color));
	state.projection = g_projection;
	state.modelView = g_modelView;
	g_attributeStack.push_back(state);
}

void CoreGLCompat::PopAttrib()
{
	if (g_attributeStack.empty())
		return;

	FlushTracked(FLUSH_ORIGIN_OTHER);
	const AttributeState state = g_attributeStack.back();
	g_attributeStack.pop_back();
	g_textureEnabled = state.textureEnabled;
	g_alphaTestEnabled = state.alphaTestEnabled;
	g_fogEnabled = state.fogEnabled;
	g_textureEnvironment = state.textureEnvironment;
	g_alphaReference = state.alphaReference;
	memcpy(g_color, state.color, sizeof(g_color));
	g_projection = state.projection;
	g_modelView = state.modelView;
	MarkMatrixDirty();
	MarkStateDirty();
	MarkFogDirty();
	state.blendEnabled ? Enable(GL_BLEND) : Disable(GL_BLEND);
	state.depthTestEnabled ? Enable(GL_DEPTH_TEST) : Disable(GL_DEPTH_TEST);
	state.cullFaceEnabled ? Enable(GL_CULL_FACE) : Disable(GL_CULL_FACE);
	state.stencilTestEnabled ? Enable(GL_STENCIL_TEST) : Disable(GL_STENCIL_TEST);
	DepthMask(state.depthMask);
	BlendFunc(state.blendSource, state.blendDestination);
	BindTexture(GL_TEXTURE_2D, state.textureBinding);
}

void CoreGLCompat::EnableClientState(GLenum array) { if (array == GL_VERTEX_ARRAY) g_clientVertexArray.enabled = true; }
void CoreGLCompat::DisableClientState(GLenum array) { if (array == GL_VERTEX_ARRAY) g_clientVertexArray.enabled = false; }
void CoreGLCompat::VertexPointer(GLint size, GLenum type, GLsizei stride, const void* pointer)
{
	g_clientVertexArray.size = size;
	g_clientVertexArray.type = type;
	g_clientVertexArray.stride = stride;
	g_clientVertexArray.pointer = static_cast<const unsigned char*>(pointer);
}
void CoreGLCompat::DrawArrays(GLenum mode, GLint first, GLsizei count)
{
	FlushTracked(FLUSH_ORIGIN_OTHER);
	if (!g_clientVertexArray.enabled || !g_clientVertexArray.pointer || g_clientVertexArray.type != GL_FLOAT || count <= 0)
	{
		glDrawArrays(mode, first, count);
		return;
	}

	g_clientVertices.clear();
	g_clientVertices.reserve(count);
	const size_t stride = g_clientVertexArray.stride > 0 ? g_clientVertexArray.stride : g_clientVertexArray.size * sizeof(float);
	for (GLsizei i = 0; i < count; ++i)
	{
		const float* position = reinterpret_cast<const float*>(g_clientVertexArray.pointer + (first + i) * stride);
		CoreVertex vertex;
		vertex.position[0] = position[0];
		vertex.position[1] = position[1];
		vertex.position[2] = g_clientVertexArray.size > 2 ? position[2] : 0.0f;
		memcpy(vertex.color, g_color, sizeof(g_color));
		memcpy(vertex.texCoord, g_texCoord, sizeof(g_texCoord));
		g_clientVertices.push_back(vertex);
	}
	DrawVertexBuffer(mode, g_clientVertices.data(), g_clientVertices.size());
}

void CoreGLCompat::DrawSphere(float radius, int slices, int stacks)
{
	if (radius <= 0.0f || slices < 3 || stacks < 2)
		return;

	const float pi = 3.14159265358979323846f;
	for (int stack = 0; stack < stacks; ++stack)
	{
		const float latitude0 = -0.5f * pi + pi * static_cast<float>(stack) / static_cast<float>(stacks);
		const float latitude1 = -0.5f * pi + pi * static_cast<float>(stack + 1) / static_cast<float>(stacks);
		const float z0 = sinf(latitude0);
		const float zr0 = cosf(latitude0);
		const float z1 = sinf(latitude1);
		const float zr1 = cosf(latitude1);

		Begin(GL_TRIANGLE_STRIP);
		for (int slice = 0; slice <= slices; ++slice)
		{
			const float longitude = 2.0f * pi * static_cast<float>(slice) / static_cast<float>(slices);
			const float x = cosf(longitude);
			const float y = sinf(longitude);
			TexCoord2f(static_cast<float>(slice) / slices, static_cast<float>(stack) / stacks);
			Vertex3f(radius * x * zr0, radius * y * zr0, radius * z0);
			TexCoord2f(static_cast<float>(slice) / slices, static_cast<float>(stack + 1) / stacks);
			Vertex3f(radius * x * zr1, radius * y * zr1, radius * z1);
		}
		End();
	}
}

void CoreGLCompat::ApplyFogUniforms(GLuint program)
{
	if (program == 0)
		return;

	FogUniformState& state = g_fogUniformCache[program];
	if (!state.initialized)
	{
		state.enabled = glGetUniformLocation(program, "uFogEnabled");
		state.color = glGetUniformLocation(program, "uFogColor");
		state.start = glGetUniformLocation(program, "uFogStart");
		state.end = glGetUniformLocation(program, "uFogEnd");
		state.initialized = true;
	}

	if (state.appliedVersion == g_fogVersion)
		return;

	if (state.enabled >= 0) glUniform1i(state.enabled, g_fogEnabled ? 1 : 0);
	if (state.color >= 0) glUniform4fv(state.color, 1, g_fogColor);
	if (state.start >= 0) glUniform1f(state.start, g_fogStart);
	if (state.end >= 0) glUniform1f(state.end, g_fogEnd);
	state.appliedVersion = g_fogVersion;
}
