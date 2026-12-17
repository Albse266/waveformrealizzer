#pragma once
// GLSL sources. Everything targets 410 core so it runs on macOS as well.

namespace wfr
{
namespace shaders
{
// Fullscreen quad vertex shader (matches ffglex::FFGLScreenQuad's layout).
static const char* kQuadVS = R"(#version 410 core
layout( location = 0 ) in vec4 vPosition;
layout( location = 1 ) in vec2 vUV;
out vec2 uv;
void main()
{
	gl_Position = vPosition;
	uv = vUV;
}
)";

// Shared palette helper: Inigo Quilez' cosine palette a + b cos(2pi (c t + d)).
#define WFR_PALETTE_GLSL                                                         \
	"uniform vec3 palA;\n"                                                       \
	"uniform vec3 palB;\n"                                                       \
	"uniform vec3 palC;\n"                                                       \
	"uniform vec3 palD;\n"                                                       \
	"uniform float colorOffset;\n"                                               \
	"uniform float colorSpread;\n"                                               \
	"vec3 palette( float t )\n"                                                  \
	"{\n"                                                                        \
	"	t = t * colorSpread + colorOffset;\n"                                    \
	"	return clamp( palA + palB * cos( 6.28318530718 * ( palC * t + palD ) ), 0.0, 4.0 );\n" \
	"}\n"

// -----------------------------------------------------------------------------
// Feedback: previous frame, transformed (zoom / rotate / warp) and decayed.
// -----------------------------------------------------------------------------
static const char* kFeedbackFS = R"(#version 410 core
uniform sampler2D prevTex;
uniform vec2 resolution;
uniform float decay;
uniform float zoom;
uniform float rotation;
uniform float warp;
uniform float time;
in vec2 uv;
out vec4 fragColor;
void main()
{
	vec2 aspect = vec2( resolution.x / resolution.y, 1.0 );
	vec2 p = ( uv - 0.5 ) * aspect;
	float c = cos( rotation ), s = sin( rotation );
	p = mat2( c, s, -s, c ) * p;
	p /= zoom;
	p += warp * vec2( sin( p.y * 7.0 + time * 1.1 ), cos( p.x * 7.0 - time * 1.3 ) );
	vec2 q = p / aspect + 0.5;
	vec4 col = texture( prevTex, q );
	// fade out what is pulled in from outside the frame
	vec2 edge = smoothstep( vec2( 0.0 ), vec2( 0.01 ), q ) * smoothstep( vec2( 0.0 ), vec2( 0.01 ), 1.0 - q );
	// subtract a small floor so trails reach true black (clean alpha, no haze)
	fragColor = max( col * decay * edge.x * edge.y - vec4( 1.0 / 400.0 ), 0.0 );
}
)";

// -----------------------------------------------------------------------------
// Lines: capsule segments with a soft glow, drawn with GL_MAX blending.
// -----------------------------------------------------------------------------
static const char* kLineVS = R"(#version 410 core
layout( location = 0 ) in vec2 inPos;
layout( location = 1 ) in vec2 inLocal;
layout( location = 2 ) in float inSegLen;
layout( location = 3 ) in float inT;
layout( location = 4 ) in float inIntensity;
uniform float aspect;
uniform float rotation;
out vec2 local;
flat out float segLen;
out float t;
out float intensity;
void main()
{
	float c = cos( rotation ), s = sin( rotation );
	vec2 p = mat2( c, s, -s, c ) * inPos;
	gl_Position = vec4( p.x / aspect, p.y, 0.0, 1.0 );
	local = inLocal;
	segLen = inSegLen;
	t = inT;
	intensity = inIntensity;
}
)";

static const char* kLineFS = "#version 410 core\n" WFR_PALETTE_GLSL R"(
uniform float brightness;
uniform float glow;
in vec2 local;
flat in float segLen;
in float t;
in float intensity;
out vec4 fragColor;
void main()
{
	// distance to the segment [0, segLen] x {0}, measured in half widths
	float dx = max( 0.0, max( -local.x, local.x - segLen ) );
	float d = length( vec2( dx, local.y ) );
	float core = 1.0 - smoothstep( 0.55, 1.0, d );
	float halo = exp( -d * 1.6 ) * glow;
	float a = ( core + halo ) * intensity * brightness;
	vec3 col = palette( t ) * a + vec3( core * core * 0.25 * intensity * brightness );
	fragColor = vec4( col, a );
}
)";

// -----------------------------------------------------------------------------
// Fields: per pixel mathematical models.
// -----------------------------------------------------------------------------
static const char* kFieldFS = "#version 410 core\n" WFR_PALETTE_GLSL R"(
uniform sampler2D audioTex; // rows: 0 = spectrum L, 1 = spectrum R, 2 = wave L, 3 = wave R
uniform vec2 resolution;
uniform int mode;
uniform float modelA;
uniform float modelB;
uniform float modelC;
uniform float reactivity;
uniform float scale;
uniform float phase;
uniform float rotation;
uniform float brightness;
uniform float bass;
uniform float mid;
uniform float treble;
uniform float volume;
uniform float beat;
uniform float specCentroid;
uniform vec4 peaks;
uniform int channelMode; // 0 stereo, 1 mono, 2 left, 3 right
in vec2 uv;
out vec4 fragColor;

const float PI = 3.14159265359;

float spectrum( int side, float u )
{
	float l = texture( audioTex, vec2( u, 0.125 ) ).r;
	float r = texture( audioTex, vec2( u, 0.375 ) ).r;
	if( channelMode == 1 ) return 0.5 * ( l + r );
	if( channelMode == 2 ) return l;
	if( channelMode == 3 ) return r;
	return side == 0 ? l : r;
}

float wave( int side, float u )
{
	float l = texture( audioTex, vec2( u, 0.625 ) ).r;
	float r = texture( audioTex, vec2( u, 0.875 ) ).r;
	if( channelMode == 1 ) return 0.5 * ( l + r );
	if( channelMode == 2 ) return l;
	if( channelMode == 3 ) return r;
	return side == 0 ? l : r;
}

// Chladni plate: standing wave on a square plate, nodal lines glow.
//   f(x,y) = cos(n pi x) cos(m pi y) - k cos(m pi x) cos(n pi y)
vec4 chladni( vec2 p )
{
	float n = modelA + reactivity * peaks.x * 3.0;
	float m = modelB + reactivity * peaks.y * 3.0;
	float k = cos( phase * 0.35 );
	p *= 1.0 + 0.04 * reactivity * wave( 0, fract( length( p ) ) );
	float f = cos( n * PI * p.x ) * cos( m * PI * p.y ) - k * cos( m * PI * p.x ) * cos( n * PI * p.y );
	float g = cos( n * PI * p.y ) * cos( m * PI * p.x ) - k * cos( m * PI * p.y ) * cos( n * PI * p.x );
	float w = mix( 0.25, 0.015, modelC ) * ( 1.0 + reactivity * beat * 0.8 );
	float lineA = 1.0 - smoothstep( 0.0, w, abs( f ) );
	float lineB = 1.0 - smoothstep( 0.0, w, abs( g ) );
	float energy = 0.35 + 0.65 * clamp( volume * reactivity + 0.3, 0.0, 1.0 );
	float intensity = ( lineA + 0.35 * lineB * treble * reactivity ) * energy;
	vec3 col = palette( f * 0.25 + length( p ) * 0.35 + specCentroid );
	return vec4( col * intensity, intensity );
}

// Julia set z -> z^2 + c with c on a circle; audio swings the angle and radius.
vec4 julia( vec2 p )
{
	float ang = modelA + phase * 0.05 + reactivity * bass * 0.35;
	float rad = modelB + reactivity * beat * 0.015 + reactivity * mid * 0.02;
	vec2 c = rad * vec2( cos( ang ), sin( ang ) );
	vec2 z = p * 1.35;
	int maxIter = int( modelC );
	float it = 0.0;
	float r2 = 0.0;
	for( int i = 0; i < 400; ++i )
	{
		if( i >= maxIter ) break;
		z = vec2( z.x * z.x - z.y * z.y, 2.0 * z.x * z.y ) + c;
		r2 = dot( z, z );
		if( r2 > 256.0 ) break;
		it += 1.0;
	}
	if( it >= float( maxIter ) )
	{
		// interior: faint, modulated by treble
		float v = 0.08 + 0.25 * treble * reactivity;
		return vec4( palette( 0.5 + 0.2 * length( z ) ) * v, v );
	}
	float mu = it - log2( log2( r2 ) ) + 4.0; // smooth iteration count
	float u = mu / float( maxIter );
	float s = spectrum( 0, clamp( u * 1.5, 0.0, 1.0 ) );
	float intensity = pow( clamp( u * 3.0, 0.0, 1.0 ), 1.6 ) * ( 0.6 + 0.8 * s * reactivity );
	return vec4( palette( u * 2.0 + specCentroid ) * intensity, intensity );
}

// Wave interference: point sources on a circle, each driven by one slice of
// the spectrum. Intensity is the squared superposition.
vec4 interference( vec2 p )
{
	int sources = int( modelA );
	float k = 2.0 * PI / modelB;
	float sum = 0.0;
	float total = 0.0;
	for( int i = 0; i < 16; ++i )
	{
		if( i >= sources ) break;
		float fi = float( i ) / float( max( sources, 1 ) );
		float a = fi * 2.0 * PI + phase * 0.1;
		vec2 s = modelC * vec2( cos( a ), sin( a ) );
		float amp = 0.25 + reactivity * spectrum( i % 2, fract( fi + 0.03 ) ) * 1.5;
		float d = length( p - s );
		sum += amp * sin( k * d - phase * ( 2.0 + float( i % 3 ) ) ) / ( 1.0 + d * 0.5 );
		total += amp;
	}
	sum /= max( total, 1e-3 ) * 0.5;
	float intensity = clamp( sum * sum, 0.0, 2.0 ) * ( 0.5 + 0.5 * volume * reactivity + 0.3 * beat * reactivity );
	return vec4( palette( sum * 0.3 + length( p ) * 0.2 ) * intensity, intensity );
}

void main()
{
	vec2 p = ( uv - 0.5 ) * 2.0;
	p.x *= resolution.x / resolution.y;
	float c = cos( rotation ), s = sin( rotation );
	p = mat2( c, -s, s, c ) * p;
	p /= max( scale, 1e-3 );
	vec4 col;
	if( mode == 5 ) col = chladni( p * 0.75 );
	else if( mode == 6 ) col = julia( p );
	else col = interference( p );
	fragColor = col * brightness;
}
)";

// -----------------------------------------------------------------------------
// Output: kaleidoscope symmetry, tone mapping, saturation and beat flash.
// -----------------------------------------------------------------------------
static const char* kOutputFS = R"(#version 410 core
uniform sampler2D srcTex;
uniform vec2 resolution;
uniform int symmetry;
uniform float exposure;
uniform float saturation;
uniform float flash;
uniform bool transparent;
in vec2 uv;
out vec4 fragColor;
void main()
{
	vec2 aspect = vec2( resolution.x / resolution.y, 1.0 );
	vec2 q = uv;
	if( symmetry > 1 )
	{
		vec2 p = ( uv - 0.5 ) * aspect;
		float seg = 6.28318530718 / float( symmetry );
		float a = atan( p.y, p.x ) + 1.5707963;
		a = mod( a, seg );
		a = abs( a - seg * 0.5 );
		a += 1.5707963 - seg * 0.5;
		p = length( p ) * vec2( cos( a ), sin( a ) );
		q = p / aspect + 0.5;
	}
	vec3 col = texture( srcTex, q ).rgb;
	col = vec3( 1.0 ) - exp( -col * exposure ); // soft tone map, keeps highlights
	float luma = dot( col, vec3( 0.2126, 0.7152, 0.0722 ) );
	col = max( mix( vec3( luma ), col, saturation ), 0.0 );
	// the flash lifts the background only when opaque, so keyed output stays clean
	col += flash * ( ( transparent ? 0.0 : 0.15 ) + 0.85 * col );
	col = clamp( col, 0.0, 1.0 );
	float alpha = transparent ? clamp( max( col.r, max( col.g, col.b ) ) * 1.5, 0.0, 1.0 ) : 1.0;
	fragColor = vec4( col, alpha );
}
)";
}// namespace shaders
}// namespace wfr
