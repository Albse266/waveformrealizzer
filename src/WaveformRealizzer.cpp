#include "WaveformRealizzer.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include "Shaders.h"

using namespace ffglex;

namespace wfr
{
// FFGL plugin names are limited to 16 characters.
static CFFGLPluginInfo PluginInfo(
	PluginFactory< WaveformRealizzer >,
	"WFRZ",
	"Wave Realizzer",
	2,// API major
	1,// API minor
	1,// plugin major
	0,// plugin minor
	FF_SOURCE,
	"Waveform Realizzer: audio reactive visuals generated from mathematical models (oscilloscope, phase space, "
	"polar spectrum, harmonograph, superformula, Chladni plate, Julia set, wave interference).",
	"Waveform Realizzer" );

namespace
{
constexpr float kPi = 3.14159265358979323846f;

struct ParamDef
{
	ParamId id;
	const char* name;
	FFUInt32 type;
	float def, min, max;
	const char* group;
};

// Standard params have real ranges (FFGL 2.1+ hosts send values within the range).
const ParamDef kParams[] = {
	{ P_SOURCE, "Audio Source", FF_TYPE_OPTION, 0, 0, 3, "Audio" },
	{ P_CHANNELS, "Channels", FF_TYPE_OPTION, 0, 0, 3, "Audio" },
	{ P_GAIN, "Gain", FF_TYPE_STANDARD, 1.0f, 0.0f, 8.0f, "Audio" },
	{ P_SMOOTHING, "Smoothing", FF_TYPE_STANDARD, 0.5f, 0.0f, 1.0f, "Audio" },
	{ P_BEAT_SOURCE, "Beat Source", FF_TYPE_OPTION, 0, 0, 1, "Audio" },
	{ P_BEAT_SENS, "Beat Sensitivity", FF_TYPE_STANDARD, 0.5f, 0.0f, 1.0f, "Audio" },

	{ P_MODE, "Model", FF_TYPE_OPTION, 1, 0, (float)Mode::Count - 1, "Model" },
	{ P_MODEL_A, "Model A", FF_TYPE_STANDARD, 0.5f, 0.0f, 1.0f, "Model" },
	{ P_MODEL_B, "Model B", FF_TYPE_STANDARD, 0.5f, 0.0f, 1.0f, "Model" },
	{ P_MODEL_C, "Model C", FF_TYPE_STANDARD, 0.5f, 0.0f, 1.0f, "Model" },
	{ P_REACTIVITY, "Reactivity", FF_TYPE_STANDARD, 1.0f, 0.0f, 2.0f, "Model" },
	{ P_SPEED, "Speed", FF_TYPE_STANDARD, 1.0f, 0.0f, 4.0f, "Model" },
	{ P_SCALE, "Scale", FF_TYPE_STANDARD, 1.0f, 0.1f, 2.0f, "Model" },
	{ P_ROTATION, "Spin", FF_TYPE_STANDARD, 0.0f, -1.0f, 1.0f, "Model" },

	{ P_LINE_WIDTH, "Line Width", FF_TYPE_STANDARD, 2.5f, 0.5f, 16.0f, "Lines" },
	{ P_GLOW, "Glow", FF_TYPE_STANDARD, 0.4f, 0.0f, 1.0f, "Lines" },

	{ P_TRAILS, "Trails", FF_TYPE_STANDARD, 0.5f, 0.0f, 1.0f, "Feedback" },
	{ P_FB_ZOOM, "Trail Zoom", FF_TYPE_STANDARD, 0.05f, -1.0f, 1.0f, "Feedback" },
	{ P_FB_ROTATE, "Trail Rotate", FF_TYPE_STANDARD, 0.0f, -1.0f, 1.0f, "Feedback" },
	{ P_FB_WARP, "Trail Warp", FF_TYPE_STANDARD, 0.15f, 0.0f, 1.0f, "Feedback" },

	{ P_PALETTE, "Palette", FF_TYPE_OPTION, 0, 0, 6, "Color" },
	{ P_HUE, "Hue Shift", FF_TYPE_STANDARD, 0.0f, 0.0f, 1.0f, "Color" },
	{ P_COLOR_CYCLE, "Color Cycle", FF_TYPE_STANDARD, 0.1f, 0.0f, 1.0f, "Color" },
	{ P_COLOR_SPREAD, "Color Spread", FF_TYPE_STANDARD, 1.0f, 0.0f, 3.0f, "Color" },
	{ P_SATURATION, "Saturation", FF_TYPE_STANDARD, 1.0f, 0.0f, 1.5f, "Color" },
	{ P_BRIGHTNESS, "Brightness", FF_TYPE_STANDARD, 1.0f, 0.0f, 3.0f, "Color" },
	{ P_BEAT_FLASH, "Beat Flash", FF_TYPE_STANDARD, 0.15f, 0.0f, 1.0f, "Color" },
	{ P_SYMMETRY, "Symmetry", FF_TYPE_INTEGER, 1.0f, 1.0f, 12.0f, "Color" },
	{ P_TRANSPARENT, "Transparent BG", FF_TYPE_BOOLEAN, 0.0f, 0.0f, 1.0f, "Color" },
};

const char* kSourceNames[]   = { "Resolume FFT (mono)", "Audio Input (stereo)", "System Audio (Win loopback)", "Test Signal (stereo)" };
const char* kChannelNames[]  = { "Stereo", "Mono Mix", "Left", "Right" };
const char* kBeatNames[]     = { "Audio Onsets", "Host BPM" };
const char* kModeNames[]     = { "Oscilloscope", "Phase Space / Lissajous", "Polar Spectrum", "Harmonograph", "Superformula", "Chladni Plate", "Julia Set", "Wave Interference" };
const char* kPaletteNames[]  = { "Spectrum", "Neon", "Fire", "Ice", "Acid", "Phosphor", "Mono" };

// Mode specific display names for Model A / B / C.
const char* kModelNames[ (int)Mode::Count ][ 3 ] = {
	{ "Time Window", "Amplitude", "Trace Spread" },
	{ "Delay (mono)", "Amplitude", "Rotation" },
	{ "Base Radius", "Spike Length", "Wave Ripple" },
	{ "Freq Ratio", "Damping", "Detune" },
	{ "Symmetry m", "Exponent n", "Layers" },
	{ "Mode n", "Mode m", "Line Sharpness" },
	{ "c Angle", "c Radius", "Iterations" },
	{ "Sources", "Wavelength", "Source Spread" },
};

struct Palette
{
	float a[ 3 ], b[ 3 ], c[ 3 ], d[ 3 ];
};
// Cosine palettes: color(t) = a + b * cos(2 pi (c t + d))
const Palette kPalettes[] = {
	{ { 0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f }, { 1.0f, 1.0f, 1.0f }, { 0.00f, 0.33f, 0.67f } },// Spectrum
	{ { 0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f }, { 1.0f, 1.0f, 0.5f }, { 0.80f, 0.90f, 0.30f } },// Neon
	{ { 0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f }, { 1.0f, 0.7f, 0.4f }, { 0.00f, 0.15f, 0.20f } },// Fire
	{ { 0.3f, 0.5f, 0.7f }, { 0.3f, 0.4f, 0.3f }, { 1.0f, 1.0f, 1.0f }, { 0.00f, 0.10f, 0.15f } },// Ice
	{ { 0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f }, { 2.0f, 1.0f, 0.0f }, { 0.50f, 0.20f, 0.25f } },// Acid
	{ { 0.15f, 0.8f, 0.35f }, { 0.1f, 0.2f, 0.1f }, { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } }, // Phosphor
	{ { 0.85f, 0.85f, 0.85f }, { 0.15f, 0.15f, 0.15f }, { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } },// Mono
};

inline float Lerp( float a, float b, float t )
{
	return a + ( b - a ) * t;
}

inline int ToIndex( float v, int count )
{
	return std::max( 0, std::min( count - 1, (int)std::lround( v ) ) );
}
}// namespace

WaveformRealizzer::WaveformRealizzer() :
	bufL( AudioAnalyzer::kFFTSize ),
	bufR( AudioAnalyzer::kFFTSize )
{
	SetMinInputs( 0 );
	SetMaxInputs( 0 );

	SetBufferParamInfo( P_FFT, "FFT", 512, FF_USAGE_FFT );
	SetParamGroup( P_FFT, "Audio" );

	for( const ParamDef& p : kParams )
	{
		values[ p.id ] = p.def;
		switch( p.type )
		{
		case FF_TYPE_OPTION:
		{
			const char** names = nullptr;
			int count          = 0;
			if( p.id == P_SOURCE )
				names = kSourceNames, count = 4;
			else if( p.id == P_CHANNELS )
				names = kChannelNames, count = 4;
			else if( p.id == P_BEAT_SOURCE )
				names = kBeatNames, count = 2;
			else if( p.id == P_MODE )
				names = kModeNames, count = (int)Mode::Count;
			else if( p.id == P_PALETTE )
				names = kPaletteNames, count = 7;
			SetOptionParamInfo( p.id, p.name, count, p.def );
			for( int i = 0; i < count; ++i )
				SetParamElementInfo( p.id, i, names[ i ], (float)i );
			break;
		}
		case FF_TYPE_BOOLEAN:
			SetParamInfo( p.id, p.name, p.type, p.def > 0.5f );
			break;
		default:
		{
			SetParamInfo( p.id, p.name, p.type, p.def );
			SetParamRange( p.id, p.min, p.max );
			// SetParamInfo clamps the default to 0..1; restore it for real ranges.
			if( ParamInfo* info = FindParamInfo( p.id ) )
				info->defaultFloatVal = p.def;
			break;
		}
		}
		SetParamGroup( p.id, p.group );
	}
	UpdateModelDisplayNames( false );
	FFGLLog::LogToHost( "Created Waveform Realizzer" );
}

WaveformRealizzer::~WaveformRealizzer()
{
	capture.Stop();
}

void WaveformRealizzer::UpdateModelDisplayNames( bool raiseEvent )
{
	int mode = ToIndex( values[ P_MODE ], (int)Mode::Count );
	for( int i = 0; i < 3; ++i )
		SetParamDisplayName( P_MODEL_A + i, kModelNames[ mode ][ i ], raiseEvent );
}

float WaveformRealizzer::ModelValue( Mode mode, int which ) const
{
	float u = values[ P_MODEL_A + which ];
	switch( mode )
	{
	case Mode::Oscilloscope:
		return which == 0 ? Lerp( 0.15f, 1.0f, u ) : which == 1 ? u * 2.0f : u * 1.6f;
	case Mode::PhaseSpace:
		return which == 0 ? 1.0f + u * u * 127.0f : which == 1 ? u * 2.0f : u;
	case Mode::PolarSpectrum:
		return which == 0 ? Lerp( 0.05f, 0.75f, u ) : u;
	case Mode::Harmonograph:
		return which == 0 ? 1.0f + u * 4.0f : which == 1 ? u : u * 0.04f;
	case Mode::Superformula:
		return which == 0 ? std::round( u * 12.0f ) : which == 1 ? u : 1.0f + std::round( u * 11.0f );
	case Mode::Chladni:
		return which == 0 ? 1.0f + u * 7.0f : which == 1 ? 1.0f + u * 11.0f : u;
	case Mode::Julia:
		return which == 0 ? u * 2.0f * kPi : which == 1 ? Lerp( 0.6f, 0.9f, u ) : std::round( 16.0f + u * 184.0f );
	case Mode::Interference:
		return which == 0 ? 1.0f + std::round( u * 11.0f ) : which == 1 ? Lerp( 0.02f, 0.32f, u ) : u;
	default:
		return u;
	}
}

FFResult WaveformRealizzer::SetFloatParameter( unsigned int index, float value )
{
	if( index == P_FFT )
		return FF_SUCCESS;// buffer contents arrive through SetParamElementValue
	if( index >= P_COUNT )
		return FF_FAIL;
	values[ index ] = value;
	if( index == P_MODE )
		UpdateModelDisplayNames( true );
	return FF_SUCCESS;
}

float WaveformRealizzer::GetFloatParameter( unsigned int index )
{
	if( index >= P_COUNT || index == P_FFT )
		return 0.0f;
	return values[ index ];
}

char* WaveformRealizzer::GetParameterDisplay( unsigned int index )
{
	if( index >= P_COUNT || index == P_FFT )
		return CFFGLPlugin::GetParameterDisplay( index );

	Mode mode = (Mode)ToIndex( values[ P_MODE ], (int)Mode::Count );
	float v   = values[ index ];
	switch( index )
	{
	case P_MODEL_A:
	case P_MODEL_B:
	case P_MODEL_C:
	{
		int which = (int)index - P_MODEL_A;
		float real = ModelValue( mode, which );
		if( mode == Mode::Julia && which == 0 )
			std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.0f deg", real * 180.0f / kPi );
		else if( mode == Mode::PhaseSpace && which == 2 )
			std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.0f deg", real * 90.0f );
		else if( mode == Mode::PhaseSpace && which == 0 )
			std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.0f smp", real );
		else if( mode == Mode::Oscilloscope && which == 0 )
			std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.0f%%", real * 100.0f );
		else if( ( mode == Mode::Superformula ) || ( mode == Mode::Julia && which == 2 ) || ( mode == Mode::Interference && which == 0 ) )
			std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.0f", real );
		else
			std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.3g", real );
		return displayBuffer;
	}
	case P_SYMMETRY:
		if( v < 1.5f )
			return (char*)"Off";
		std::snprintf( displayBuffer, sizeof( displayBuffer ), "%d-fold", (int)std::lround( v ) );
		return displayBuffer;
	case P_LINE_WIDTH:
		std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.1f px", v );
		return displayBuffer;
	case P_GAIN:
		std::snprintf( displayBuffer, sizeof( displayBuffer ), "%+.1f dB", 20.0f * std::log10( std::max( v, 1e-4f ) ) );
		return displayBuffer;
	default:
		break;
	}
	if( GetParamType( index ) == FF_TYPE_STANDARD )
	{
		std::snprintf( displayBuffer, sizeof( displayBuffer ), "%.2f", v );
		return displayBuffer;
	}
	return CFFGLPlugin::GetParameterDisplay( index );
}

// -------------------------------------------------------------------------------------
// GL lifetime
// -------------------------------------------------------------------------------------
FFResult WaveformRealizzer::InitGL( const FFGLViewportStruct* vp )
{
#if defined( FFGL_LINUX )
	// The SDK only initialises GLEW on Windows; Linux builds are used for testing.
	glewExperimental = GL_TRUE;
	glewInit();
	glGetError();
#endif
	if( !feedbackShader.Compile( shaders::kQuadVS, shaders::kFeedbackFS ) ||
		!lineShader.Compile( shaders::kLineVS, shaders::kLineFS ) ||
		!fieldShader.Compile( shaders::kQuadVS, shaders::kFieldFS ) ||
		!outputShader.Compile( shaders::kQuadVS, shaders::kOutputFS ) )
	{
		FFGLLog::LogToHost( "Waveform Realizzer: shader compilation failed" );
		DeInitGL();
		return FF_FAIL;
	}
	if( !quad.Initialise() )
	{
		DeInitGL();
		return FF_FAIL;
	}

	// Audio texture: 512 x 4, single channel float.
	glGenTextures( 1, &audioTex );
	glBindTexture( GL_TEXTURE_2D, audioTex );
	glTexImage2D( GL_TEXTURE_2D, 0, GL_R32F, AudioFrame::kBins, 4, 0, GL_RED, GL_FLOAT, nullptr );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	glBindTexture( GL_TEXTURE_2D, 0 );

	// Line geometry.
	glGenVertexArrays( 1, &lineVAO );
	glGenBuffers( 1, &lineVBO );
	glBindVertexArray( lineVAO );
	glBindBuffer( GL_ARRAY_BUFFER, lineVBO );
	const GLsizei stride = sizeof( LineVertex );
	glEnableVertexAttribArray( 0 );
	glVertexAttribPointer( 0, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof( LineVertex, x ) );
	glEnableVertexAttribArray( 1 );
	glVertexAttribPointer( 1, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof( LineVertex, lx ) );
	glEnableVertexAttribArray( 2 );
	glVertexAttribPointer( 2, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof( LineVertex, segLen ) );
	glEnableVertexAttribArray( 3 );
	glVertexAttribPointer( 3, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof( LineVertex, t ) );
	glEnableVertexAttribArray( 4 );
	glVertexAttribPointer( 4, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof( LineVertex, intensity ) );
	glBindVertexArray( 0 );
	glBindBuffer( GL_ARRAY_BUFFER, 0 );
	lineVBOCapacity = 0;

	return CFFGLPlugin::InitGL( vp );
}

FFResult WaveformRealizzer::DeInitGL()
{
	feedbackShader.FreeGLResources();
	lineShader.FreeGLResources();
	fieldShader.FreeGLResources();
	outputShader.FreeGLResources();
	quad.Release();
	ReleaseTargets();
	if( audioTex )
		glDeleteTextures( 1, &audioTex );
	audioTex = 0;
	if( lineVBO )
		glDeleteBuffers( 1, &lineVBO );
	if( lineVAO )
		glDeleteVertexArrays( 1, &lineVAO );
	lineVBO = lineVAO = 0;
	lineVBOCapacity   = 0;
	capture.Stop();
	activeSource = Source::HostFFT;
	return FF_SUCCESS;
}

void WaveformRealizzer::ReleaseTargets()
{
	if( fbo[ 0 ] )
		glDeleteFramebuffers( 2, fbo );
	if( fboTex[ 0 ] )
		glDeleteTextures( 2, fboTex );
	fbo[ 0 ] = fbo[ 1 ] = fboTex[ 0 ] = fboTex[ 1 ] = 0;
	targetW = targetH = 0;
}

bool WaveformRealizzer::EnsureTargets( int width, int height )
{
	if( width == targetW && height == targetH && fbo[ 0 ] )
		return true;
	ReleaseTargets();
	glGenTextures( 2, fboTex );
	glGenFramebuffers( 2, fbo );
	for( int i = 0; i < 2; ++i )
	{
		glBindTexture( GL_TEXTURE_2D, fboTex[ i ] );
		glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_HALF_FLOAT, nullptr );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
		glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
		glBindFramebuffer( GL_FRAMEBUFFER, fbo[ i ] );
		glFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex[ i ], 0 );
		if( glCheckFramebufferStatus( GL_FRAMEBUFFER ) != GL_FRAMEBUFFER_COMPLETE )
		{
			glBindTexture( GL_TEXTURE_2D, 0 );
			ReleaseTargets();
			return false;
		}
		glClearColor( 0, 0, 0, 0 );
		glClear( GL_COLOR_BUFFER_BIT );
	}
	glBindTexture( GL_TEXTURE_2D, 0 );
	targetW = width;
	targetH = height;
	return true;
}

// -------------------------------------------------------------------------------------
// Audio
// -------------------------------------------------------------------------------------
void WaveformRealizzer::UpdateAudio( float dt )
{
	analyzer.SetGain( values[ P_GAIN ] );
	analyzer.SetSmoothing( values[ P_SMOOTHING ] );
	analyzer.SetBeatSensitivity( values[ P_BEAT_SENS ] );
	BeatSource beatSource = (BeatSource)ToIndex( values[ P_BEAT_SOURCE ], 2 );
	analyzer.SetAutoBeat( beatSource == BeatSource::AudioOnsets );

	Source wanted = (Source)ToIndex( values[ P_SOURCE ], 4 );
	if( wanted != activeSource )
	{
		capture.Stop();
		captureFailed = false;
		if( wanted == Source::AudioInput || wanted == Source::SystemLoopback )
		{
			auto kind = wanted == Source::AudioInput ? AudioCapture::Kind::DefaultInput : AudioCapture::Kind::SystemLoopback;
			if( !capture.Start( kind ) )
			{
				captureFailed = true;
				FFGLLog::LogToHost( capture.LastError().c_str() );
			}
		}
		activeSource = wanted;
	}

	switch( activeSource )
	{
	case Source::HostFFT:
	{
		const ParamInfo* info = FindParamInfo( P_FFT );
		static thread_local std::vector< float > bins;
		if( info && !info->elements.empty() )
		{
			bins.resize( info->elements.size() );
			for( size_t i = 0; i < bins.size(); ++i )
				bins[ i ] = info->elements[ i ].value;
			analyzer.ProcessHostFFT( bins.data(), (int)bins.size(), dt, time );
		}
		else
			analyzer.ProcessSilence( dt );
		break;
	}
	case Source::AudioInput:
	case Source::SystemLoopback:
		if( !captureFailed && capture.ReadLatest( bufL.data(), bufR.data(), AudioAnalyzer::kFFTSize ) )
			analyzer.ProcessSamples( bufL.data(), bufR.data(), capture.SampleRate(), capture.IsStereo(), dt );
		else
			analyzer.ProcessSilence( dt );
		break;
	case Source::TestSignal:
		testSignal.Generate( bufL.data(), bufR.data(), AudioAnalyzer::kFFTSize, time );
		analyzer.ProcessSamples( bufL.data(), bufR.data(), TestSignal::kSampleRate, true, dt );
		break;
	}

	if( beatSource == BeatSource::HostBPM )
	{
		int quarter = (int)std::floor( barPhase * 4.0f );
		if( quarter != lastQuarter && lastQuarter >= 0 )
			analyzer.TriggerBeat();
		lastQuarter = quarter;
	}
}

void WaveformRealizzer::UploadAudioTexture()
{
	const AudioFrame& a = analyzer.Frame();
	static_assert( AudioFrame::kBins == AudioFrame::kWaveLen, "audio texture rows must match" );
	float data[ 4 ][ AudioFrame::kBins ];
	std::copy( a.spectrum[ 0 ], a.spectrum[ 0 ] + AudioFrame::kBins, data[ 0 ] );
	std::copy( a.spectrum[ 1 ], a.spectrum[ 1 ] + AudioFrame::kBins, data[ 1 ] );
	std::copy( a.wave[ 0 ], a.wave[ 0 ] + AudioFrame::kWaveLen, data[ 2 ] );
	std::copy( a.wave[ 1 ], a.wave[ 1 ] + AudioFrame::kWaveLen, data[ 3 ] );
	glBindTexture( GL_TEXTURE_2D, audioTex );
	glPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
	glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, AudioFrame::kBins, 4, GL_RED, GL_FLOAT, data );
	glBindTexture( GL_TEXTURE_2D, 0 );
}

// -------------------------------------------------------------------------------------
// Rendering
// -------------------------------------------------------------------------------------
void WaveformRealizzer::SetPaletteUniforms( FFGLShader& shader )
{
	const Palette& p = kPalettes[ ToIndex( values[ P_PALETTE ], 7 ) ];
	shader.Set( "palA", p.a[ 0 ], p.a[ 1 ], p.a[ 2 ] );
	shader.Set( "palB", p.b[ 0 ], p.b[ 1 ], p.b[ 2 ] );
	shader.Set( "palC", p.c[ 0 ], p.c[ 1 ], p.c[ 2 ] );
	shader.Set( "palD", p.d[ 0 ], p.d[ 1 ], p.d[ 2 ] );
	shader.Set( "colorOffset", values[ P_HUE ] + colorPhase );
	shader.Set( "colorSpread", values[ P_COLOR_SPREAD ] );
}

void WaveformRealizzer::RenderCurves( Mode mode, float aspect, int height )
{
	const AudioFrame& a = analyzer.Frame();
	CurveParams cp;
	cp.a          = ModelValue( mode, 0 );
	cp.b          = ModelValue( mode, 1 );
	cp.c          = ModelValue( mode, 2 );
	cp.reactivity = values[ P_REACTIVITY ];
	cp.scale      = values[ P_SCALE ];
	cp.phase      = phase;
	cp.aspect     = aspect;
	cp.channels   = (ChannelMode)ToIndex( values[ P_CHANNELS ], 4 );
	GenerateCurves( mode, a, cp, polylines );

	// Line width in pixels -> curve units (the viewport is 2 units tall).
	float px        = values[ P_LINE_WIDTH ] * ( 1.0f + 0.5f * values[ P_REACTIVITY ] * a.beat );
	float halfWidth = 0.5f * px * 2.0f / std::max( height, 1 );
	float extent    = 1.0f + 4.0f * values[ P_GLOW ];
	BuildLineMesh( polylines, halfWidth, extent, lineMesh );
	if( lineMesh.empty() )
		return;

	glBindBuffer( GL_ARRAY_BUFFER, lineVBO );
	size_t bytes = lineMesh.size() * sizeof( LineVertex );
	if( bytes > lineVBOCapacity )
	{
		lineVBOCapacity = bytes * 2;
		glBufferData( GL_ARRAY_BUFFER, lineVBOCapacity, nullptr, GL_STREAM_DRAW );
	}
	glBufferSubData( GL_ARRAY_BUFFER, 0, bytes, lineMesh.data() );
	glBindBuffer( GL_ARRAY_BUFFER, 0 );

	ScopedShaderBinding binding( lineShader.GetGLID() );
	SetPaletteUniforms( lineShader );
	lineShader.Set( "aspect", aspect );
	lineShader.Set( "rotation", rotationAngle );
	lineShader.Set( "brightness", 0.6f + 0.4f * values[ P_REACTIVITY ] * a.volume + 0.3f );
	lineShader.Set( "glow", values[ P_GLOW ] );
	ScopedVAOBinding vao( lineVAO );
	glDrawArrays( GL_TRIANGLES, 0, (GLsizei)lineMesh.size() );
}

void WaveformRealizzer::RenderField( Mode mode, float aspect )
{
	const AudioFrame& a = analyzer.Frame();
	ScopedShaderBinding binding( fieldShader.GetGLID() );
	SetPaletteUniforms( fieldShader );
	glActiveTexture( GL_TEXTURE0 );
	glBindTexture( GL_TEXTURE_2D, audioTex );
	fieldShader.Set( "audioTex", 0 );
	fieldShader.Set( "resolution", (float)targetW, (float)targetH );
	fieldShader.Set( "mode", (int)mode );
	fieldShader.Set( "modelA", ModelValue( mode, 0 ) );
	fieldShader.Set( "modelB", ModelValue( mode, 1 ) );
	fieldShader.Set( "modelC", ModelValue( mode, 2 ) );
	fieldShader.Set( "reactivity", values[ P_REACTIVITY ] );
	fieldShader.Set( "scale", values[ P_SCALE ] );
	fieldShader.Set( "phase", phase );
	fieldShader.Set( "rotation", rotationAngle );
	fieldShader.Set( "brightness", 1.0f );
	fieldShader.Set( "bass", a.bass );
	fieldShader.Set( "mid", a.mid );
	fieldShader.Set( "treble", a.treble );
	fieldShader.Set( "volume", a.volume );
	fieldShader.Set( "beat", a.beat );
	fieldShader.Set( "specCentroid", a.centroid );
	fieldShader.Set( "peaks", a.peakPos[ 0 ], a.peakPos[ 1 ], a.peakPos[ 2 ], a.peakPos[ 3 ] );
	fieldShader.Set( "channelMode", ToIndex( values[ P_CHANNELS ], 4 ) );
	(void)aspect;
	quad.Draw();
	glBindTexture( GL_TEXTURE_2D, 0 );
}

FFResult WaveformRealizzer::ProcessOpenGL( ProcessOpenGLStruct* pGL )
{
	// --- timing -------------------------------------------------------------------
	auto now = std::chrono::steady_clock::now();
	float dt = firstFrame ? 1.0f / 60.0f : std::chrono::duration< float >( now - lastFrame ).count();
	firstFrame = false;
	lastFrame  = now;
	dt         = std::max( 1e-4f, std::min( dt, 0.1f ) );
	time += dt;

	UpdateAudio( dt );
	const AudioFrame& a = analyzer.Frame();
	float rx            = values[ P_REACTIVITY ];

	// The music pushes time forward: louder passages animate faster.
	phase += dt * values[ P_SPEED ] * ( 1.0f + 0.6f * rx * a.volume );
	rotationAngle += dt * values[ P_ROTATION ] * 1.5f * ( 1.0f + 0.5f * rx * a.mid );
	colorPhase += dt * values[ P_COLOR_CYCLE ] * 0.5f;
	colorPhase = std::fmod( colorPhase, 1000.0f );

	int width  = (int)currentViewport.width;
	int height = (int)currentViewport.height;
	if( width <= 0 || height <= 0 || !EnsureTargets( width, height ) )
		return FF_FAIL;
	float aspect = (float)width / (float)height;

	UploadAudioTexture();

	GLint prevViewport[ 4 ];
	glGetIntegerv( GL_VIEWPORT, prevViewport );

	int prev = current;
	current  = 1 - current;

	// --- 1. feedback: previous frame transformed and decayed -----------------------
	glBindFramebuffer( GL_FRAMEBUFFER, fbo[ current ] );
	glViewport( 0, 0, width, height );
	{
		float trails   = values[ P_TRAILS ];
		float halfLife = 0.005f + 1.6f * trails * trails;
		float decay    = trails <= 0.0f ? 0.0f : std::pow( 0.5f, dt / halfLife );
		float zoom     = 1.0f + values[ P_FB_ZOOM ] * dt * 1.2f * ( 1.0f + 0.8f * rx * a.beat );
		ScopedShaderBinding binding( feedbackShader.GetGLID() );
		glActiveTexture( GL_TEXTURE0 );
		glBindTexture( GL_TEXTURE_2D, fboTex[ prev ] );
		feedbackShader.Set( "prevTex", 0 );
		feedbackShader.Set( "resolution", (float)width, (float)height );
		feedbackShader.Set( "decay", decay );
		feedbackShader.Set( "zoom", zoom );
		feedbackShader.Set( "rotation", values[ P_FB_ROTATE ] * dt * 1.5f );
		feedbackShader.Set( "warp", values[ P_FB_WARP ] * 0.004f * ( 0.3f + rx * a.bass ) );
		feedbackShader.Set( "time", time );
		quad.Draw();
		glBindTexture( GL_TEXTURE_2D, 0 );
	}

	// --- 2. content, max-blended over the trails ------------------------------------
	Mode mode = (Mode)ToIndex( values[ P_MODE ], (int)Mode::Count );
	glEnable( GL_BLEND );
	glBlendEquation( GL_MAX );
	glBlendFunc( GL_ONE, GL_ONE );
	if( IsCurveMode( mode ) )
		RenderCurves( mode, aspect, height );
	else
		RenderField( mode, aspect );
	glDisable( GL_BLEND );
	glBlendEquation( GL_FUNC_ADD );
	glBlendFunc( GL_ONE, GL_ZERO );

	// --- 3. output to the host -------------------------------------------------------
	glBindFramebuffer( GL_FRAMEBUFFER, pGL ? pGL->HostFBO : 0 );
	glViewport( prevViewport[ 0 ], prevViewport[ 1 ], prevViewport[ 2 ], prevViewport[ 3 ] );
	{
		ScopedShaderBinding binding( outputShader.GetGLID() );
		glActiveTexture( GL_TEXTURE0 );
		glBindTexture( GL_TEXTURE_2D, fboTex[ current ] );
		outputShader.Set( "srcTex", 0 );
		outputShader.Set( "resolution", (float)width, (float)height );
		outputShader.Set( "symmetry", ToIndex( values[ P_SYMMETRY ], 13 ) );
		outputShader.Set( "exposure", values[ P_BRIGHTNESS ] * 1.6f );
		outputShader.Set( "saturation", values[ P_SATURATION ] );
		outputShader.Set( "flash", values[ P_BEAT_FLASH ] * a.beat * a.beat );
		outputShader.Set( "transparent", values[ P_TRANSPARENT ] > 0.5f ? 1 : 0 );
		quad.Draw();
		glBindTexture( GL_TEXTURE_2D, 0 );
	}
	return FF_SUCCESS;
}
}// namespace wfr
