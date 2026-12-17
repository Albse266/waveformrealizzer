#include "AudioAnalyzer.h"
#include <algorithm>
#include <cmath>

namespace wfr
{
namespace
{
constexpr float kPi       = 3.14159265358979323846f;
constexpr float kMinFreq  = 30.0f;
constexpr float kMaxFreq  = 16000.0f;
constexpr float kBassEnd  = 0.34f;// ~250 Hz on the log axis
constexpr float kMidEnd   = 0.78f;// ~4 kHz on the log axis
constexpr float kFluxEnd  = 0.55f;// onset detection looks at bass + low mids

inline float Clamp01( float v )
{
	return v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v );
}

// Smooth saturating curve so gain can be pushed without hard clipping.
inline float SoftClip( float v )
{
	return std::tanh( v );
}
}// namespace

AudioAnalyzer::AudioAnalyzer() :
	fft( kFFTSize ),
	scratch( kFFTSize ),
	window( kFFTSize )
{
	for( int i = 0; i < kFFTSize; ++i )
		window[ i ] = 0.5f - 0.5f * std::cos( 2.0f * kPi * i / ( kFFTSize - 1 ) );// Hann
}

float AudioAnalyzer::Smooth( float current, float target, float dt, bool fast ) const
{
	// Frame rate independent one-pole filter. Rising values (attack) react faster
	// than falling ones (release), which reads better visually.
	float s = smoothing;
	if( target > current || fast )
		s *= 0.35f;
	float coef = std::pow( std::max( 0.0f, std::min( s, 0.995f ) ), dt * 60.0f );
	return target + ( current - target ) * coef;
}

void AudioAnalyzer::ComputeSpectrum( const float* samples, float* outRaw, int sampleRate )
{
	float windowSum = 0.0f;
	for( int i = 0; i < kFFTSize; ++i )
	{
		scratch[ i ] = std::complex< float >( samples[ i ] * window[ i ] * gain, 0.0f );
		windowSum += window[ i ];
	}
	fft.Forward( scratch );

	const float norm   = 2.0f / windowSum;
	const float sr     = (float)std::max( sampleRate, 8000 );
	const float hiFreq = std::min( kMaxFreq, sr * 0.5f );
	const float ratio  = hiFreq / kMinFreq;
	const int half     = kFFTSize / 2;

	auto magAt = [ & ]( int k ) { return std::abs( scratch[ std::max( 1, std::min( k, half - 1 ) ) ] ) * norm; };

	for( int b = 0; b < AudioFrame::kBins; ++b )
	{
		float pos   = (float)b / ( AudioFrame::kBins - 1 );
		float f     = kMinFreq * std::pow( ratio, pos );
		float fLo   = kMinFreq * std::pow( ratio, pos - 0.5f / AudioFrame::kBins );
		float fHi   = kMinFreq * std::pow( ratio, pos + 0.5f / AudioFrame::kBins );
		float kF    = f * kFFTSize / sr;
		int kLo     = (int)std::floor( fLo * kFFTSize / sr );
		int kHi     = (int)std::ceil( fHi * kFFTSize / sr );
		float mag;
		if( kHi - kLo <= 1 )
		{
			// Band narrower than an FFT bin: interpolate.
			int k0  = (int)std::floor( kF );
			float t = kF - k0;
			mag     = magAt( k0 ) * ( 1.0f - t ) + magAt( k0 + 1 ) * t;
		}
		else
		{
			mag = 0.0f;
			for( int k = kLo; k <= kHi; ++k )
				mag = std::max( mag, magAt( k ) );
		}
		// dB with a +3 dB/octave tilt so typical (pink-ish) music looks balanced.
		float db      = 20.0f * std::log10( mag + 1e-9f ) + 3.0f * std::log2( f / 1000.0f );
		outRaw[ b ]   = Clamp01( ( db + 70.0f ) / 62.0f );
	}
}

void AudioAnalyzer::ProcessSamples( const float* left, const float* right, int sampleRate, bool stereo, float dt )
{
	float raw[ 2 ][ AudioFrame::kBins ];
	ComputeSpectrum( left, raw[ 0 ], sampleRate );
	if( stereo && right != left )
		ComputeSpectrum( right, raw[ 1 ], sampleRate );
	else
		std::copy( raw[ 0 ], raw[ 0 ] + AudioFrame::kBins, raw[ 1 ] );

	// Waveforms: the newest kWaveLen samples, decimated x2 so roughly 20 ms are visible.
	const int decim = 2;
	const int start = kFFTSize - AudioFrame::kWaveLen * decim;
	const float* src[ 2 ] = { left, stereo ? right : left };
	for( int c = 0; c < 2; ++c )
	{
		float sumSq = 0.0f;
		for( int i = 0; i < AudioFrame::kWaveLen; ++i )
		{
			int j     = start + i * decim;
			float v   = 0.5f * ( src[ c ][ j ] + src[ c ][ j + 1 ] ) * gain;
			sumSq += v * v;
			frame.wave[ c ][ i ] = SoftClip( v );
		}
		float rms         = std::sqrt( sumSq / AudioFrame::kWaveLen );
		frame.level[ c ]  = Smooth( frame.level[ c ], Clamp01( rms * 2.5f ), dt );
	}
	UpdateFeatures( raw, dt, stereo );
}

void AudioAnalyzer::ProcessHostFFT( const float* bins, int numBins, float dt, float time )
{
	float raw[ 2 ][ AudioFrame::kBins ];
	if( numBins <= 1 || bins == nullptr )
	{
		ProcessSilence( dt );
		return;
	}
	for( int b = 0; b < AudioFrame::kBins; ++b )
	{
		float p   = (float)b / ( AudioFrame::kBins - 1 ) * ( numBins - 1 );
		int i0    = (int)p;
		int i1    = std::min( i0 + 1, numBins - 1 );
		float t   = p - i0;
		float v   = bins[ i0 ] * ( 1.0f - t ) + bins[ i1 ] * t;
		raw[ 0 ][ b ] = Clamp01( std::sqrt( std::max( 0.0f, v * gain ) ) );
		raw[ 1 ][ b ] = raw[ 0 ][ b ];
	}

	// Resolume only provides a magnitude spectrum, so synthesise a waveform by
	// additive synthesis: partial k gets the energy of the k-th spectral slice.
	// The right channel is the quadrature (cosine) version which makes phase
	// space / Lissajous models draw closed figures instead of a diagonal line.
	constexpr int kPartials = 24;
	float amps[ kPartials ];
	float ampSum = 1e-4f;
	for( int k = 0; k < kPartials; ++k )
	{
		int b0 = k * AudioFrame::kBins / kPartials;
		int b1 = ( k + 1 ) * AudioFrame::kBins / kPartials;
		float s = 0.0f;
		for( int b = b0; b < b1; ++b )
			s += raw[ 0 ][ b ];
		s /= ( b1 - b0 );
		amps[ k ] = s * s / ( 1.0f + 0.15f * k );
		ampSum += amps[ k ];
	}
	float level = 0.0f;
	for( int b = 0; b < AudioFrame::kBins; ++b )
		level += raw[ 0 ][ b ];
	level /= AudioFrame::kBins;
	float amp = std::min( 1.0f, level * 2.0f );

	for( int i = 0; i < AudioFrame::kWaveLen; ++i )
	{
		float x  = (float)i / AudioFrame::kWaveLen;
		float sL = 0.0f, sR = 0.0f;
		for( int k = 0; k < kPartials; ++k )
		{
			float ph = 2.0f * kPi * ( k + 1 ) * ( x * 2.0f ) + time * ( 0.7f + 0.37f * k );
			sL += amps[ k ] * std::sin( ph );
			sR += amps[ k ] * std::cos( ph * 1.0f + 0.25f * k );
		}
		frame.wave[ 0 ][ i ] = SoftClip( sL / ampSum * amp * 1.5f );
		frame.wave[ 1 ][ i ] = SoftClip( sR / ampSum * amp * 1.5f );
	}
	frame.level[ 0 ] = Smooth( frame.level[ 0 ], Clamp01( level * 1.6f ), dt );
	frame.level[ 1 ] = frame.level[ 0 ];
	UpdateFeatures( raw, dt, false );
}

void AudioAnalyzer::ProcessSilence( float dt )
{
	float raw[ 2 ][ AudioFrame::kBins ] = {};
	for( int c = 0; c < 2; ++c )
	{
		for( int i = 0; i < AudioFrame::kWaveLen; ++i )
			frame.wave[ c ][ i ] *= 0.8f;
		frame.level[ c ] = Smooth( frame.level[ c ], 0.0f, dt );
	}
	UpdateFeatures( raw, dt, false );
}

void AudioAnalyzer::TriggerBeat()
{
	frame.beat  = 1.0f;
	frame.onset = true;
	frame.beatCount += 1.0f;
	timeSinceBeat = 0.0f;
}

void AudioAnalyzer::UpdateFeatures( const float raw[ 2 ][ AudioFrame::kBins ], float dt, bool stereo )
{
	frame.stereo = stereo;
	dt           = std::max( 1e-4f, std::min( dt, 0.25f ) );

	// --- Smoothed spectra ------------------------------------------------------
	for( int c = 0; c < 2; ++c )
		for( int b = 0; b < AudioFrame::kBins; ++b )
			frame.spectrum[ c ][ b ] = Smooth( frame.spectrum[ c ][ b ], raw[ c ][ b ], dt );

	// --- Bands, centroid, flux on the mono mix of the raw spectrum ----------------
	float bass = 0, mid = 0, treble = 0, total = 0, weighted = 0, flux = 0;
	int nBass = 0, nMid = 0, nTreble = 0, nFlux = 0;
	for( int b = 0; b < AudioFrame::kBins; ++b )
	{
		float pos = (float)b / ( AudioFrame::kBins - 1 );
		float v   = 0.5f * ( raw[ 0 ][ b ] + raw[ 1 ][ b ] );
		float e   = v * v;
		if( pos < kBassEnd )
			bass += e, ++nBass;
		else if( pos < kMidEnd )
			mid += e, ++nMid;
		else
			treble += e, ++nTreble;
		total += e;
		weighted += e * pos;
		if( pos < kFluxEnd )
		{
			flux += std::max( 0.0f, v - prevSpectrum[ b ] );
			++nFlux;
		}
		prevSpectrum[ b ] = v;
	}
	auto band = []( float e, int n ) { return Clamp01( std::sqrt( e / std::max( n, 1 ) ) * 1.25f ); };
	// Expand the useful range: values below ~0.25 are mostly noise floor.
	auto expand = []( float v ) { return Clamp01( ( v - 0.2f ) / 0.7f ); };
	frame.bass   = Smooth( frame.bass, expand( band( bass, nBass ) ), dt );
	frame.mid    = Smooth( frame.mid, expand( band( mid, nMid ) ), dt );
	frame.treble = Smooth( frame.treble, expand( band( treble, nTreble ) ), dt );
	frame.volume = Smooth( frame.volume, expand( band( total, AudioFrame::kBins ) ), dt );
	if( total > 1e-6f )
		frame.centroid = Smooth( frame.centroid, weighted / total, dt );

	// --- Onset detection: spectral flux against an adaptive threshold -----------
	flux /= std::max( nFlux, 1 );
	float mean = 0, var = 0;
	for( float f : fluxHistory )
		mean += f;
	mean /= kFluxHistory;
	for( float f : fluxHistory )
		var += ( f - mean ) * ( f - mean );
	float stddev = std::sqrt( var / kFluxHistory );
	fluxHistory[ fluxIndex ] = flux;
	fluxIndex                = ( fluxIndex + 1 ) % kFluxHistory;

	float k         = 2.8f - 2.2f * Clamp01( beatSens );
	float threshold = mean + k * stddev + 0.004f;
	timeSinceBeat += dt;
	frame.onset = false;
	if( autoBeat && flux > threshold && timeSinceBeat > 0.17f )
		TriggerBeat();
	frame.beat *= std::exp( -dt * 5.0f );

	// --- Dominant peaks ----------------------------------------------------------
	struct Peak
	{
		float pos, mag;
	};
	std::vector< Peak > peaks;
	peaks.reserve( 32 );
	for( int b = 2; b < AudioFrame::kBins - 2; ++b )
	{
		float v = 0.5f * ( frame.spectrum[ 0 ][ b ] + frame.spectrum[ 1 ][ b ] );
		float l = 0.5f * ( frame.spectrum[ 0 ][ b - 1 ] + frame.spectrum[ 1 ][ b - 1 ] );
		float r = 0.5f * ( frame.spectrum[ 0 ][ b + 1 ] + frame.spectrum[ 1 ][ b + 1 ] );
		if( v > 0.12f && v >= l && v > r )
			peaks.push_back( { (float)b / ( AudioFrame::kBins - 1 ), v } );
	}
	std::sort( peaks.begin(), peaks.end(), []( const Peak& a, const Peak& b ) { return a.mag > b.mag; } );
	int found = 0;
	float chosen[ AudioFrame::kPeaks ];
	for( const Peak& p : peaks )
	{
		bool farEnough = true;
		for( int i = 0; i < found; ++i )
			if( std::fabs( chosen[ i ] - p.pos ) < 0.03f )
				farEnough = false;
		if( !farEnough )
			continue;
		chosen[ found ]          = p.pos;
		frame.peakPos[ found ]   = Smooth( frame.peakPos[ found ], p.pos, dt );
		frame.peakMag[ found ]   = Smooth( frame.peakMag[ found ], p.mag, dt );
		if( ++found == AudioFrame::kPeaks )
			break;
	}
	for( int i = found; i < AudioFrame::kPeaks; ++i )
		frame.peakMag[ i ] = Smooth( frame.peakMag[ i ], 0.0f, dt );
}
}// namespace wfr
