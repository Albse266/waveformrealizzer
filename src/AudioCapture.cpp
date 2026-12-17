#include "AudioCapture.h"
#include <algorithm>
#include <cstring>

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

namespace wfr
{
struct AudioCapture::Impl
{
	ma_device device;
	bool initialised = false;
};

static void DataCallback( ma_device* device, void* /*output*/, const void* input, ma_uint32 frameCount )
{
	auto* self = static_cast< AudioCapture* >( device->pUserData );
	if( self && input )
		self->Push( static_cast< const float* >( input ), frameCount, device->capture.channels );
}

AudioCapture::AudioCapture() :
	impl( new Impl ),
	ring( kRingFrames * 2, 0.0f )
{
}

AudioCapture::~AudioCapture()
{
	Stop();
}

bool AudioCapture::Start( Kind newKind )
{
	Stop();
	kind = newKind;
	lastError.clear();

	ma_device_config config = ma_device_config_init( newKind == Kind::SystemLoopback ? ma_device_type_loopback : ma_device_type_capture );
	config.capture.format   = ma_format_f32;
	config.capture.channels = 2;// miniaudio up/down-mixes for us
	config.sampleRate       = 0;// device native rate
	config.dataCallback     = DataCallback;
	config.pUserData        = this;
	config.periodSizeInMilliseconds = 10;

	ma_result result = ma_device_init( nullptr, &config, &impl->device );
	if( result != MA_SUCCESS )
	{
		lastError = std::string( "Audio device init failed: " ) + ma_result_description( result );
		return false;
	}
	impl->initialised = true;
	sampleRate        = (int)impl->device.sampleRate;
	deviceChannels    = (int)impl->device.capture.internalChannels;

	{
		std::lock_guard< std::mutex > lock( ringMutex );
		std::fill( ring.begin(), ring.end(), 0.0f );
		writePos    = 0;
		totalFrames = 0;
	}

	result = ma_device_start( &impl->device );
	if( result != MA_SUCCESS )
	{
		lastError = std::string( "Audio device start failed: " ) + ma_result_description( result );
		ma_device_uninit( &impl->device );
		impl->initialised = false;
		return false;
	}
	running = true;
	return true;
}

void AudioCapture::Stop()
{
	if( impl && impl->initialised )
	{
		ma_device_uninit( &impl->device );// stops and joins the audio thread
		impl->initialised = false;
	}
	running = false;
}

void AudioCapture::Push( const float* in, unsigned frames, unsigned channels )
{
	std::lock_guard< std::mutex > lock( ringMutex );
	for( unsigned i = 0; i < frames; ++i )
	{
		float l = in[ i * channels ];
		float r = channels > 1 ? in[ i * channels + 1 ] : l;
		ring[ writePos * 2 ]     = l;
		ring[ writePos * 2 + 1 ] = r;
		writePos                 = ( writePos + 1 ) % kRingFrames;
	}
	totalFrames += frames;
}

bool AudioCapture::ReadLatest( float* left, float* right, int frames )
{
	frames = ( std::min )( frames, (int)kRingFrames );
	std::lock_guard< std::mutex > lock( ringMutex );
	if( totalFrames == 0 )
		return false;
	int start = ( writePos - frames + kRingFrames ) % kRingFrames;
	for( int i = 0; i < frames; ++i )
	{
		int j      = ( start + i ) % kRingFrames;
		left[ i ]  = ring[ j * 2 ];
		right[ i ] = ring[ j * 2 + 1 ];
	}
	return true;
}
}// namespace wfr
