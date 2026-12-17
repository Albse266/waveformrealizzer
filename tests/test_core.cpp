// Unit tests for the GL independent core: FFT, audio analysis and curve models.
#include <cmath>
#include <cstdio>
#include <vector>
#include "AudioAnalyzer.h"
#include "Curves.h"
#include "FFT.h"
#include "TestSignal.h"

using namespace wfr;

static int failures = 0;
#define CHECK( cond )                                                            \
	do                                                                           \
	{                                                                            \
		if( !( cond ) )                                                          \
		{                                                                        \
			std::printf( "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );        \
			++failures;                                                          \
		}                                                                        \
	} while( 0 )

static const float kPi = 3.14159265358979f;

static void TestFFT()
{
	const int n = 1024;
	FFT fft( n );
	std::vector< std::complex< float > > data( n );
	for( int i = 0; i < n; ++i )
		data[ i ] = std::sin( 2.0f * kPi * 37.0f * i / n );
	fft.Forward( data );
	int best = 0;
	for( int k = 1; k < n / 2; ++k )
		if( std::abs( data[ k ] ) > std::abs( data[ best ] ) )
			best = k;
	CHECK( best == 37 );
	CHECK( std::fabs( std::abs( data[ 37 ] ) - n / 2.0f ) < 1.0f );
}

// Log axis position of a frequency, matching AudioAnalyzer's mapping.
static float LogPos( float f, float sr )
{
	float hi = std::min( 16000.0f, sr * 0.5f );
	return std::log( f / 30.0f ) / std::log( hi / 30.0f );
}

static void TestSinePeak()
{
	const int sr = 48000;
	AudioAnalyzer an;
	an.SetSmoothing( 0.0f );
	std::vector< float > l( AudioAnalyzer::kFFTSize ), r( AudioAnalyzer::kFFTSize, 0.0f );
	for( int i = 0; i < AudioAnalyzer::kFFTSize; ++i )
		l[ i ] = 0.5f * std::sin( 2.0f * kPi * 1000.0f * i / sr );
	for( int f = 0; f < 10; ++f )
		an.ProcessSamples( l.data(), r.data(), sr, true, 1.0f / 60.0f );
	const AudioFrame& a = an.Frame();

	int best = 0;
	for( int b = 0; b < AudioFrame::kBins; ++b )
		if( a.spectrum[ 0 ][ b ] > a.spectrum[ 0 ][ best ] )
			best = b;
	float pos      = (float)best / ( AudioFrame::kBins - 1 );
	float expected = LogPos( 1000.0f, sr );
	std::printf( "  1 kHz peak at %.3f (expected %.3f), level L %.3f R %.3f\n", pos, expected, a.level[ 0 ], a.level[ 1 ] );
	CHECK( std::fabs( pos - expected ) < 0.02f );
	CHECK( a.level[ 0 ] > 0.3f );
	CHECK( a.level[ 1 ] < 0.01f );// right channel silent
	CHECK( a.spectrum[ 1 ][ best ] < 0.05f );
	CHECK( a.stereo );
	CHECK( a.peakMag[ 0 ] > 0.3f );// mono mix of a full-scale left and a silent right
	CHECK( std::fabs( a.peakPos[ 0 ] - expected ) < 0.03f );
}

static void TestBeatsOnTestSignal()
{
	AudioAnalyzer an;
	TestSignal sig;
	std::vector< float > l( AudioAnalyzer::kFFTSize ), r( AudioAnalyzer::kFFTSize );
	const float dt = 1.0f / 60.0f;
	int beats      = 0;
	float maxBass = 0, maxTreble = 0;
	for( int f = 0; f < 60 * 8; ++f )// 8 seconds at 120 BPM -> 16 beats
	{
		sig.Generate( l.data(), r.data(), AudioAnalyzer::kFFTSize, f * dt + 1.0 );
		an.ProcessSamples( l.data(), r.data(), TestSignal::kSampleRate, true, dt );
		if( an.Frame().onset && f > 60 )
			++beats;
		maxBass   = std::max( maxBass, an.Frame().bass );
		maxTreble = std::max( maxTreble, an.Frame().treble );
	}
	std::printf( "  onsets in 7 s of 120 BPM: %d, max bass %.2f, max treble %.2f\n", beats, maxBass, maxTreble );
	CHECK( beats >= 11 && beats <= 17 );// 14 expected
	CHECK( maxBass > 0.3f );
}

static void TestHostFFT()
{
	AudioAnalyzer an;
	std::vector< float > bins( 512 );
	for( size_t i = 0; i < bins.size(); ++i )
		bins[ i ] = 0.6f * std::exp( -( (float)i - 40.0f ) * ( (float)i - 40.0f ) / 200.0f );
	for( int f = 0; f < 30; ++f )
		an.ProcessHostFFT( bins.data(), (int)bins.size(), 1.0f / 60.0f, f / 60.0f );
	const AudioFrame& a = an.Frame();
	float waveEnergy    = 0;
	for( int i = 0; i < AudioFrame::kWaveLen; ++i )
		waveEnergy += std::fabs( a.wave[ 0 ][ i ] ) + std::fabs( a.wave[ 1 ][ i ] );
	std::printf( "  host fft: volume %.2f bass %.2f wave energy %.1f\n", a.volume, a.bass, waveEnergy );
	CHECK( waveEnergy > 10.0f );
	CHECK( a.bass > a.treble );
	CHECK( !a.stereo );

	for( int f = 0; f < 200; ++f )
		an.ProcessSilence( 1.0f / 60.0f );
	CHECK( an.Frame().volume < 0.01f );
}

static void TestCurves()
{
	AudioAnalyzer an;
	TestSignal sig;
	std::vector< float > l( AudioAnalyzer::kFFTSize ), r( AudioAnalyzer::kFFTSize );
	for( int f = 0; f < 30; ++f )
	{
		sig.Generate( l.data(), r.data(), AudioAnalyzer::kFFTSize, f / 60.0 + 0.3 );
		an.ProcessSamples( l.data(), r.data(), TestSignal::kSampleRate, true, 1.0f / 60.0f );
	}
	const float defaults[ 5 ][ 3 ] = {
		{ 0.575f, 1.0f, 0.8f }, { 33.0f, 1.0f, 0.5f }, { 0.4f, 0.5f, 0.5f }, { 3.0f, 0.5f, 0.02f }, { 6.0f, 0.5f, 7.0f }
	};
	for( int m = 0; m <= (int)Mode::Superformula; ++m )
	{
		for( int ch = 0; ch < 4; ++ch )
		{
			CurveParams p;
			p.a = defaults[ m ][ 0 ], p.b = defaults[ m ][ 1 ], p.c = defaults[ m ][ 2 ];
			p.channels = (ChannelMode)ch;
			p.phase    = 1.234f;
			std::vector< Polyline > lines;
			GenerateCurves( (Mode)m, an.Frame(), p, lines );
			CHECK( !lines.empty() );
			size_t segments = 0;
			bool finite = true, inBounds = true;
			for( const Polyline& line : lines )
			{
				CHECK( line.size() >= 2 );
				segments += line.size() - 1;
				for( const CurvePoint& pt : line )
				{
					finite &= std::isfinite( pt.x ) && std::isfinite( pt.y ) && std::isfinite( pt.intensity );
					inBounds &= std::fabs( pt.x ) <= p.aspect * 1.6f && std::fabs( pt.y ) <= 1.6f;
				}
			}
			CHECK( finite );
			CHECK( inBounds );
			std::vector< LineVertex > mesh;
			BuildLineMesh( lines, 0.004f, 3.0f, mesh );
			CHECK( mesh.size() == segments * 6 );
		}
	}
	// Stereo oscilloscope draws two traces, mono one.
	CurveParams p;
	p.a = 0.5f, p.b = 1.0f, p.c = 0.8f;
	std::vector< Polyline > lines;
	GenerateCurves( Mode::Oscilloscope, an.Frame(), p, lines );
	CHECK( lines.size() == 2 );
	p.channels = ChannelMode::MonoMix;
	GenerateCurves( Mode::Oscilloscope, an.Frame(), p, lines );
	CHECK( lines.size() == 1 );
	// Field modes generate no geometry.
	GenerateCurves( Mode::Julia, an.Frame(), p, lines );
	CHECK( lines.empty() );
}

int main()
{
	std::printf( "FFT\n" );
	TestFFT();
	std::printf( "Sine analysis\n" );
	TestSinePeak();
	std::printf( "Beat detection\n" );
	TestBeatsOnTestSignal();
	std::printf( "Host FFT\n" );
	TestHostFFT();
	std::printf( "Curves\n" );
	TestCurves();
	if( failures )
	{
		std::printf( "%d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "All core tests passed\n" );
	return 0;
}
