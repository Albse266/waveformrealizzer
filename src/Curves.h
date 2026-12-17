#pragma once
// CPU side generators for the line based visual models plus the polyline ->
// triangle mesh expansion used to draw thick, glowing lines in core profile GL.
// No OpenGL dependencies so this can be unit tested.
#include <vector>
#include "AudioAnalyzer.h"

namespace wfr
{
enum class Mode : int
{
	Oscilloscope = 0,
	PhaseSpace,
	PolarSpectrum,
	Harmonograph,
	Superformula,
	Chladni,
	Julia,
	Interference,
	Count
};

inline bool IsCurveMode( Mode m )
{
	return m <= Mode::Superformula;
}

enum class ChannelMode : int
{
	Stereo = 0,
	MonoMix,
	Left,
	Right,
};

struct CurveParams
{
	float a = 0.5f, b = 0.5f, c = 0.5f;// model parameters (already in their real ranges)
	float reactivity = 1.0f;
	float scale      = 1.0f;
	float phase      = 0.0f;// accumulated animation phase (speed integrated over time)
	float aspect     = 16.0f / 9.0f;
	ChannelMode channels = ChannelMode::Stereo;
};

struct CurvePoint
{
	float x, y;     // y in [-1,1], x in [-aspect, aspect]
	float t;        // 0..1 position along the curve (drives the palette)
	float intensity;// brightness multiplier
};

using Polyline = std::vector< CurvePoint >;

// Fills `out` with the polylines for `mode`. Field modes produce nothing.
void GenerateCurves( Mode mode, const AudioFrame& audio, const CurveParams& params, std::vector< Polyline >& out );

// Vertex layout for the line shader: 7 floats per vertex.
struct LineVertex
{
	float x, y;          // position in curve space
	float lx, ly;        // local coords around the segment, in units of the line half width
	float segLen;        // segment length in half widths
	float t, intensity;
};

// Expands polylines into capsule quads (two triangles per segment).
// halfWidth is in curve units; `extent` is how many half widths of glow to keep.
void BuildLineMesh( const std::vector< Polyline >& lines, float halfWidth, float extent, std::vector< LineVertex >& out );
}// namespace wfr
