#pragma once
#include <FFGLSDK.h>
#include <chrono>
#include <vector>
#include "AudioAnalyzer.h"
#include "AudioCapture.h"
#include "Curves.h"
#include "TestSignal.h"

namespace wfr
{
enum ParamId : FFUInt32
{
	// Audio
	P_FFT = 0,
	P_SOURCE,
	P_CHANNELS,
	P_GAIN,
	P_SMOOTHING,
	P_BEAT_SOURCE,
	P_BEAT_SENS,
	// Model
	P_MODE,
	P_MODEL_A,
	P_MODEL_B,
	P_MODEL_C,
	P_REACTIVITY,
	P_SPEED,
	P_SCALE,
	P_ROTATION,
	// Lines
	P_LINE_WIDTH,
	P_GLOW,
	// Feedback
	P_TRAILS,
	P_FB_ZOOM,
	P_FB_ROTATE,
	P_FB_WARP,
	// Colour / output
	P_PALETTE,
	P_HUE,
	P_COLOR_CYCLE,
	P_COLOR_SPREAD,
	P_SATURATION,
	P_BRIGHTNESS,
	P_BEAT_FLASH,
	P_SYMMETRY,
	P_TRANSPARENT,

	P_COUNT
};

enum class Source : int
{
	HostFFT = 0,
	AudioInput,
	SystemLoopback,
	TestSignal,
};

enum class BeatSource : int
{
	AudioOnsets = 0,
	HostBPM,
};

class WaveformRealizzer : public CFFGLPlugin
{
public:
	WaveformRealizzer();
	~WaveformRealizzer() override;

	FFResult InitGL( const FFGLViewportStruct* vp ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* pGL ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int index, float value ) override;
	float GetFloatParameter( unsigned int index ) override;
	char* GetParameterDisplay( unsigned int index ) override;

private:
	void UpdateModelDisplayNames( bool raiseEvent );
	void UpdateAudio( float dt );
	void UploadAudioTexture();
	bool EnsureTargets( int width, int height );
	void ReleaseTargets();
	void RenderCurves( Mode mode, float aspect, int height );
	void RenderField( Mode mode, float aspect );
	void SetPaletteUniforms( ffglex::FFGLShader& shader );
	float ModelValue( Mode mode, int which ) const;// real value of model A/B/C for a mode

	float values[ P_COUNT ] = {};

	// audio
	AudioAnalyzer analyzer;
	AudioCapture capture;
	TestSignal testSignal;
	Source activeSource = Source::HostFFT;
	bool captureFailed  = false;
	std::vector< float > bufL, bufR;
	int lastQuarter = -1;

	// time
	std::chrono::steady_clock::time_point lastFrame;
	bool firstFrame     = true;
	float time          = 0.0f;
	float phase         = 0.0f;
	float rotationAngle = 0.0f;
	float colorPhase    = 0.0f;

	// GL
	ffglex::FFGLShader feedbackShader, lineShader, fieldShader, outputShader;
	ffglex::FFGLScreenQuad quad;
	GLuint fbo[ 2 ]      = { 0, 0 };
	GLuint fboTex[ 2 ]   = { 0, 0 };
	int targetW = 0, targetH = 0;
	int current = 0;
	GLuint audioTex = 0;
	GLuint lineVAO = 0, lineVBO = 0;
	size_t lineVBOCapacity = 0;

	std::vector< Polyline > polylines;
	std::vector< LineVertex > lineMesh;
	char displayBuffer[ 32 ] = {};
};
}// namespace wfr
