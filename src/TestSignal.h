#pragma once
// Built in stereo test signal (120 BPM kick, bass, panned chord, hats) so the
// plugin can be previewed and tuned without any audio routed to it.
#include <cmath>
#include <cstdint>

namespace wfr
{
class TestSignal
{
public:
	static constexpr int kSampleRate = 48000;

	// Writes the `n` samples that end at absolute time `endTime` (seconds).
	void Generate( float* left, float* right, int n, double endTime ) const
	{
		for( int i = 0; i < n; ++i )
		{
			double t = endTime - (double)( n - 1 - i ) / kSampleRate;
			Sample( t, left[ i ], right[ i ] );
		}
	}

	static void Sample( double t, float& l, float& r )
	{
		const double kTau = 6.283185307179586;
		const double beat = 0.5;// 120 BPM
		double tb         = std::fmod( t, beat );
		int beatIndex     = (int)std::floor( t / beat );

		// Kick: exponential pitch sweep 140 Hz -> 45 Hz.
		double kickPhase = kTau * ( 45.0 * tb + ( 95.0 / 30.0 ) * ( 1.0 - std::exp( -30.0 * tb ) ) );
		double kick      = std::sin( kickPhase ) * std::exp( -tb * 9.0 );

		// Bass: two notes per bar, soft square.
		double bassFreq = ( ( beatIndex / 2 ) % 2 == 0 ) ? 55.0 : 73.42;
		double bass     = std::tanh( 2.5 * std::sin( kTau * bassFreq * t ) ) * 0.25 * ( 0.6 + 0.4 * std::exp( -tb * 4.0 ) );

		// Chord: A minor triad, slowly panning, right channel slightly detuned
		// so the stereo image (and Lissajous figures) rotate.
		double pan = 0.5 + 0.45 * std::sin( t * 0.4 );
		double cl = 0.0, cr = 0.0;
		const double notes[ 3 ] = { 220.0, 261.63, 329.63 };
		for( double f : notes )
		{
			cl += std::sin( kTau * f * t );
			cr += std::sin( kTau * f * 1.003 * t + 0.7 );
		}
		cl *= 0.07 * ( 1.0 - pan ) * 2.0;
		cr *= 0.07 * pan * 2.0;

		// Hats: hashed noise bursts on the off beats.
		double th  = std::fmod( t + beat * 0.5, beat );
		uint32_t h = (uint32_t)( t * kSampleRate ) * 2654435761u;
		h ^= h >> 13;
		h *= 0x5bd1e995u;
		h ^= h >> 15;
		double noise = ( ( h & 0xffff ) / 32768.0 - 1.0 );
		double hat   = noise * std::exp( -th * 40.0 ) * 0.18;

		l = (float)( kick * 0.55 + bass * 1.1 + cl + hat * 0.4 );
		r = (float)( kick * 0.55 + bass * 0.8 + cr + hat * 1.0 );
	}
};
}// namespace wfr
