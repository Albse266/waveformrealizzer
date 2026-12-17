// Offscreen FFGL host emulator (Linux, EGL surfaceless + Mesa).
//
// Loads the built plugin through its single exported plugMain entry point,
// exactly like Resolume does, lists the parameters, then renders every visual
// model with the built in stereo test signal and with a synthetic host FFT,
// writing PPM frames and failing if any model renders black or broken output.
//
// usage: render_harness <plugin.so> <output dir> [frames per model]
#include <ffgl/FFGL.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static FF_Main_FuncPtr hostPlugMain = nullptr;
static FFInstanceID instance    = nullptr;

static FFMixed CallU( FFUInt32 code, FFUInt32 v, FFInstanceID id = nullptr )
{
	FFMixed m;
	m.UIntValue = v;
	return hostPlugMain( code, m, id );
}
static FFMixed CallP( FFUInt32 code, void* p, FFInstanceID id = nullptr )
{
	FFMixed m;
	m.PointerValue = p;
	return hostPlugMain( code, m, id );
}

static void SetParam( FFUInt32 index, float value )
{
	SetParameterStruct s;
	s.ParameterNumber = index;
	std::memcpy( &s.NewParameterValue.UIntValue, &value, sizeof( float ) );
	CallP( FF_SET_PARAMETER, &s, instance );
}

static std::string DisplayName( FFUInt32 index )
{
	char buf[ 64 ] = {};
	GetStringStruct s;
	s.parameterNumber         = index;
	s.stringBuffer.address    = buf;
	s.stringBuffer.maxToWrite = sizeof( buf ) - 1;
	CallP( FF_GET_PARAM_DISPLAY_NAME, &s, instance );
	return buf;
}

static int FindParam( const char* name )
{
	FFUInt32 n = CallU( FF_GET_NUM_PARAMETERS, 0 ).UIntValue;
	for( FFUInt32 i = 0; i < n; ++i )
	{
		const char* pn = (const char*)CallU( FF_GET_PARAMETER_NAME, i ).PointerValue;
		if( pn && std::strcmp( pn, name ) == 0 )
			return (int)i;
	}
	std::printf( "missing parameter %s\n", name );
	std::exit( 2 );
}

struct Stats
{
	double mean;
	double litFraction;
	bool finite;
};

static Stats ReadAndSave( GLuint fbo, int w, int h, const std::string& path )
{
	std::vector< unsigned char > px( w * h * 4 );
	glBindFramebuffer( GL_FRAMEBUFFER, fbo );
	glReadPixels( 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data() );
	glBindFramebuffer( GL_FRAMEBUFFER, 0 );
	FILE* f = std::fopen( path.c_str(), "wb" );
	std::fprintf( f, "P6\n%d %d\n255\n", w, h );
	double sum = 0;
	long lit   = 0;
	for( int y = h - 1; y >= 0; --y )
		for( int x = 0; x < w; ++x )
		{
			unsigned char* p = &px[ ( y * w + x ) * 4 ];
			std::fwrite( p, 1, 3, f );
			int l = ( p[ 0 ] + p[ 1 ] + p[ 2 ] ) / 3;
			sum += l;
			if( l > 24 )
				++lit;
		}
	std::fclose( f );
	return { sum / ( w * h ), (double)lit / ( w * h ), true };
}

int main( int argc, char** argv )
{
	if( argc < 3 )
	{
		std::printf( "usage: %s <plugin> <outdir> [frames]\n", argv[ 0 ] );
		return 2;
	}
	const char* pluginPath = argv[ 1 ];
	std::string outDir     = argv[ 2 ];
	int frames             = argc > 3 ? std::atoi( argv[ 3 ] ) : 90;
	mkdir( outDir.c_str(), 0755 );

	// --- EGL context (surfaceless, GL 4.1 core) -------------------------------------
	auto getPlatformDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress( "eglGetPlatformDisplayEXT" );
	EGLDisplay dpy          = getPlatformDisplay ? getPlatformDisplay( EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr ) : eglGetDisplay( EGL_DEFAULT_DISPLAY );
	EGLint major, minor;
	if( !eglInitialize( dpy, &major, &minor ) )
	{
		std::printf( "eglInitialize failed\n" );
		return 1;
	}
	eglBindAPI( EGL_OPENGL_API );
	const EGLint cfgAttribs[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE };
	EGLConfig cfg;
	EGLint numCfg = 0;
	eglChooseConfig( dpy, cfgAttribs, &cfg, 1, &numCfg );
	const EGLint ctxAttribs[] = { EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 1,
		EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
	EGLContext ctx = eglCreateContext( dpy, numCfg ? cfg : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctxAttribs );
	if( ctx == EGL_NO_CONTEXT || !eglMakeCurrent( dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx ) )
	{
		std::printf( "could not create a GL 4.1 core context\n" );
		return 1;
	}
	glewExperimental = GL_TRUE;
	glewInit();
	glGetError();
	std::printf( "GL: %s | %s\n", glGetString( GL_RENDERER ), glGetString( GL_VERSION ) );

	// --- load plugin ---------------------------------------------------------------------
	void* lib = dlopen( pluginPath, RTLD_NOW | RTLD_LOCAL );
	if( !lib )
	{
		std::printf( "dlopen failed: %s\n", dlerror() );
		return 1;
	}
	hostPlugMain = (FF_Main_FuncPtr)dlsym( lib, "plugMain" );
	if( !hostPlugMain )
	{
		std::printf( "plugMain not exported\n" );
		return 1;
	}
	if( auto setLog = (FF_SetLogCallback_FuncPtr)dlsym( lib, "SetLogCallback" ) )
		setLog( []( char* msg ) { std::printf( "[plugin] %s\n", msg ); } );
	PluginInfoStruct* info = (PluginInfoStruct*)CallU( FF_GET_INFO, 0 ).PointerValue;
	std::printf( "Plugin: '%.16s' id '%.4s' API %u.%u type %u\n", info->PluginName, info->PluginUniqueID, info->APIMajorVersion, info->APIMinorVersion, info->PluginType );
	if( CallU( FF_INITIALISE_V2, 0 ).UIntValue != FF_SUCCESS )
	{
		std::printf( "initialise failed\n" );
		return 1;
	}

	FFUInt32 numParams = CallU( FF_GET_NUM_PARAMETERS, 0 ).UIntValue;
	std::printf( "%u parameters:\n", numParams );
	for( FFUInt32 i = 0; i < numParams; ++i )
	{
		const char* name = (const char*)CallU( FF_GET_PARAMETER_NAME, i ).PointerValue;
		FFUInt32 type    = CallU( FF_GET_PARAMETER_TYPE, i ).UIntValue;
		GetRangeStruct range{};
		range.parameterNumber = i;
		CallP( FF_GET_RANGE, &range );
		std::printf( "  %2u %-18s type %3u range [%g, %g]", i, name, type, range.range.min, range.range.max );
		FFUInt32 elements = CallU( FF_GET_NUM_PARAMETER_ELEMENTS, i ).UIntValue;
		if( type == FF_TYPE_OPTION )
		{
			std::printf( " options:" );
			for( FFUInt32 e = 0; e < elements; ++e )
			{
				GetParameterElementNameStruct en{ i, e };
				std::printf( " [%s]", (const char*)CallP( FF_GET_PARAMETER_ELEMENT_NAME, &en ).PointerValue );
			}
		}
		std::printf( "\n" );
	}

	// --- host framebuffer + instance -------------------------------------------------------
	const int W = 640, H = 360;
	GLuint hostTex, hostFBO;
	glGenTextures( 1, &hostTex );
	glBindTexture( GL_TEXTURE_2D, hostTex );
	glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr );
	glBindTexture( GL_TEXTURE_2D, 0 );
	glGenFramebuffers( 1, &hostFBO );
	glBindFramebuffer( GL_FRAMEBUFFER, hostFBO );
	glFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hostTex, 0 );
	glViewport( 0, 0, W, H );

	FFGLViewportStruct vp{ 0, 0, W, H };
	instance = CallP( FF_INSTANTIATE_GL, &vp ).PointerValue;
	glBindFramebuffer( GL_FRAMEBUFFER, 0 );
	if( instance == nullptr || instance == (void*)(uintptr_t)FF_FAIL )
	{
		std::printf( "instantiate failed (shader compile?)\n" );
		return 1;
	}
	CallU( FF_SET_SAMPLERATE, 48000, instance );

	const int pSource = FindParam( "Audio Source" ), pMode = FindParam( "Model" ), pFFT = FindParam( "FFT" );
	const int pSym = FindParam( "Symmetry" ), pPal = FindParam( "Palette" ), pA = FindParam( "Model A" );
	const int pTransparent = FindParam( "Transparent BG" );

	auto Render = [ & ]( int n ) {
		for( int f = 0; f < n; ++f )
		{
			glBindFramebuffer( GL_FRAMEBUFFER, hostFBO );
			glViewport( 0, 0, W, H );
			glClearColor( 0, 0, 0, 0 );
			glClear( GL_COLOR_BUFFER_BIT );
			ProcessOpenGLStruct pgl{ 0, nullptr, hostFBO };
			FFUInt32 r = CallP( FF_PROCESS_OPENGL, &pgl, instance ).UIntValue;
			if( r != FF_SUCCESS )
			{
				std::printf( "process failed\n" );
				std::exit( 1 );
			}
			GLint bound = 0;
			glGetIntegerv( GL_FRAMEBUFFER_BINDING, &bound );
			if( bound != (GLint)hostFBO )
			{
				std::printf( "plugin did not restore the host FBO\n" );
				std::exit( 1 );
			}
			glBindFramebuffer( GL_FRAMEBUFFER, 0 );
			GLenum err = glGetError();
			if( err != GL_NO_ERROR )
			{
				std::printf( "GL error 0x%x\n", err );
				std::exit( 1 );
			}
			usleep( 16000 );
		}
	};

	int failures = 0;
	const char* modeNames[] = { "oscilloscope", "phase_space", "polar_spectrum", "harmonograph", "superformula", "chladni", "julia", "interference" };

	// 1) Every model with the built in stereo test signal.
	SetParam( pSource, 3.0f );
	for( int m = 0; m < 8; ++m )
	{
		SetParam( pMode, (float)m );
		FFUInt32 pending = 0;
		GetParamEventsStruct ev{ 0, nullptr };
		CallP( FF_GET_PARAMETER_EVENTS, &ev, instance );
		pending = ev.numEvents;
		std::vector< ParamEventStruct > events( pending );
		ev.events = events.data();
		CallP( FF_GET_PARAMETER_EVENTS, &ev, instance );
		Render( frames );
		Stats s = ReadAndSave( hostFBO, W, H, outDir + "/" + std::to_string( m ) + "_" + modeNames[ m ] + ".ppm" );
		const char* aDisplay = (const char*)CallU( FF_GET_PARAMETER_DISPLAY, pA, instance ).PointerValue;
		std::printf( "model %d %-15s mean %6.2f lit %5.1f%%  A/B/C = '%s' / '%s' / '%s'  (A shows '%s', %u events)\n", m, modeNames[ m ], s.mean,
					 s.litFraction * 100.0, DisplayName( pA ).c_str(), DisplayName( pA + 1 ).c_str(), DisplayName( pA + 2 ).c_str(), aDisplay, pending );
		if( s.mean < 1.0 || s.litFraction < 0.003 || s.litFraction > 0.995 )
		{
			std::printf( "  -> FAIL: output looks empty or saturated\n" );
			++failures;
		}
	}

	// 2) Resolume style mono FFT input, superformula with kaleidoscope symmetry.
	SetParam( pSource, 0.0f );
	SetParam( pMode, 4.0f );
	SetParam( pSym, 6.0f );
	SetParam( pPal, 1.0f );
	FFUInt32 bins = CallU( FF_GET_NUM_PARAMETER_ELEMENTS, pFFT ).UIntValue;
	std::printf( "FFT buffer has %u elements\n", bins );
	for( int f = 0; f < frames; ++f )
	{
		float pulse = std::exp( -std::fmod( f / 60.0f, 0.5f ) * 8.0f );
		for( FFUInt32 b = 0; b < bins; ++b )
		{
			float v = 0.5f * pulse * std::exp( -(float)b / 20.0f ) + 0.15f * std::exp( -std::pow( ( (float)b - 120.0f ) / 30.0f, 2.0f ) );
			SetParameterElementValueStruct s;
			s.ParameterNumber = pFFT;
			s.ElementNumber   = b;
			std::memcpy( &s.NewParameterValue.UIntValue, &v, sizeof( float ) );
			CallP( FF_SET_PARAMETER_ELEMENT_VALUE, &s, instance );
		}
		Render( 1 );
	}
	Stats s = ReadAndSave( hostFBO, W, H, outDir + "/host_fft_superformula_sym6.ppm" );
	std::printf( "host fft superformula x6: mean %.2f lit %.1f%%\n", s.mean, s.litFraction * 100.0 );
	if( s.mean < 1.0 )
		++failures;

	// 3) Transparent background: alpha must follow luminance.
	SetParam( pTransparent, 1.0f );
	SetParam( pSource, 3.0f );
	SetParam( pSym, 1.0f );
	SetParam( pMode, 1.0f );
	Render( 150 );
	{
		std::vector< unsigned char > px( W * H * 4 );
		glBindFramebuffer( GL_FRAMEBUFFER, hostFBO );
		glReadPixels( 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data() );
		glBindFramebuffer( GL_FRAMEBUFFER, 0 );
		long transparentPx = 0;
		for( int i = 0; i < W * H; ++i )
			if( px[ i * 4 + 3 ] == 0 )
				++transparentPx;
		std::printf( "transparent pixels: %.1f%%\n", 100.0 * transparentPx / ( W * H ) );
		if( transparentPx < W * H / 4 )
			++failures;
	}

	CallP( FF_DEINSTANTIATE_GL, nullptr, instance );
	CallU( FF_DEINITIALISE, 0 );
	glDeleteFramebuffers( 1, &hostFBO );
	glDeleteTextures( 1, &hostTex );
	eglMakeCurrent( dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT );
	eglDestroyContext( dpy, ctx );
	eglTerminate( dpy );

	std::printf( failures ? "%d render check(s) failed\n" : "All render checks passed\n", failures );
	return failures ? 1 : 0;
}
