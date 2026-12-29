#include "VDAnimation.h"
#include "VDMachine.h"
#include <thread>

using namespace videodromm;

#if defined( CINDER_MSW )
#include <excpt.h>
namespace {
	// ci::audio::Device::getInputDevices()/getOutputDevices() enumerate WASAPI devices through
	// Device::getNumInputChannels()/getNumOutputChannels(), which call shared_from_this() on each
	// enumerated cinder::audio::Device. On at least one machine this has been observed to crash
	// with a raw access violation deep inside that call (reading through a bad weak_ptr) instead of
	// throwing a catchable C++ exception - a normal try/catch around the call (see initLineIn()
	// below) does nothing, since a hardware access violation isn't a C++ exception. Structured
	// exception handling (__try/__except) is the only thing that can stop a raw AV from taking the
	// whole app down.

	// MSVC refuses to mix __try with a C++ object that needs unwinding in the SAME function
	// (error C2712) - the vector<DeviceRef> temporaries/assignments below count, even via a
	// pointer parameter, so the actual work has to live in its own ordinary function...
	void doGetAudioDevices( std::vector<ci::audio::DeviceRef> *inputDevices, std::vector<ci::audio::DeviceRef> *outputDevices )
	{
		*inputDevices = ci::audio::Device::getInputDevices();
		*outputDevices = ci::audio::Device::getOutputDevices();
	}

	// ...leaving this wrapper's own body free of any C++ objects, so __try/__except is legal here -
	// it still guards the crash, since SEH scope covers the whole call subtree, not just this frame.
	bool safeGetAudioDevices( std::vector<ci::audio::DeviceRef> *inputDevices, std::vector<ci::audio::DeviceRef> *outputDevices )
	{
		__try {
			doGetAudioDevices( inputDevices, outputDevices );
			return true;
		}
		__except( EXCEPTION_EXECUTE_HANDLER ) {
			return false;
		}
	}
}
#endif

#if defined( CINDER_LINUX )
// 2026-11-13, first runs on the Latitude: sound slow, crackling, full of drops. Cinder's PulseAudio streams ask for a
// buffer of exactly one block (ContextPulseAudio.cpp: maxlength = tlength = framesPerBlock * bytesPerFrame), i.e.
// ~10 ms at the default 512 frames: any delay of the audio thread empties it (underrun). A bigger block is a bigger
// buffer: 2048 frames = ~43 ms at 48 kHz, enough on an old dual core through PipeWire. Visual latency is unaffected
// to the eye. Done per device before its stream is opened (Cinder core isn't changed).
static void useLargerAudioBlocks(const audio::DeviceRef& aDevice) {
	const size_t frames = 2048;
	if (aDevice && aDevice->getFramesPerBlock() < frames) aDevice->updateFormat(audio::Device::Format().framesPerBlock(frames));
}
#endif

VDAnimation::VDAnimation(VDSettingsRef aVDSettings, VDUniformsRef aVDUniforms) {
#if defined( CINDER_LINUX )
	useLargerAudioBlocks(audio::Device::getDefaultOutput());
	useLargerAudioBlocks(audio::Device::getDefaultInput());
#endif
	mVDSettings = aVDSettings;
	mVDUniforms = aVDUniforms;
	mBlendRender = false;
	//audio
	mAudioBuffered = false;
	mUseAudio = true;
	mUseLineIn = false;
	mAudioFormat = gl::Texture2d::Format().swizzleMask(GL_RED, GL_RED, GL_RED, GL_ONE).internalFormat(GL_RED);
	mAudioTexture = ci::gl::Texture::create(64, 2, mAudioFormat);
	mLineInInitialized = false;
	mWaveInitialized = false;
	mAudioName = "not initialized";
	for (int i{ 0 }; i < 7; i++)
	{
		freqIndexes[i] = i * 7;
	}
	for (int i{ 0 }; i < mFFTWindowSize; i++)
	{
		iFreqs[i] = 0.0f;
	}

	currentScene = 0;

	previousTime = 0.0f;
	counter = 0;
	// tempo
	mUseTimeWithTempo = false;
	// init timer
	mTimer.start();
	startTime = currentTime = mTimer.getSeconds();

	mVDUniforms->setVec3UniformValueByIndex(mVDUniforms->IRESOLUTION, vec3(mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONX), mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONY), 1.0));
	/* for swa
	for (int i{ 0 }; i < 40; i++)
	{
		uniformToJson(i);
	}*/
}

//! uniform to json
JsonTree VDAnimation::uniformToJson(int i)
{
	std::stringstream svec4;
	JsonTree		json;
	//string s = controlIndexes[i];

	JsonTree u = JsonTree::makeArray("uniform");
	// common
	int uniformType = mVDUniforms->getUniformType(i);//  shaderUniforms[i].uniformType;
	u.addChild(ci::JsonTree("type", uniformType));
	u.addChild(ci::JsonTree("name", mVDUniforms->getUniformName(i)));
	u.addChild(ci::JsonTree("id", i));
	// type specific 
	switch (uniformType) {
	case 0:
	case 5126:
		//float
		u.addChild(ci::JsonTree("value", mVDUniforms->getDefaultUniformValue(i)));
		u.addChild(ci::JsonTree("defaultValue", mVDUniforms->getDefaultUniformValue(i)));
		u.addChild(ci::JsonTree("min", mVDUniforms->getMinUniformValue(i)));
		u.addChild(ci::JsonTree("max", mVDUniforms->getMaxUniformValue(i)));
		u.addChild(ci::JsonTree("color", "dark"));
		break;
	case 1:
		// sampler2d
		u.addChild(ci::JsonTree("textureindex", mVDUniforms->getUniformTextureIndex(i)));
		break;
	case 4:
		// vec4
		//svec4 << toString(shaderUniforms[i].vec4Value.x) << "," << toString(shaderUniforms[i].vec4Value.y);
		//svec4 << "," << toString(shaderUniforms[i].vec4Value.z) << "," << toString(shaderUniforms[i].vec4Value.w);
		u.addChild(ci::JsonTree("value", mVDUniforms->getDefaultUniformValue(i)));
		break;
	case 5:
		// int
		u.addChild(ci::JsonTree("value", mVDUniforms->getDefaultUniformValue(i)));
		break;
	case 6:
		// boolean
		u.addChild(ci::JsonTree("value", mVDUniforms->getDefaultUniformValue(i)));
		break;
	default:
		break;
	}

	json.pushBack(u);
	CI_LOG_V(json.serialize());
	std::string filename = mVDUniforms->getUniformName(i) + ".json";
	fs::path fr = getAssetPath("") / "json" / filename;
	if (!fs::exists(fr)) {
		json.write(writeFile(fr), JsonTree::WriteOptions());
	}
	return json;
}

/*
void VDAnimation::setExposure(float aExposure) {
	mExposure = aExposure;
}
void VDAnimation::setAutoBeatAnimation(bool aAutoBeatAnimation) {
	mAutoBeatAnimation = aAutoBeatAnimation;
}*/
bool VDAnimation::handleKeyDown(KeyEvent &event)
{
	//float newValue;
	/*bool handled = true;
	switch (event.getCode()) {
	case KeyEvent::KEY_s:
		// save animation
		save();
		break;
	//case KeyEvent::KEY_u:
	//	// save badtv keyframe
	//	mBadTV[getElapsedFrames() - 10] = 1.0f;
	//	//iBadTvRunning = true;
	//	// duration = 0.2
	//	shaderUniforms["iBadTv"].floatValue = 5.0f;
	//	//timeline().apply(&mVDSettings->iBadTv, 60.0f, 0.0f, 0.2f, EaseInCubic());
	//	break;
	case KeyEvent::KEY_d:
		// save end keyframe
		setEndFrame(getElapsedFrames() - 10);
		break;

		//case KeyEvent::KEY_x:
	case KeyEvent::KEY_y:
		mVDSettings->iXorY = !mVDSettings->iXorY;
		break;

	default:
		handled = false;
	} */

	event.setHandled(false);

	return event.isHandled();
}
bool VDAnimation::handleKeyUp(KeyEvent &event)
{
	bool handled = true;
	switch (event.getCode()) {
	case KeyEvent::KEY_u:
		// save badtv keyframe
		// not used for now mBadTV[getElapsedFrames()] = 0.001f;
		//shaderUniforms["iBadTv"].floatValue = 0.0f;
		break;

	default:
		handled = false;
	}
	event.setHandled(handled);

	return event.isHandled();
}
bool VDAnimation::refreshAudioDevices() {
#if defined( CINDER_MSW )
	// see safeGetAudioDevices' comment above: this can crash with a raw AV that a normal
	// try/catch can't stop, so it needs the __try/__except wrapper on Windows.
	if( ! safeGetAudioDevices( &inputDevices, &outputDevices ) ) {
		CI_LOG_E( "audio device enumeration crashed (access violation)" );
		return false;
	}
	return true;
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
	// Linux: PulseAudio devices (served by PipeWire on Mint)
	inputDevices = ci::audio::Device::getInputDevices();
	outputDevices = ci::audio::Device::getOutputDevices();
	return true;
#else
	return false;
#endif
}
std::vector<std::string> VDAnimation::getAudioInputDeviceNames() {
	std::vector<std::string> names;
	names.reserve( inputDevices.size() );
	for( const auto &dev : inputDevices ) {
		names.push_back( dev->getName() );
	}
	return names;
}
std::vector<std::string> VDAnimation::getAudioOutputDeviceNames() {
	std::vector<std::string> names;
	names.reserve( outputDevices.size() );
	for( const auto &dev : outputDevices ) {
		names.push_back( dev->getName() );
	}
	return names;
}
void  VDAnimation::initLineIn() {
#if (defined( CINDER_MSW ) || defined( CINDER_MAC ) || defined( CINDER_LINUX ))
	bool audioDeviceFound = false;

	if (!mLineInInitialized) {
		if (getUseLineIn()) {
			// linein
			preventLineInCrash(); // at next launch
			try
			{
				// inputs
				if( ! refreshAudioDevices() ) {
					mVDSettings->setErrorMsg( "audio device enumeration crashed, line in disabled" );
					return;
				}
				std::string preferredAudioDeviceKey = "";
				JsonTree doc;
				JsonTree audioinputs = JsonTree::makeArray("audioinputs");
				for (ci::audio::DeviceRef in : inputDevices) {
					std::string currentInputName = in->getName();
					audioinputs.addChild(ci::JsonTree(in->getKey(), currentInputName));

					std::size_t nameIndex = currentInputName.find(mPreferredAudioInputDevice);
					if (nameIndex != std::string::npos) {
						audioDeviceFound = true;
						preferredAudioDeviceKey = in->getKey();
						mVDSettings->setMsg("Inputs\nPreferred: " + currentInputName + "\n");
					}
					else {
						//mVDSettings->setMsg("Inputs\n: " + currentInputName + "\n");
					}
				}
				doc.pushBack(audioinputs);
				// outputs
				JsonTree audiooutputs = JsonTree::makeArray("audiooutputs");
				for (ci::audio::DeviceRef out : outputDevices) {
					std::string currentOutputName = out->getName();
					audiooutputs.addChild(ci::JsonTree(out->getKey(), currentOutputName));
					
					std::size_t nameIndex = currentOutputName.find(mPreferredAudioOutputDevice);
					if (nameIndex != std::string::npos) {
						mVDSettings->setErrorMsg("Outputs\nPreferred: " + currentOutputName + "\n");
					}
					else {
						//mVDSettings->setErrorMsg("Outputs\n" + currentOutputName + "\n");
					}
					
				}
				doc.pushBack(audiooutputs);
				// device list, for reference only (audio.json holds the per-PC default devices), one file
				// per machine (audiodevices-<machine name>.json, 2026-10-15), so Syncthing can share them
				// without the machines overwriting each other's list
				doc.write(writeFile(getAssetPath("") / ("audiodevices-" + machine::fileName() + ".json")), JsonTree::WriteOptions());
				if (audioDeviceFound) {
					auto device = ci::audio::Device::findDeviceByKey(preferredAudioDeviceKey);
					CI_LOG_W("trying to open mic/line in, if no line follows in the log, the app crashed so put UseLineIn to false in the VDSettings.xml file");
					mLineIn = ctx->createInputDeviceNode(device); //crashes if linein is present but disabled, doesn't go to catch block
					mAudioName = mPreferredAudioInputDevice;
					mLineInDeviceName = device ? device->getName() : mPreferredAudioInputDevice;
				}
				else {
					mLineIn = ctx->createInputDeviceNode();
					mAudioName = mLineIn->getDevice()->getName();
					mLineInDeviceName = mAudioName;
				}

				CI_LOG_V("mic/line in opened");
				saveLineIn();

				auto scopeLineInFmt = audio::MonitorSpectralNode::Format().fftSize(mFFTWindowSize * 2).windowSize(mFFTWindowSize);// CHECK is * 2 needed
				mMonitorLineInSpectralNode = ctx->makeNode(new audio::MonitorSpectralNode(scopeLineInFmt));
#if defined( CINDER_LINUX )
				// 2026-11-13, first run on the Latitude: connecting opens the PulseAudio input stream
				// (pulse::InputStream::open), which waits for PulseAudio's thread while holding the audio graph's
				// lock; with the output already running, that thread sits in the output's write callback
				// (OutputDeviceNodePulseAudio::renderInputs) waiting for the same lock: deadlock, the app froze
				// before its first frame (black window). Pause the graph while connecting: no output callback then.
				const bool ctxWasEnabled = ctx->isEnabled();
				if (ctxWasEnabled) ctx->disable();
#endif
				mLineIn >> mMonitorLineInSpectralNode;
#if defined( CINDER_LINUX )
				if (ctxWasEnabled) ctx->enable();
#endif
				mLineIn->enable();
				mLineInInitialized = true;
			}
			catch (const std::exception& ex)
			{
				CI_LOG_V("mic/line in crashed");
				//mVDSettings->mMsg = "mic/line in crashed";
				mVDSettings->setErrorMsg(ex.what());
			}
		}
	}

#endif
}

ci::gl::TextureRef VDAnimation::getAudioTexture() {
	mAudioFormat = gl::Texture2d::Format().swizzleMask(GL_RED, GL_RED, GL_RED, GL_ONE).internalFormat(GL_RED);
	//auto ctx = audio::Context::master();

	if (!mWaveInitialized) {
		if (getUseAudio()) {

			preventWaveMonitorCrash(); // at next launch
			try
			{
				//initialize wave monitor
				auto scopeWaveFmt = audio::MonitorSpectralNode::Format().fftSize(mFFTWindowSize * 2).windowSize(mFFTWindowSize);// CHECK is * 2 needed
				mMonitorWaveSpectralNode = ctx->makeNode(new audio::MonitorSpectralNode(scopeWaveFmt));
				ctx->enable();
				mAudioName = "wave";
				saveWaveMonitor();
				mWaveInitialized = true;
			}
			catch (const std::exception& ex)
			{
				CI_LOG_V("wave monitor crashed");
				mVDSettings->setMsg("wave monitor crashed");
				mVDSettings->setErrorMsg(ex.what());
			}
		}
	}
#if (defined( CINDER_MSW ) || defined( CINDER_MAC ) || defined( CINDER_LINUX ))
	if (getUseLineIn() && mLineInInitialized && mMonitorLineInSpectralNode) {
		mMagSpectrum = mMonitorLineInSpectralNode->getMagSpectrum();
	}
	else {
#endif
		if (getUseAudio()) {
			if (isAudioBuffered()) {
				if (mBufferPlayerNode) {
					mMagSpectrum = mMonitorWaveSpectralNode->getMagSpectrum();
				}
			}
			else {
				if (mSamplePlayerNode) {
					mMagSpectrum = mMonitorWaveSpectralNode->getMagSpectrum();
					mPosition = (int)mSamplePlayerNode->getReadPosition();
				}
			}
		}
#if (defined( CINDER_MSW ) || defined( CINDER_MAC ) || defined( CINDER_LINUX ))
	}
#endif
	// an OSC spectrum (Speckthor in Live) wins: the branch below builds everything from the iFreqs it wrote
	if (isOscSpectrum()) mMagSpectrum.clear();
	if (!mMagSpectrum.empty()) {
		mVDUniforms->setUniformValue(mVDUniforms->IMAXVOLUME, 0.0f);
		//maxVolume = 0.0f;//mIntensity
		size_t mDataSize = mMagSpectrum.size();
		if (mDataSize > 0 && mDataSize < mFFTWindowSize + 1) {
			float db;
			unsigned char signal[mFFTWindowSize];
			for (size_t i{ 0 }; i < mDataSize; i++) {
				float f = mMagSpectrum[i];
				db = audio::linearToDecibel(f);
				f = db * mVDUniforms->getUniformValue(mVDUniforms->IAUDIOX);
				if (f > mVDUniforms->getUniformValue(mVDUniforms->IMAXVOLUME))
				{
					mVDUniforms->setUniformValue(mVDUniforms->IMAXVOLUME, f);
				}
				iFreqs[i] = f;
				// update iFreq uniforms 
				if (i == getFreqIndex(0)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ0, f);
				if (i == getFreqIndex(1)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ1, f);
				if (i == getFreqIndex(2)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ2, f);
				if (i == getFreqIndex(3)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ3, f);

				if (i < mFFTWindowSize) {
					int ger = (int)f;
					signal[i] = static_cast<unsigned char>(ger);
				}
			}
			// store it as a 512x2 texture
			mAudioTexture = gl::Texture::create(signal, GL_RED, 32, 1, mAudioFormat);
		}
	}
	else {
		unsigned char signal[mFFTWindowSize];
		float f = 0.0f;
		int ger = 0;
		for (size_t i{ 0 }; i < mFFTWindowSize; i++) {
			if (mUseRandom) {
				// generate random values
				f = (float)(i + 23);
			}
			else {
				// get freqs from Speckthor in VDRouter.cpp
				f = iFreqs[i];
			}
			ger = (int)f;
			signal[i] = static_cast<unsigned char>(ger);

			if (f > mVDUniforms->getUniformValue(mVDUniforms->IMAXVOLUME))
			{
				mVDUniforms->setUniformValue(mVDUniforms->IMAXVOLUME, f);
			}
			// update iFreq uniforms 
			if (i == getFreqIndex(0)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ0, f);
			if (i == getFreqIndex(1)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ1, f);
			if (i == getFreqIndex(2)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ2, f);
			if (i == getFreqIndex(3)) mVDUniforms->setUniformValue(mVDUniforms->IFREQ3, f);
		}

		// store it as a 512x2 texture
		mAudioTexture = gl::Texture::create(signal, GL_RED, 32, 1, mAudioFormat);
		mAudioName = "audio";
	}

	return mAudioTexture;
};
void VDAnimation::resetAnim() {
	for (unsigned int anim{ 1 }; anim < 29; anim++)
	{
		mVDUniforms->setAnim(anim, mVDSettings->ANIM_NONE);
		mVDUniforms->setUniformValue(anim, mVDUniforms->getDefaultUniformValue(anim));
	}
}

void VDAnimation::startLineIn() {
#if (defined( CINDER_MSW ) || defined( CINDER_MAC ) || defined( CINDER_LINUX ))
	if (mLineInInitialized) return;
	bool filePlaying = mSamplePlayerNode && mSamplePlayerNode->isEnabled();
	setUseLineIn(true);
	initLineIn();
	// opened either way; an audio file already playing stays the FFT source
	if (filePlaying) setUseLineIn(false);
	ctx->enable();
#endif
}

void VDAnimation::update() {
	// a song decoded into memory (Linux) goes to its player
	finishAudioDecode();
	// FFT source: an audio file while it plays, the mic once it has ended or been paused (the mic
	// toggle is only overridden on those two transitions, so it can still be switched off by hand).
	// Video audio (Media Foundation) isn't analysed: the mic stays the source while a video plays.
	// While Ableton Live plays, Live has the sound (2026-12-29): the song wav goes on muted, and the FFT comes from the
	// line in (Live's sound reaches it through the sound card's loopback / mix input), as when the file is paused
	bool filePlaying = mSamplePlayerNode && mSamplePlayerNode->isEnabled() && !isLiveClock();
	if (filePlaying && !mAudioFileWasPlaying) {
		setUseLineIn(false);
	}
	else if (!filePlaying && mAudioFileWasPlaying && mLineInInitialized) {
		setUseLineIn(true);
	}
	mAudioFileWasPlaying = filePlaying;

	if (mBadTV[getElapsedFrames()] == 0) {
		// TODO check shaderUniforms["iBadTv"].floatValue = 0.0f;
	}
	else {
		// duration = 0.2
		//timeline().apply(&mVDSettings->iBadTv, 60.0f, 0.0f, 0.2f, EaseInCubic());
		mVDUniforms->setUniformValue(mVDUniforms->IBADTV, 5.0f);
	}

	mVDSettings->iChannelTime[0] = (float)getElapsedSeconds();
	mVDSettings->iChannelTime[1] = (float)(getElapsedSeconds() - 1.0);
	mVDSettings->iChannelTime[2] = (float)(getElapsedSeconds() - 2.0);
	mVDSettings->iChannelTime[3] = (float)(getElapsedSeconds() - 3.0);
	// ITIME
	/*if (mUseTimeWithTempo)
	{
		// Ableton Link from openframeworks SocketIO
		mVDUniforms->setUniformValue(mVDUniforms->ITIME,
			mVDUniforms->getUniformValue(mVDUniforms->ITIME)  *
			mVDUniforms->getUniformValue(mVDUniforms->ISPEED) *
			mVDUniforms->getUniformValue(mVDUniforms->ITIMEFACTOR));
		// sos
		// IBARBEAT = IBAR * 4 + IBEAT
		float current = mVDUniforms->getUniformValue(mVDUniforms->IBARBEAT); // 20210101 was int
		if (current == 426.0f || current == 428.0f || current == 442.0f) {
			mLastBar = 0.0f;
		} //38 to set iStart
		if (mLastBar != mVDUniforms->getUniformValue(mVDUniforms->IBAR)) {
			mLastBar = mVDUniforms->getUniformValue(mVDUniforms->IBAR);
			if (mLastBar < 419.0f && mLastBar > 424.0f) { mVDSettings->iStart = mVDUniforms->getUniformValue(mVDUniforms->ITIME); }
		}
	}
	else
	{*/
	mVDUniforms->setUniformValue(mVDUniforms->ITIME,
		((float)getElapsedSeconds() - mVDUniforms->getUniformValue(mVDUniforms->ISTART)) *
		mVDUniforms->getUniformValue(mVDUniforms->ISPEED) *
		mVDUniforms->getUniformValue(mVDUniforms->ITIMEFACTOR));
	// Ableton Live leads while it plays (setLiveClock), and has the sound (2026-12-29: Live wins over Cinder's song):
	// the song wav goes on muted (the gain is after the spectral node, so the audio texture still moves)
	const bool liveLeads = isLiveClock();
	if (mAudioFileGain) {
		const float gain = liveLeads ? 0.0f : 1.0f;
		if (mAudioFileGain->getValue() != gain) mAudioFileGain->setValue(gain);
	}
	if (liveLeads) {
		const double beats = std::max(0.0, getLiveBeat());
		const float bpm = (float)mLiveBpm;
		mVDUniforms->setTime((float)(beats * 60.0 / mLiveBpm));
		mVDUniforms->setSongPosition((float)beats);
		if (mVDUniforms->getUniformValue(mVDUniforms->IBPM) != bpm) mVDUniforms->setUniformValue(mVDUniforms->IBPM, bpm);
	}
	// the audio file is the clock once played or scrubbed (paused = frozen shaders)
	else if (isAudioFileClock()) {
		const float songTime = (float)mSamplePlayerNode->getReadPositionTime();
		mVDUniforms->setTime(songTime);
		// with the song's tempo, the beat/bar uniforms (and VDUI's Beat/Bar) are the song's position
		// instead of the OSC ones (Transthor), which would otherwise only change while Live plays
		if (mAudioFileBpm > 0.0f) {
			mVDUniforms->setSongPosition(songTime * mAudioFileBpm / 60.0f);
			if (mVDUniforms->getUniformValue(mVDUniforms->IBPM) != mAudioFileBpm) mVDUniforms->setUniformValue(mVDUniforms->IBPM, mAudioFileBpm);
		}
	}
	// sos
	// IBARBEAT = IBAR * 4 + IBEAT
	float current = mVDUniforms->getUniformValue(mVDUniforms->IBARBEAT); // 20210101 was int
	if (current == 426.0f || current == 428.0f || current == 442.0f) {
		mLastBar = 0.0f;
	} //38 to set iStart
	if (mLastBar != mVDUniforms->getUniformValue(mVDUniforms->IBAR)) {
		mLastBar = mVDUniforms->getUniformValue(mVDUniforms->IBAR);
		if (mLastBar < 419.0f && mLastBar > 424.0f) { mVDSettings->iStart = mVDUniforms->getUniformValue(mVDUniforms->ITIME); }
	}
	//}
	// iResolution
	mVDUniforms->setVec3UniformValueByIndex(mVDUniforms->IRESOLUTION, vec3(mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONX), mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONY), 1.0));
	mVDUniforms->setVec2UniformValueByIndex(mVDUniforms->RESOLUTION, vec2(mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONX), mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONY)));
	mVDUniforms->setVec2UniformValueByIndex(mVDUniforms->RENDERSIZE, vec2(mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONX), mVDUniforms->getUniformValue(mVDUniforms->IRESOLUTIONY)));
	mVDUniforms->setVec2UniformValueByIndex(mVDUniforms->IRENDERXY, vec2(mVDUniforms->getUniformValue(mVDUniforms->IRENDERXYX), mVDUniforms->getUniformValue(mVDUniforms->IRENDERXYY)));

	// iDate
	time_t now = time(0);
	struct tm *   t = gmtime(&now);
	mVDUniforms->setVec4UniformValueByIndex(mVDUniforms->IDATE,
		vec4(float(t->tm_year + 1900), float(t->tm_mon + 1), float(t->tm_mday), float(t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec)));
	mVDUniforms->setUniformValue(mVDUniforms->IDATEX, float(t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec));
	mVDUniforms->setUniformValue(mVDUniforms->IDATEY, float(t->tm_hour + 2));
	mVDUniforms->setUniformValue(mVDUniforms->IDATEZ, float(t->tm_sec));
	mVDUniforms->setUniformValue(mVDUniforms->IDATEW, float((t->tm_hour + 2) * 3600 + t->tm_min * 60 + t->tm_sec));
	//CI_LOG_E("sec:" + toString(t->tm_sec) + ", IDATEY:" + toString(mVDUniforms->getUniformValue(mVDUniforms->IDATEY)) + ", IDATEZ:" + toString(mVDUniforms->getUniformValue(mVDUniforms->IDATEZ)) + ", IDATEW:" + toString(mVDUniforms->getUniformValue(mVDUniforms->IDATEW)));


#pragma region animation

	currentTime = mTimer.getSeconds();
	// TODO check bounds
	//if (mAutoBeatAnimation) mVDSettings->liveMeter = maxVolume * 2;

	int time = (int)((currentTime - startTime)*1000000.0);

	int elapsed = (int)(mVDUniforms->getUniformValue(mVDUniforms->IDELTATIME) * 1000000.0);
	int elapsedBeatPerBar = (int)(mVDUniforms->getUniformValue(mVDUniforms->IDELTATIME) /
		(mVDUniforms->getUniformValue(mVDUniforms->IBEATSPERBAR) + 1)*1000000.0);
	/*if (elapsedBeatPerBar > 0)
	{
		double moduloBeatPerBar = (time % elapsedBeatPerBar) / 1000000.0;
		iTempoTimeBeatPerBar = (float)moduloBeatPerBar;
		if (iTempoTimeBeatPerBar < previousTimeBeatPerBar)
		{
			if (shaderUniforms["iPhase"].intValue > shaderUniforms["iBeatsPerBar"].intValue ) shaderUniforms["iPhase"].intValue = 0;
			shaderUniforms["iPhase"].intValue++;
		}
		previousTimeBeatPerBar = iTempoTimeBeatPerBar;
	} */
	if (elapsed > 0)
	{
		double modulo = (time % elapsed) / 1000000.0;
		mVDUniforms->setUniformValue(mVDUniforms->ITEMPOTIME, (float)abs(modulo));

		/* not used shaderUniforms["iDeltaTime"].floatValue = (float)abs(modulo);
		if (shaderUniforms["iTempoTime"].floatValue < previousTime)
		{
			//iBar++;
			//if (mAutoBeatAnimation) mVDSettings->iPhase++;
		}*/
		previousTime = mVDUniforms->getUniformValue(mVDUniforms->ITEMPOTIME);
		// TODO (modulo < 0.1) ? tempoMvg->setNameColor(ColorA::white()) : tempoMvg->setNameColor(UIController::DEFAULT_NAME_COLOR);
		float targetValue = 1.0f;
		for (unsigned int anim{ 1 }; anim < 29; anim++)
		{
			switch (mVDUniforms->getUniformAnim(anim)) {
			case 1: // ANIM_TIME
				mVDUniforms->setUniformValue(anim, (modulo < 0.1f) ? mVDUniforms->getMaxUniformValue(anim) : mVDUniforms->getMinUniformValue(anim));
				break;
			case 2: // ANIM_AUTO
				mVDUniforms->setUniformValue(anim, lmap<float>(mVDUniforms->getUniformValue(mVDUniforms->ITEMPOTIME), 0.00001f,
					mVDUniforms->getUniformValue(mVDUniforms->IDELTATIME), mVDUniforms->getMinUniformValue(anim), mVDUniforms->getMaxUniformValue(anim)));
				break;
			case 3: // ANIM_BASS
				mVDUniforms->setUniformValue(anim, (mVDUniforms->getDefaultUniformValue(anim) + 0.01f) * mVDUniforms->getUniformValue(mVDUniforms->IFREQ0) / 25.0f);
				break;
			case 4: // ANIM_MID
				mVDUniforms->setUniformValue(anim, (mVDUniforms->getDefaultUniformValue(anim) + 0.01f) * mVDUniforms->getUniformValue(mVDUniforms->IFREQ1) / 5.0f);
				break;
			case 5: // ANIM_SMOOTH
				targetValue = mVDUniforms->getTargetUniformValue(anim);
				if (abs(targetValue - mVDUniforms->getUniformValue(anim)) <= 0.006f) {//mVDUniforms->getUniformValue(mVDUniforms->ISMOOTH)) {
					resetUniformAnim(anim);
				}
				else {
					if (mVDUniforms->getUniformValue(anim) > targetValue) {
						mVDUniforms->setUniformValue(anim, (mVDUniforms->getUniformValue(anim) - mVDUniforms->getUniformValue(mVDUniforms->ISMOOTH)/27.0f));
					}
					else if (mVDUniforms->getUniformValue(anim) < targetValue) {
						mVDUniforms->setUniformValue(anim, (mVDUniforms->getUniformValue(anim) + mVDUniforms->getUniformValue(mVDUniforms->ISMOOTH)/27.0f));
					}
					else {
						resetUniformAnim(anim);
					}
				}
				// ANIM_TREBLE mVDUniforms->setUniformValue(anim, (mVDUniforms->getDefaultUniformValue(anim) + 0.01f) * mVDUniforms->getUniformValue(mVDUniforms->IFREQ2) / 2.0f);
				break;
			default:
				// no animation
				break;
			}
		}
		// boolean fx
		for (unsigned int anim{ 86 }; anim < 89; anim++)
		{
			switch (mVDUniforms->getUniformAnim(anim)) {
			case 1: // ANIM_TIME
				mVDUniforms->setUniformValue(anim, (modulo < 0.1f) ? mVDUniforms->getMaxUniformValue(anim) : mVDUniforms->getMinUniformValue(anim));
				break;
			case 2: // ANIM_AUTO
				mVDUniforms->setUniformValue(anim, lmap<float>(mVDUniforms->getUniformValue(mVDUniforms->ITEMPOTIME), 0.00001f,
					mVDUniforms->getUniformValue(mVDUniforms->IDELTATIME), mVDUniforms->getMinUniformValue(anim), mVDUniforms->getMaxUniformValue(anim)));
				break;
			
			
			default:
				// no animation
				break;
			}
		}
		// foreground color vec3 update
		mVDUniforms->setVec3UniformValueByIndex(mVDUniforms->ICOLOR, vec3(mVDUniforms->getUniformValue(mVDUniforms->ICOLORX), mVDUniforms->getUniformValue(mVDUniforms->ICOLORY), mVDUniforms->getUniformValue(mVDUniforms->ICOLORZ)));

		// background color vec3 update
		mVDUniforms->setVec3UniformValueByIndex(mVDUniforms->IBACKGROUNDCOLOR, vec3(mVDUniforms->getUniformValue(mVDUniforms->IBACKGROUNDCOLORX), mVDUniforms->getUniformValue(mVDUniforms->IBACKGROUNDCOLORY), mVDUniforms->getUniformValue(mVDUniforms->IBACKGROUNDCOLORZ)));

		// mouse vec4 update
		mVDUniforms->setVec4UniformValueByIndex(mVDUniforms->IMOUSE, vec4(mVDUniforms->getUniformValue(mVDUniforms->IMOUSEX), mVDUniforms->getUniformValue(mVDUniforms->IMOUSEY), mVDUniforms->getUniformValue(mVDUniforms->IMOUSEZ), mVDUniforms->getUniformValue(mVDUniforms->IMOUSEW)));

		// TODO migrate:
		if (mVDSettings->autoInvert)
		{
			mVDUniforms->setUniformValue(mVDUniforms->IINVERT, (modulo < 0.1) ? 1.0f : 0.0f);
		}
	}
#pragma endregion animation
}
void VDAnimation::resetUniformAnim(unsigned int anim) {
	mVDUniforms->setUniformValue(anim, mVDUniforms->getDefaultUniformValue(anim));
	mVDUniforms->setAnim(anim, mVDSettings->ANIM_NONE);
}
bool VDAnimation::toggleValue(unsigned int aIndex) {
	bool rtn = mVDUniforms->getUniformValue(aIndex);
	rtn = !rtn;
	mVDUniforms->setUniformValue(aIndex, rtn);
	//shaderUniforms[aIndex].boolValue = !shaderUniforms[aIndex].boolValue;
	return rtn;
}
// tempo
void VDAnimation::tapTempo()
{
	startTime = currentTime = mTimer.getSeconds();

	mTimer.stop();
	mTimer.start();

	// check for out of time values - less than 50% or more than 150% of from last "TAP and whole time buffer is going to be discarded....
	if (counter > 2 && (buffer.back() * 1.5 < currentTime || buffer.back() * 0.5 > currentTime))
	{
		buffer.clear();
		counter = 0;
		averageTime = 0;
	}
	if (counter >= 1)
	{
		buffer.push_back(currentTime);
		calculateTempo();
	}
	counter++;
}
void VDAnimation::calculateTempo()
{
	// NORMAL AVERAGE
	double tAverage = 0;
	for (int i{ 0 }; i < buffer.size(); i++)
	{
		tAverage += buffer[i];
	}
	averageTime = (double)(tAverage / buffer.size());
	mVDUniforms->setUniformValue(mVDUniforms->IDELTATIME, (float)averageTime);
	mVDUniforms->setUniformValue(mVDUniforms->IBPM, (float)(60.0 / averageTime));
}

void VDAnimation::setPreferredAudioOutputDevice(const std::string& aPreferredAudioOutputDevice) {
	mPreferredAudioOutputDevice = aPreferredAudioOutputDevice;
	if (mSamplePlayerNode) applyPreferredAudioOutput();
}

void VDAnimation::applyPreferredAudioOutput() {
#if (defined( CINDER_MSW ) || defined( CINDER_MAC ) || defined( CINDER_LINUX ))
	if (mPreferredAudioOutputDevice.empty()) return;
	if (outputDevices.empty() && !refreshAudioDevices()) return;
	ci::audio::DeviceRef device;
	for (auto& out : outputDevices) {
		if (out->getName() == mPreferredAudioOutputDevice) { device = out; break; }
	}
	// older session.json values can be a partial name: same substring match as initLineIn()
	if (!device) {
		for (auto& out : outputDevices) {
			if (out->getName().find(mPreferredAudioOutputDevice) != std::string::npos) { device = out; break; }
		}
	}
	if (!device) {
		CI_LOG_W("audio output device not found: " << mPreferredAudioOutputDevice << ", using the default");
		return;
	}
	auto current = std::dynamic_pointer_cast<audio::OutputDeviceNode>(ctx->getOutput());
	if (current && current->getDevice() == device) return;
	bool wasEnabled = ctx->isEnabled();
	// a device with another sample rate or block size makes setOutput() uninitialize and
	// reinitialize every node. Nodes that aren't auto-enabled (the line in, the file player) keep
	// their "enabled" flag through that, but the line in's WASAPI capture client is recreated
	// stopped, so a later enable() is a no-op and the audio texture stays empty: disable them
	// first, enable them again after
	bool lineInWasEnabled = mLineIn && mLineIn->isEnabled();
	bool playerWasEnabled = mSamplePlayerNode && mSamplePlayerNode->isEnabled();
	if (lineInWasEnabled) mLineIn->disable();
	if (playerWasEnabled) mSamplePlayerNode->disable();
	ctx->disable();
	try {
#if defined( CINDER_LINUX )
		useLargerAudioBlocks(device);
#endif
		ctx->setOutput(ctx->createOutputDeviceNode(device));
		if (mSamplePlayerNode && mAudioFileGain) {
			mAudioFileGain->disconnectAllOutputs();
			mAudioFileGain >> ctx->getOutput();
		}
		CI_LOG_I("audio output device: " << device->getName() << " (" << ctx->getSampleRate() << " Hz, " << ctx->getFramesPerBlock() << " frames per block)");
	}
	catch (const std::exception& ex) {
		CI_LOG_E("could not open audio output device " << device->getName() << ": " << ex.what());
	}
	// the song was resampled to the previous device's rate when loaded: at another rate it plays
	// slower or faster (44.1 kHz data on a 48 kHz device: 9% fast; the reverse: 8% slow and low)
	if (mSourceFile && mSamplePlayerNode && mSourceFile->getSampleRate() != ctx->getSampleRate()) {
		try {
			const double position = mSamplePlayerNode->getReadPositionTime();
			mSourceFile = mSourceFile->cloneWithSampleRate(ctx->getSampleRate());
			if (auto filePlayer = std::dynamic_pointer_cast<audio::FilePlayerNode>(mSamplePlayerNode)) filePlayer->setSourceFile(mSourceFile);
			// Linux plays the song from memory (loadAudioFile()): decode it again at the new rate
			// (still decoding: finishAudioDecode() sees the new rate and decodes again)
			else if (auto bufferPlayer = std::dynamic_pointer_cast<audio::BufferPlayerNode>(mSamplePlayerNode)) { if (!isAudioFileLoading()) bufferPlayer->setBuffer(mSourceFile->loadBuffer()); }
			mSamplePlayerNode->seekToTime(position);
			CI_LOG_I("audio file resampled to " << ctx->getSampleRate() << " Hz for the new output device");
		}
		catch (const std::exception& ex) {
			CI_LOG_E("audio file resample: " << ex.what());
		}
	}
	if (wasEnabled) ctx->enable();
	if (lineInWasEnabled) mLineIn->enable();
	if (playerWasEnabled) mSamplePlayerNode->enable();
#endif
}

void VDAnimation::loadAudioDefaults() {
	if (mMachineId.empty()) {
		mMachineId = machine::getId();
		mMachineName = machine::getName();
	}
	fs::path jsonFile = getAssetPath("") / "audio.json";
	if (!fs::exists(jsonFile)) return;
	try {
		JsonTree json(loadFile(jsonFile));
		if (!json.hasChild("machines")) return;
		for (const auto& m : json.getChild("machines")) {
			if (!m.hasChild("id") || m.getValueForKey<std::string>("id") != mMachineId) continue;
			if (m.hasChild("input")) mDefaultAudioInputDevice = m.getValueForKey<std::string>("input");
			if (m.hasChild("output")) mDefaultAudioOutputDevice = m.getValueForKey<std::string>("output");
			if (m.hasChild("lineInAtStartup")) mLineInAtStartup = m.getValueForKey<bool>("lineInAtStartup");
		}
	}
	catch (const std::exception& ex) {
		CI_LOG_E("audio.json: " << ex.what());
	}
	if (!mDefaultAudioInputDevice.empty()) setPreferredAudioInputDevice(mDefaultAudioInputDevice);
	if (!mDefaultAudioOutputDevice.empty()) setPreferredAudioOutputDevice(mDefaultAudioOutputDevice);
}

void VDAnimation::setDefaultAudioInputDevice(const std::string& aName) {
	mDefaultAudioInputDevice = aName;
	if (!aName.empty()) setPreferredAudioInputDevice(aName);
	saveAudioDefaults();
}

void VDAnimation::setDefaultAudioOutputDevice(const std::string& aName) {
	mDefaultAudioOutputDevice = aName;
	if (!aName.empty()) setPreferredAudioOutputDevice(aName);
	saveAudioDefaults();
}

// rewrites only this machine's entry, keeping the other PCs'
void VDAnimation::saveAudioDefaults() {
	if (mMachineId.empty()) {
		mMachineId = machine::getId();
		mMachineName = machine::getName();
	}
	fs::path jsonFile = getAssetPath("") / "audio.json";
	JsonTree machines = JsonTree::makeArray("machines");
	try {
		if (fs::exists(jsonFile)) {
			JsonTree json(loadFile(jsonFile));
			if (json.hasChild("machines")) {
				for (const auto& m : json.getChild("machines")) {
					if (m.hasChild("id") && m.getValueForKey<std::string>("id") == mMachineId) continue;
					machines.pushBack(m);
				}
			}
		}
	}
	catch (const std::exception& ex) {
		CI_LOG_W("audio.json unreadable, rewriting it: " << ex.what());
	}
	JsonTree entry;
	entry.addChild(JsonTree("id", mMachineId));
	entry.addChild(JsonTree("name", mMachineName));
	entry.addChild(JsonTree("input", mDefaultAudioInputDevice));
	entry.addChild(JsonTree("output", mDefaultAudioOutputDevice));
	// only written when off, so the other PCs' entries stay as they are
	if (!mLineInAtStartup) entry.addChild(JsonTree("lineInAtStartup", false));
	machines.pushBack(entry);
	try {
		JsonTree doc;
		doc.addChild(machines);
		doc.write(writeFile(jsonFile), JsonTree::WriteOptions());
	}
	catch (const std::exception& ex) {
		CI_LOG_E("audio.json save: " << ex.what());
	}
}

#if defined( CINDER_LINUX )
#include "cinder/DataSource.h"
#include "cinder/Url.h"
#include <cstdio>
#include <cstring>
namespace {
	// 2026-11-14, Latitude: the song crashed the app when it reached its end ("uncaught exception cinder::StreamExc").
	// Cinder's Linux loader (audio/linux/FileAudioLoader.cpp) gives libsndfile a read callback that calls
	// IStreamCinder::readData(); IStreamFile throws StreamExc when fewer bytes than asked are left, which libsndfile
	// does at the end of the file, on the FilePlayerNode's reading thread: nothing catches it there. This stream (a
	// plain FILE*) returns a short read instead, like fread; the callback measures what was read with tell(), so it
	// hands libsndfile the right count. Cinder core stays untouched (upstream fix: readDataAvailable in that callback).
	class SafeAudioFileStream : public ci::IStreamCinder {
	public:
		explicit SafeAudioFileStream(const ci::fs::path& aPath) {
			mFile = std::fopen(aPath.string().c_str(), "rb");
			if (mFile) {
				fseeko(mFile, 0, SEEK_END);
				mSize = ftello(mFile);
				fseeko(mFile, 0, SEEK_SET);
			}
			setFileName(aPath);
		}
		~SafeAudioFileStream() override { if (mFile) std::fclose(mFile); }
		bool isOpen() const { return mFile != nullptr; }
		off_t tell() const override { return ftello(mFile); }
		void seekAbsolute(off_t aOffset) override { fseeko(mFile, aOffset, SEEK_SET); }
		void seekRelative(off_t aOffset) override { fseeko(mFile, aOffset, SEEK_CUR); }
		size_t readDataAvailable(void* aDest, size_t aMaxSize) override { return std::fread(aDest, 1, aMaxSize, mFile); }
		off_t size() const override { return mSize; }
		bool isEof() const override { return tell() >= mSize; }
	protected:
		// past the end: zeros, and tell() only moves by what was really read
		void IORead(void* aDest, size_t aSize) override {
			const size_t got = std::fread(aDest, 1, aSize, mFile);
			if (got < aSize) std::memset(static_cast<char*>(aDest) + got, 0, aSize - got);
		}
	private:
		FILE* mFile = nullptr;
		off_t mSize = 0;
	};

	class SafeAudioFileSource : public ci::DataSource {
	public:
		static ci::DataSourceRef create(const ci::fs::path& aPath) { return ci::DataSourceRef(new SafeAudioFileSource(aPath)); }
		// false on purpose: for a file path, Cinder's Linux loader (SourceFileAudioLoader's constructor) opens its own
		// IStreamFile from the path and never calls createStream() (first try, 2026-11-14: still crashed)
		bool isFilePath() override { return false; }
		bool isUrl() override { return false; }
		// a new stream each time: cloneWithSampleRate() and the player's reader open their own
		ci::IStreamRef createStream() override {
			auto stream = std::make_shared<SafeAudioFileStream>(mFilePath);
			if (!stream->isOpen()) throw ci::StreamExc("could not open " + mFilePath.string());
			return stream;
		}
	protected:
		explicit SafeAudioFileSource(const ci::fs::path& aPath) : ci::DataSource(aPath, ci::Url()) { setFilePathHint(aPath); }
		void createBuffer() override { mBuffer = ci::loadStreamBuffer(createStream()); }
	};
}
#endif

bool VDAnimation::loadAudioFile(const std::string& aPath) {
	// several fbos can name the same file: don't reload it
	if (aPath == mLoadedAudioFile && mSamplePlayerNode) return true;
	try {
		if (!fs::exists(aPath)) {
			CI_LOG_W("loadAudioFile: file not found " << aPath);
			return false;
		}
		// the selected output device first: the file is resampled to its rate (loaded at the
		// default device's rate and then played on another, a song ran slow on the Acer)
		applyPreferredAudioOutput();
#if defined( CINDER_LINUX )
		mSourceFile = audio::load(SafeAudioFileSource::create(aPath), ctx->getSampleRate());
#else
		mSourceFile = audio::load(loadFile(aPath), ctx->getSampleRate());
#endif
		if (!mMonitorWaveSpectralNode) {
			auto scopeWaveFmt = audio::MonitorSpectralNode::Format().fftSize(mFFTWindowSize * 2).windowSize(mFFTWindowSize);
			mMonitorWaveSpectralNode = ctx->makeNode(new audio::MonitorSpectralNode(scopeWaveFmt));
		}
		if (mSamplePlayerNode) {
			mSamplePlayerNode->stop();
			mSamplePlayerNode->disconnectAll();
		}
#if defined( CINDER_LINUX )
		// 2026-11-13, Latitude: the FilePlayerNode below (readAsync false) reads and resamples the file synchronously,
		// inside the audio callback; an old dual core can't keep up: crackles, drops, the song sounding slower (PipeWire
		// and the card were fine: a sine from Cinder's NodeBasic sample played clean). On Linux the player reads on its
		// own thread (readAsync true): better, but its small ring buffer starts empty (crackles as a song starts) and
		// runs dry when the frame rate drops below 30 (the reading thread starved). 2026-11-14: decoded into memory
		// instead, on a thread of its own (startAudioDecode()), then played from a BufferPlayerNode: nothing to read
		// while playing. loadBuffer() used to throw at the end of the file: SafeAudioFileSource above fixed that.
		// Play waits until the decode is done (the panes show "Loading...").
		mSamplePlayerNode = ctx->makeNode(new audio::BufferPlayerNode());
		startAudioDecode();
#else
		mSamplePlayerNode = ctx->makeNode(new audio::FilePlayerNode(mSourceFile, false));
#endif
		mSamplePlayerNode->setLoopEnabled(mAudioFileLoop);
		mSamplePlayerNode >> mMonitorWaveSpectralNode;
		if (!mAudioFileGain) {
			mAudioFileGain = ctx->makeNode(new audio::GainNode(1.0f));
			mMonitorWaveSpectralNode->disconnectAllOutputs();
			mMonitorWaveSpectralNode >> mAudioFileGain;
		}
		// the selected output device, not the system default (movies already use it)
		applyPreferredAudioOutput();
		if (!mAudioFileGain->isConnectedToOutput(ctx->getOutput())) {
			mAudioFileGain >> ctx->getOutput();
		}
		// not started: a folder's shaders may not be loaded yet, the fbo's Play button starts it
		// (and resets ITIME). The FFT source switches to the file when it plays (update())
		ctx->enable();
		// getAudioTexture() reads the wave monitor only when the line in is off and the
		// player isn't buffered; mWaveInitialized keeps it from replacing the monitor node
		mAudioBuffered = false;
		mUseAudio = true;
		mWaveInitialized = true;
		mAudioName = fs::path(aPath).filename().string();
		mLoadedAudioFile = aPath;
		mAudioFileClock = false;
		mAudioFileBpm = 0.0f;   // the fbo json that loaded it sets it (VDFboShader::createInputTexture())
		CI_LOG_I("loadAudioFile: loaded (paused) " << aPath);
		return true;
	}
	catch (const std::exception& ex) {
		CI_LOG_E("loadAudioFile: could not open " << aPath << ": " << ex.what());
	}
	return false;
}

void VDAnimation::startAudioDecode() {
	if (!mSourceFile) return;
	auto job = std::make_shared<AudioDecodeJob>();
	job->sampleRate = ctx->getSampleRate();
	// a source of its own (another stream on the file): mSourceFile stays usable here meanwhile
	audio::SourceFileRef source = mSourceFile->cloneWithSampleRate(job->sampleRate);
	// a newer load or decode replaces the job: the old thread finishes into nothing
	mAudioDecodeJob = job;
	CI_LOG_I("audio file: decoding into memory (" << (int)mSourceFile->getNumSeconds() << " s at " << job->sampleRate << " Hz)");
	std::thread([job, source]() {
		try {
			job->buffer = source->loadBuffer();
		}
		catch (const std::exception& ex) {
			job->error = ex.what();
		}
		catch (...) {
			job->error = "unknown error";
		}
		job->done = true;
	}).detach();
}
void VDAnimation::finishAudioDecode() {
	if (!mAudioDecodeJob || !mAudioDecodeJob->done) return;
	std::shared_ptr<AudioDecodeJob> job = mAudioDecodeJob;
	mAudioDecodeJob.reset();
	auto bufferPlayer = std::dynamic_pointer_cast<audio::BufferPlayerNode>(mSamplePlayerNode);
	if (!bufferPlayer) return;
	if (!job->error.empty() || !job->buffer) {
		// played from the file instead, read on its own thread as before
		CI_LOG_E("audio file: decoding failed (" << job->error << "), playing it from the file");
		auto filePlayer = ctx->makeNode(new audio::FilePlayerNode(mSourceFile, true));
		filePlayer->setLoopEnabled(mAudioFileLoop);
		mSamplePlayerNode->disconnectAll();
		mSamplePlayerNode = filePlayer;
		if (mMonitorWaveSpectralNode) mSamplePlayerNode >> mMonitorWaveSpectralNode;
		return;
	}
	// the output device changed meanwhile: decode again at its rate
	if (job->sampleRate != ctx->getSampleRate()) {
		startAudioDecode();
		return;
	}
	bufferPlayer->setBuffer(job->buffer);
	bufferPlayer->setLoopEnabled(mAudioFileLoop);
	CI_LOG_I("audio file: decoded, " << (int)bufferPlayer->getNumSeconds() << " s, " << job->buffer->getNumChannels() << " channels");
}
void VDAnimation::toggleAudioFilePlayPause() {
	if (!mSamplePlayerNode) return;
	// not decoded yet (Linux): the empty player would just reach its end
	if (isAudioFileLoading()) return;
	if (mSamplePlayerNode->isEnabled()) {
		mSamplePlayerNode->stop();
	}
	else {
		// a non-looping file stops by itself at its end: play it again from the start
		if (mSamplePlayerNode->isEof()) mSamplePlayerNode->seek(0);
		mSamplePlayerNode->start();
	}
}
void VDAnimation::cueAudioFile() {
	if (!mSamplePlayerNode) return;
	if (mSamplePlayerNode->isEnabled()) mSamplePlayerNode->stop();
	mSamplePlayerNode->seek(0);
	mAudioFileClock = true;
	mVDUniforms->setTime(0.0f);
}
void VDAnimation::seekAudioFile(double aSeconds) {
	if (!mSamplePlayerNode) return;
	double duration = mSamplePlayerNode->getNumSeconds();
	if (aSeconds < 0.0) aSeconds = 0.0;
	if (aSeconds > duration) aSeconds = duration;
	mSamplePlayerNode->seekToTime(aSeconds);
	// the shaders follow the scrub, even while paused
	mAudioFileClock = true;
	mVDUniforms->setTime((float)aSeconds);
}
void VDAnimation::setAudioFileLoop(bool aLoop) {
	mAudioFileLoop = aLoop;
	if (mSamplePlayerNode) mSamplePlayerNode->setLoopEnabled(aLoop);
}
void VDAnimation::preventLineInCrash() {
	setUseLineIn(false);
	//mVDSettings->save();
}
void VDAnimation::preventWaveMonitorCrash() {
	setUseWaveMonitor(false);
	//mVDSettings->save();
}
void VDAnimation::saveLineIn() {
	setUseLineIn(true);
	//mVDSettings->save();
}
void VDAnimation::saveWaveMonitor() {
	setUseWaveMonitor(true);
	//mVDSettings->save();
}