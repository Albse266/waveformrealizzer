#pragma once
// Turns raw audio (stereo samples from a capture device, or the mono FFT buffer
// Resolume hands to FFGL plugins) into a compact set of features the visual
// models consume: per-channel log-frequency spectra, waveforms, levels, bands,
// spectral centroid, dominant peaks and a beat/onset envelope.
//
// This file has no OpenGL or host dependencies so it can be unit tested.
#include <array>
#include <complex>
#include <vector>
#include "FFT.h"

namespace wfr
{
struct AudioFrame
{
	static constexpr int kBins    = 512;// log-spaced spectrum bins per channel
	static constexpr int kWaveLen = 512;// waveform samples per channel
	static constexpr int kPeaks   = 4;

	float spectrum[ 2 ][ kBins ] = {};// 0..1, perceptual (dB / compressed)
	float wave[ 2 ][ kWaveLen ]  = {};// -1..1 (gain applied, soft clipped)

	float level[ 2 ] = {};// smoothed RMS per channel, 0..1
	float volume     = 0; // smoothed overall loudness, 0..1
	float bass       = 0; // smoothed band energies, 0..1
	float mid        = 0;
	float treble     = 0;
	float centroid   = 0;// spectral centroid as normalised bin position, 0..1

	float beat      = 0;// envelope: 1 on onset, decays towards 0
	bool onset      = false;
	float beatCount = 0;// increments on every onset (handy for stepping things)

	float peakPos[ kPeaks ] = {};// normalised bin position of strongest peaks, sorted by strength
	float peakMag[ kPeaks ] = {};

	bool stereo = false;// true when the two channels carry independent data
};

class AudioAnalyzer
{
public:
	static constexpr int kFFTSize = 2048;

	AudioAnalyzer();

	void SetGain( float g ) { gain = g; }
	void SetSmoothing( float s ) { smoothing = s; }       // 0 = raw, 1 = very slow
	void SetBeatSensitivity( float s ) { beatSens = s; }// 0..1, higher triggers more often
	void SetAutoBeat( bool enabled ) { autoBeat = enabled; }// false: only TriggerBeat() fires beats

	// Feed the newest kFFTSize frames of a stereo stream (oldest first).
	// Pass the same pointer for left and right for a mono source.
	void ProcessSamples( const float* left, const float* right, int sampleRate, bool stereo, float dt );

	// Feed the host supplied magnitude spectrum (Resolume FFT buffer).
	// The waveform is synthesised from the spectrum so wave based models still move.
	void ProcessHostFFT( const float* bins, int numBins, float dt, float time );

	// Fades everything towards silence (used when no audio is available).
	void ProcessSilence( float dt );

	// Force an onset (e.g. from host BPM sync).
	void TriggerBeat();

	const AudioFrame& Frame() const { return frame; }

private:
	void ComputeSpectrum( const float* samples, float* outRaw, int sampleRate );
	void UpdateFeatures( const float rawSpectrum[ 2 ][ AudioFrame::kBins ], float dt, bool stereo );
	float Smooth( float current, float target, float dt, bool fast = false ) const;

	FFT fft;
	std::vector< std::complex< float > > scratch;
	std::vector< float > window;

	float gain      = 1.0f;
	float smoothing = 0.5f;
	float beatSens  = 0.5f;
	bool autoBeat   = true;

	float prevSpectrum[ AudioFrame::kBins ] = {};
	static constexpr int kFluxHistory       = 64;
	float fluxHistory[ kFluxHistory ]       = {};
	int fluxIndex                           = 0;
	float timeSinceBeat                     = 10.0f;

	AudioFrame frame;
};
}// namespace wfr
