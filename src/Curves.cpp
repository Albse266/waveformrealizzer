#include "Curves.h"
#include <algorithm>
#include <cmath>

namespace wfr
{
namespace
{
constexpr float kPi  = 3.14159265358979323846f;
constexpr float kTau = 2.0f * kPi;
constexpr int N      = AudioFrame::kWaveLen;

struct Channels
{
	float l[ N ];
	float r[ N ];
	bool stereo;
};

void SelectChannels( const AudioFrame& audio, ChannelMode mode, Channels& ch )
{
	for( int i = 0; i < N; ++i )
	{
		float L = audio.wave[ 0 ][ i ], R = audio.wave[ 1 ][ i ];
		switch( mode )
		{
		case ChannelMode::Stereo: ch.l[ i ] = L, ch.r[ i ] = R; break;
		case ChannelMode::MonoMix: ch.l[ i ] = ch.r[ i ] = 0.5f * ( L + R ); break;
		case ChannelMode::Left: ch.l[ i ] = ch.r[ i ] = L; break;
		case ChannelMode::Right: ch.l[ i ] = ch.r[ i ] = R; break;
		}
	}
	ch.stereo = mode == ChannelMode::Stereo;
}

// Spectrum lookup with linear interpolation, u in [0,1].
float Spec( const AudioFrame& audio, int channel, float u )
{
	u        = std::max( 0.0f, std::min( u, 1.0f ) ) * ( AudioFrame::kBins - 1 );
	int i0   = (int)u;
	int i1   = std::min( i0 + 1, AudioFrame::kBins - 1 );
	float t  = u - i0;
	return audio.spectrum[ channel ][ i0 ] * ( 1.0f - t ) + audio.spectrum[ channel ][ i1 ] * t;
}

float SpecFor( const AudioFrame& audio, ChannelMode mode, int side, float u )
{
	switch( mode )
	{
	case ChannelMode::Stereo: return Spec( audio, side, u );
	case ChannelMode::MonoMix: return 0.5f * ( Spec( audio, 0, u ) + Spec( audio, 1, u ) );
	case ChannelMode::Left: return Spec( audio, 0, u );
	case ChannelMode::Right: return Spec( audio, 1, u );
	}
	return 0.0f;
}

// Phosphor style brightness: fast moving beam segments are dimmer.
void ApplyBeamIntensity( Polyline& line, float strength )
{
	for( size_t i = 0; i < line.size(); ++i )
	{
		size_t j  = i + 1 < line.size() ? i + 1 : i - ( i > 0 ? 1 : 0 );
		float dx  = line[ j ].x - line[ i ].x;
		float dy  = line[ j ].y - line[ i ].y;
		float len = std::sqrt( dx * dx + dy * dy );
		line[ i ].intensity *= 1.0f / ( 1.0f + strength * len * 40.0f );
	}
}

void Rotate( float& x, float& y, float a )
{
	float c = std::cos( a ), s = std::sin( a );
	float nx = x * c - y * s;
	y        = x * s + y * c;
	x        = nx;
}

// ---------------------------------------------------------------------------------
// Oscilloscope: classic y(t) traces. A = time window, B = amplitude, C = trace spread
// ---------------------------------------------------------------------------------
void Oscilloscope( const AudioFrame& audio, const CurveParams& p, std::vector< Polyline >& out )
{
	Channels ch;
	SelectChannels( audio, p.channels, ch );
	int window = std::max( 16, std::min( N, (int)( p.a * N ) ) );

	// Trigger on a rising zero crossing of the mono signal so periodic sounds stand still.
	int trigger = 0;
	for( int i = 1; i < N - window; ++i )
	{
		float m0 = ch.l[ i - 1 ] + ch.r[ i - 1 ];
		float m1 = ch.l[ i ] + ch.r[ i ];
		if( m0 < 0.0f && m1 >= 0.0f )
		{
			trigger = i;
			break;
		}
	}

	float halfW  = p.aspect * 0.95f * p.scale;
	int traces   = ch.stereo ? 2 : 1;
	float spread = p.c;
	for( int c = 0; c < traces; ++c )
	{
		const float* src = c == 0 ? ch.l : ch.r;
		float offset     = traces == 2 ? ( c == 0 ? 0.5f : -0.5f ) * spread : 0.0f;
		Polyline line;
		line.reserve( window );
		for( int i = 0; i < window; ++i )
		{
			float u = (float)i / ( window - 1 );
			float x = ( u * 2.0f - 1.0f ) * halfW;
			float y = offset + src[ trigger + i ] * p.b * p.scale * ( traces == 2 ? 0.5f : 0.8f );
			line.push_back( { x, y, u, 1.0f } );
		}
		out.push_back( std::move( line ) );
	}
}

// ---------------------------------------------------------------------------------
// Phase space: stereo -> Lissajous / goniometer (x = L, y = R).
// Mono -> time delay embedding (x = s(t), y = s(t + tau)), a Takens style attractor.
// A = delay tau (samples, mono), B = amplitude, C = rotation
// ---------------------------------------------------------------------------------
void PhaseSpace( const AudioFrame& audio, const CurveParams& p, std::vector< Polyline >& out )
{
	Channels ch;
	SelectChannels( audio, p.channels, ch );
	int tau     = ch.stereo ? 0 : std::max( 1, std::min( (int)p.a, N / 2 ) );
	int count   = N - tau;
	float amp   = p.b * p.scale * 0.9f;
	float angle = p.c * kPi * 0.5f + p.phase * 0.1f;

	Polyline line;
	line.reserve( count );
	for( int i = 0; i < count; ++i )
	{
		float x = ch.l[ i ];
		float y = ch.stereo ? ch.r[ i ] : ch.l[ i + tau ];
		x *= amp;
		y *= amp;
		Rotate( x, y, angle );
		line.push_back( { x, y, (float)i / ( count - 1 ), 1.0f } );
	}
	ApplyBeamIntensity( line, 1.0f );
	out.push_back( std::move( line ) );
}

// ---------------------------------------------------------------------------------
// Polar spectrum: r(theta) = base + spike * S(theta) + ripple * w(theta)
// Left channel on the left half, right channel on the right half (mirrored, so
// low frequencies sit at the top). A = base radius, B = spike length, C = ripple
// ---------------------------------------------------------------------------------
void PolarSpectrum( const AudioFrame& audio, const CurveParams& p, std::vector< Polyline >& out )
{
	const int count = 720;
	float base      = p.a * p.scale;
	float spike     = p.b * p.scale * ( 1.0f + 0.6f * p.reactivity * audio.beat );
	float ripple    = p.c * 0.25f * p.scale;
	float rot       = p.phase * 0.2f;

	for( int ring = 0; ring < 2; ++ring )
	{
		float ringScale = ring == 0 ? 1.0f : 0.55f;
		Polyline line;
		line.reserve( count + 1 );
		for( int i = 0; i <= count; ++i )
		{
			float u     = (float)( i % count ) / count;// 0..1 around the circle
			float theta = u * kTau;
			int side    = u < 0.5f ? 1 : 0;           // right half first, then left
			float f     = u < 0.5f ? u * 2.0f : ( 1.0f - u ) * 2.0f;// 0 at top, 1 at bottom
			float s     = SpecFor( audio, p.channels, side, f );
			int wi      = (int)( f * ( N - 1 ) );
			float w     = audio.wave[ side ][ wi ];
			float r     = ( base + spike * s * s + ripple * w ) * ringScale;
			if( ring == 1 )
				r = base * ringScale - spike * 0.35f * s * s;
			float x     = std::sin( theta ) * r;
			float y     = std::cos( theta ) * r;
			Rotate( x, y, rot * ( ring == 0 ? 1.0f : -1.0f ) );
			line.push_back( { x, y, f, ring == 0 ? 1.0f : 0.55f } );
		}
		out.push_back( std::move( line ) );
	}
}

// ---------------------------------------------------------------------------------
// Harmonograph: two damped pendulums per axis.
//   x(t) = e^{-dt} [sin(f1 t + p1) + sin(f3 t + p3)] / 2
//   y(t) = e^{-dt} [sin(f2 t + p2) + sin(f4 t + p4)] / 2
// A = frequency ratio f2/f1, B = damping, C = detune. Audio bends phases and
// frequencies so the figure breathes with the music.
// ---------------------------------------------------------------------------------
void Harmonograph( const AudioFrame& audio, const CurveParams& p, std::vector< Polyline >& out )
{
	const int count = 3000;
	float ratio     = p.a + p.reactivity * 0.08f * ( audio.peakPos[ 0 ] - 0.5f );
	float damping   = 0.002f + p.b * 0.03f;
	float detune    = p.c * ( 1.0f + p.reactivity * audio.centroid );
	float f1 = 1.0f, f2 = ratio, f3 = 1.0f + detune, f4 = ratio - detune * 0.5f;
	float ph  = p.phase;
	float p1  = ph * 0.31f + p.reactivity * audio.bass * 1.2f;
	float p2  = ph * 0.17f;
	float p3  = ph * 0.53f + p.reactivity * audio.mid * 1.5f;
	float p4  = ph * 0.11f + p.reactivity * audio.treble * 2.0f;
	float amp = p.scale * 0.85f * ( 0.75f + 0.35f * p.reactivity * audio.volume );
	float tMax = kTau * 40.0f;

	Polyline line;
	line.reserve( count );
	for( int i = 0; i < count; ++i )
	{
		float u     = (float)i / ( count - 1 );
		float t     = u * tMax;
		float decay = std::exp( -damping * t );
		float x     = decay * 0.5f * ( std::sin( f1 * t + p1 ) + std::sin( f3 * t + p3 ) );
		float y     = decay * 0.5f * ( std::sin( f2 * t + p2 ) + std::sin( f4 * t + p4 ) );
		line.push_back( { x * amp * p.aspect * 0.75f, y * amp, u, 0.35f + 0.65f * decay } );
	}
	out.push_back( std::move( line ) );
}

// ---------------------------------------------------------------------------------
// Superformula (Gielis):  r(phi) = ( |cos(m phi / 4)|^n2 + |sin(m phi / 4)|^n3 )^(-1/n1)
// A = symmetry m, B = exponent shape (morph from spiky to round), C = layers.
// Bass pinches n1, mids/treble drive n2/n3, waveform ripples the outline.
// ---------------------------------------------------------------------------------
void Superformula( const AudioFrame& audio, const CurveParams& p, std::vector< Polyline >& out )
{
	const int count = 900;
	int layers      = std::max( 1, std::min( 16, (int)std::lround( p.c ) ) );
	float m         = std::round( p.a );
	float shape     = p.b;
	float rx        = p.reactivity;

	for( int k = 0; k < layers; ++k )
	{
		float layerU = layers > 1 ? (float)k / ( layers - 1 ) : 0.0f;
		float n1     = ( 0.25f + shape * 6.0f ) * ( 1.0f - 0.55f * rx * audio.bass ) + 0.05f;
		float n2     = ( 0.3f + shape * 4.0f ) + rx * audio.mid * 3.0f + layerU * 0.8f;
		float n3     = ( 0.3f + shape * 4.0f ) + rx * audio.treble * 3.0f + layerU * 0.4f;
		float scaleK = p.scale * ( 1.0f - 0.8f * layerU ) * ( 0.85f + 0.25f * rx * audio.beat );
		float rot    = p.phase * 0.15f * ( k % 2 == 0 ? 1.0f : -1.0f ) + layerU * 0.6f;

		// First pass: evaluate radii and find the maximum for normalisation.
		static thread_local std::vector< float > radii;
		radii.resize( count + 1 );
		float rMax = 1e-6f;
		for( int i = 0; i <= count; ++i )
		{
			float phi = (float)( i % count ) / count * kTau;
			float a   = std::pow( std::fabs( std::cos( m * phi * 0.25f ) ), n2 );
			float b   = std::pow( std::fabs( std::sin( m * phi * 0.25f ) ), n3 );
			float r   = std::pow( a + b + 1e-6f, -1.0f / n1 );
			r         = std::min( r, 50.0f );
			radii[ i ] = r;
			rMax       = std::max( rMax, r );
		}
		Polyline line;
		line.reserve( count + 1 );
		for( int i = 0; i <= count; ++i )
		{
			float u   = (float)( i % count ) / count;
			float phi = u * kTau;
			float w   = audio.wave[ ( k % 2 ) ][ ( i % count ) * ( N - 1 ) / count ];
			float r   = radii[ i ] / rMax * 0.9f * scaleK * ( 1.0f + 0.12f * rx * w );
			float x   = std::cos( phi ) * r;
			float y   = std::sin( phi ) * r;
			Rotate( x, y, rot );
			line.push_back( { x, y, std::fmod( u + layerU * 0.5f, 1.0f ), 1.0f - 0.4f * layerU } );
		}
		out.push_back( std::move( line ) );
	}
}
}// namespace

void GenerateCurves( Mode mode, const AudioFrame& audio, const CurveParams& params, std::vector< Polyline >& out )
{
	out.clear();
	switch( mode )
	{
	case Mode::Oscilloscope: Oscilloscope( audio, params, out ); break;
	case Mode::PhaseSpace: PhaseSpace( audio, params, out ); break;
	case Mode::PolarSpectrum: PolarSpectrum( audio, params, out ); break;
	case Mode::Harmonograph: Harmonograph( audio, params, out ); break;
	case Mode::Superformula: Superformula( audio, params, out ); break;
	default: break;
	}
}

void BuildLineMesh( const std::vector< Polyline >& lines, float halfWidth, float extent, std::vector< LineVertex >& out )
{
	out.clear();
	halfWidth = std::max( halfWidth, 1e-5f );
	for( const Polyline& line : lines )
	{
		for( size_t i = 0; i + 1 < line.size(); ++i )
		{
			const CurvePoint& a = line[ i ];
			const CurvePoint& b = line[ i + 1 ];
			float dx            = b.x - a.x;
			float dy            = b.y - a.y;
			float len           = std::sqrt( dx * dx + dy * dy );
			float ux, uy;
			if( len < 1e-7f )
				ux = 1.0f, uy = 0.0f;
			else
				ux = dx / len, uy = dy / len;
			float nx = -uy, ny = ux;
			float L  = len / halfWidth;// segment length in half widths

			// Corners: start/end extended by the glow extent along the segment.
			struct C
			{
				float along, across;
			} corners[ 4 ] = { { -extent, -extent }, { L + extent, -extent }, { L + extent, extent }, { -extent, extent } };
			LineVertex v[ 4 ];
			for( int c = 0; c < 4; ++c )
			{
				float al = corners[ c ].along * halfWidth;
				float ac = corners[ c ].across * halfWidth;
				v[ c ].x         = a.x + ux * al + nx * ac;
				v[ c ].y         = a.y + uy * al + ny * ac;
				v[ c ].lx        = corners[ c ].along;
				v[ c ].ly        = corners[ c ].across;
				v[ c ].segLen    = L;
				bool atEnd       = c == 1 || c == 2;
				v[ c ].t         = atEnd ? b.t : a.t;
				v[ c ].intensity = atEnd ? b.intensity : a.intensity;
			}
			out.push_back( v[ 0 ] );
			out.push_back( v[ 1 ] );
			out.push_back( v[ 2 ] );
			out.push_back( v[ 0 ] );
			out.push_back( v[ 2 ] );
			out.push_back( v[ 3 ] );
		}
	}
}
}// namespace wfr
