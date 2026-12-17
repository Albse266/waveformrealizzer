#pragma once
// Direct stereo audio capture via miniaudio. Resolume only gives FFGL plugins a
// mono FFT; capturing the device ourselves gives us true stereo waveforms.
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace wfr
{
class AudioCapture
{
public:
	enum class Kind
	{
		DefaultInput,  // default recording device (mic / line in / audio interface)
		SystemLoopback,// what the computer is playing (WASAPI loopback, Windows only)
	};

	AudioCapture();
	~AudioCapture();
	AudioCapture( const AudioCapture& ) = delete;
	AudioCapture& operator=( const AudioCapture& ) = delete;

	bool Start( Kind kind );
	void Stop();
	bool IsRunning() const { return running; }
	Kind CurrentKind() const { return kind; }
	int SampleRate() const { return sampleRate; }
	bool IsStereo() const { return deviceChannels >= 2; }
	const std::string& LastError() const { return lastError; }

	// Copies the newest `frames` frames, oldest first, de-interleaved.
	// Returns false when no audio has arrived yet.
	bool ReadLatest( float* left, float* right, int frames );

	// Called from the audio thread.
	void Push( const float* interleaved, unsigned frames, unsigned channels );

private:
	struct Impl;
	std::unique_ptr< Impl > impl;

	static constexpr int kRingFrames = 16384;
	std::vector< float > ring;// stereo interleaved
	int writePos = 0;
	long long totalFrames = 0;
	std::mutex ringMutex;

	std::atomic< bool > running{ false };
	Kind kind          = Kind::DefaultInput;
	int sampleRate     = 48000;
	int deviceChannels = 2;
	std::string lastError;
};
}// namespace wfr
