/*
	VDAnimation
	Handles all uniform variables for shaders: index, name, type, bounds and their animation.
*/
// TODO put audio in a separate class
// TODO put timing in separate class?
// TODO implement lazy loading for audio

#pragma once

#include "cinder/Cinder.h"
#if defined( _WIN32 ) && ! defined( WIN32_LEAN_AND_MEAN )
// must be defined before the first Windows header (pulled in by cinder/app/App.h) is seen,
// otherwise asio/websocketpp later in the translation unit hits "WinSock.h has already been included"
#define WIN32_LEAN_AND_MEAN
#endif
#include "cinder/app/App.h"
//!  audio
#include "cinder/audio/Context.h"
#include "cinder/audio/MonitorNode.h"
#include "cinder/audio/Utilities.h"
#include "cinder/audio/Source.h"
#include "cinder/audio/Target.h"
#include "cinder/audio/dsp/Converter.h"
#include "cinder/audio/SamplePlayerNode.h"
#include "cinder/audio/SampleRecorderNode.h"
#include "cinder/audio/NodeEffects.h"
#include "cinder/Rand.h"
//!  json
#include "cinder/JsonTree.h"
#include <atomic>
#include <memory>
//!  Settings
#include "VDSettings.h"
//!  Uniforms
#include "VDUniforms.h"

using namespace ci;
using namespace ci::app;

namespace videodromm
{
	// stores the pointer to the VDAnimation instance
	typedef std::shared_ptr<class VDAnimation> VDAnimationRef;

	class VDAnimation {
	public:
		VDAnimation(VDSettingsRef aVDSettings, VDUniformsRef aVDUniforms);

		static VDAnimationRef			create(VDSettingsRef aVDSettings, VDUniformsRef aVDUniforms)
		{
			return std::shared_ptr<VDAnimation>(new VDAnimation(aVDSettings, aVDUniforms));
		}
		void							update();
		void							resetAnim();
		void							resetUniformAnim(unsigned int anim);
		const int						mBlendModes = 28;
		void							blendRenderEnable(bool render) { mBlendRender = render; };
		// tap tempo
		bool							mUseTimeWithTempo;
		void							toggleUseTimeWithTempo() { mUseTimeWithTempo = !mUseTimeWithTempo; };
		void							useTimeWithTempo() { mUseTimeWithTempo = true; };
		bool							getUseTimeWithTempo() { return mUseTimeWithTempo; };
		float							iTempoTimeBeatPerBar;	
		void							tapTempo();
		// animation
		int								currentScene;
		// keyboard
		bool							handleKeyDown(KeyEvent& event);
		bool							handleKeyUp(KeyEvent& event);
		// audio
		ci::gl::TextureRef				getAudioTexture();
		std::string						getAudioTextureName() { return mAudioName; };
		bool							mLineInInitialized;
		bool							mWaveInitialized;
		audio::InputDeviceNodeRef		mLineIn;
		audio::MonitorSpectralNodeRef	mMonitorLineInSpectralNode;
		audio::MonitorSpectralNodeRef	mMonitorWaveSpectralNode;
		// file player volume, after the wave monitor so the audio texture isn't affected
		audio::GainNodeRef				mAudioFileGain;
		audio::SamplePlayerNodeRef		mSamplePlayerNode;
		audio::SourceFileRef			mSourceFile;
		// Linux (2026-11-14): the song is decoded into memory on a thread of its own, then played from a
		// BufferPlayerNode; null when no decode is running (update() hands the result to the player)
		struct AudioDecodeJob {
			std::atomic<bool>			done{ false };
			audio::BufferRef			buffer;
			std::string					error;
			size_t						sampleRate = 0;
		};
		std::shared_ptr<AudioDecodeJob>	mAudioDecodeJob;
		void							startAudioDecode();
		void							finishAudioDecode();
		std::string						mLoadedAudioFile;
		std::string						mLineInDeviceName;
		bool							mAudioFileLoop = false;
		audio::MonitorSpectralNodeRef	mScopeLineInFmt;
		audio::BufferPlayerNodeRef		mBufferPlayerNode;

		std::vector<float>				mMagSpectrum;

		// number of frequency bands of our spectrum
		static const int				mFFTWindowSize = 32; 
		float							iFreqs[mFFTWindowSize];
		int								mPosition;
		std::string						mAudioName;
		void							preventLineInCrash(); // at next launch
		void							saveLineIn();
		void							preventWaveMonitorCrash(); // at next launch
		void							saveWaveMonitor();
		bool							getUseAudio() {
			return mUseAudio;
		};
		bool							getUseLineIn() {
			return mUseLineIn;
		};
		void							setUseLineIn(bool useLineIn = true) {
			mUseLineIn = useLineIn;
		};
		void							toggleUseLineIn() { 
			mUseLineIn = !mUseLineIn; 
			if (!mLineInInitialized && mUseLineIn) {
				initLineIn();
			}
		};
		void							setPreferredAudioInputDevice(const std::string& aPreferredAudioInputDevice) {
			mPreferredAudioInputDevice = aPreferredAudioInputDevice;
		};
		// also moves an audio file that's already playing to that device
		void							setPreferredAudioOutputDevice(const std::string& aPreferredAudioOutputDevice);
		// per-PC default devices, kept in assets/audio.json under this machine's id (VDMachine.h),
		// since the assets folder is shared between PCs whose devices differ. Applied at startup,
		// over session.json's last selection.
		void							loadAudioDefaults();
		// false: this PC doesn't open the mic/line in at startup ("lineInAtStartup": false in its
		// audio.json entry, e.g. a test Mac where opening the input hangs in CoreAudio); Mic In still works
		bool							isLineInAtStartup() const { return mLineInAtStartup; }
		std::string						getDefaultAudioInputDevice() const { return mDefaultAudioInputDevice; }
		std::string						getDefaultAudioOutputDevice() const { return mDefaultAudioOutputDevice; }
		// empty clears the default; a non-empty name also selects it
		void							setDefaultAudioInputDevice(const std::string& aName);
		void							setDefaultAudioOutputDevice(const std::string& aName);
		std::string						getMachineName() const { return mMachineName; }
		std::string						getMachineId() const { return mMachineId; }
		std::string						getPreferredAudioInputDevice() { return mPreferredAudioInputDevice; };
		std::string						getPreferredAudioOutputDevice() { return mPreferredAudioOutputDevice; };
		// (re)enumerates the system's audio input/output devices into inputDevices/outputDevices,
		// without opening any of them - lets the UI list devices before initLineIn() actually opens
		// one. Returns false if enumeration isn't supported on this platform or crashed (Windows only,
		// see safeGetAudioDevices' comment in VDAnimation.cpp).
		bool							refreshAudioDevices();
		std::vector<std::string>		getAudioInputDeviceNames();
		std::vector<std::string>		getAudioOutputDeviceNames();
		void							initLineIn();
		// opens the mic/line in (preferred input, else the system default) at startup; it becomes
		// the FFT source unless an audio file is already playing
		void							startLineIn();
		// what the audio texture / iFreq* currently analyse: "mic: <device>", "file: <name>" or "silent"
		std::string						getAudioSourceLabel() {
			if (getUseLineIn() && mLineInInitialized) return "mic: " + mLineInDeviceName;
			if (mSamplePlayerNode && mSamplePlayerNode->isEnabled()) return "file: " + ci::fs::path(mLoadedAudioFile).filename().string();
			return "silent";
		}
		void							setUseWaveMonitor(bool useWaveMonitor) {
			mUseAudio = useWaveMonitor;
		};
		bool							getUseWaveMonitor() { return mUseAudio; };
		// plays a wav/mp3 file once (or looping, see setAudioFileLoop) through the wave monitor,
		// so the audio texture and iFreq* uniforms follow it; reloading the file already loaded is a no-op
		bool							loadAudioFile(const std::string& aPath);
		bool							isAudioFileLoaded() { return (bool)mSamplePlayerNode; };
		void							setAudioFileVolume(float aVolume) { if (mAudioFileGain) mAudioFileGain->setValue(aVolume); }
		bool							isAudioFilePlaying() { return mSamplePlayerNode && mSamplePlayerNode->isEnabled(); };
		// still being decoded into memory (Linux): Play waits, the panes show "Loading..."
		bool							isAudioFileLoading() { return (bool)mAudioDecodeJob; };
		// pauses, resumes, or restarts from the beginning once the file has played to its end
		void							toggleAudioFilePlayPause();
		bool							isAudioFileLooping() { return mAudioFileLoop; };
		void							setAudioFileLoop(bool aLoop);
		// audio file clock: once the file is played or scrubbed, ITIME is its play position (seconds),
		// so pausing freezes the shaders and scrubbing moves them with the sound. Released by
		// VDUniforms::resetTime() users (a video or sequence Play) via setAudioFileClock(false)
		bool							isAudioFileClock() { return mAudioFileClock && mSamplePlayerNode; }
		void							setAudioFileClock(bool aClock) { mAudioFileClock = aClock; }
		// the song's tempo (fbo json "bpm"), 0 = unknown: while the file is the clock, iBar/iBeat/
		// iBarBeat and iBpm follow its position (update())
		void							setAudioFileBpm(float aBpm) { mAudioFileBpm = aBpm; }
		// Ableton Live leads (2026-12-11, studies/time-sync.md): TSWebsocketServer's {"event":"clock","from":"live"}
		// (Link + Live's song position), 10 a second while Live plays. While Live plays, ITIME = Live's song seconds and
		// iBar/iBeat/iBarBeat/iBpm follow Live (update()). Live wins (2026-12-29): it has the sound, so the song wav is
		// muted (its gain; it keeps feeding the audio texture), the videos too, and the folder's video follows Live's
		// timeline (VDMix::update())
		void							setLiveClock(bool aPlaying, double aBeat, double aBpm) {
			mLivePlaying = aPlaying; mLiveBeat = aBeat; mLiveBpm = aBpm; mLiveAt = ci::app::getElapsedSeconds();
		}
		// Live plays and its clock is fresh (the server sends at least every 2 s)
		// a spectrum over OSC (/Spectrum, 32 floats, e.g. the Speckthor Max for Live device on Live's master): while
		// one arrived less than 0.5 s ago, it replaces Cinder's own FFT (iFreqs, iFreq0-3 and the "audio" texture)
		void							oscSpectrumReceived() { mOscSpectrumAt = ci::app::getElapsedSeconds(); }
		bool							isOscSpectrum() { return ci::app::getElapsedSeconds() - mOscSpectrumAt < 0.5; }
		double							mOscSpectrumAt = -10.0;
		bool							isLiveClock() { return mLivePlaying && mLiveBpm > 0.0 && ci::app::getElapsedSeconds() - mLiveAt < 5.0; }
		// Live's beat now (from Live's bar 1 = 0), extrapolated since the last message
		double							getLiveBpm() { return mLiveBpm; }
		// Live's song seconds now (from Live's bar 1)
		double							getLiveSeconds() { return mLiveBpm > 0.0 ? std::max(0.0, getLiveBeat()) * 60.0 / mLiveBpm : 0.0; }
		double							getLiveBeat() { return mLiveBeat + (mLivePlaying ? (ci::app::getElapsedSeconds() - mLiveAt) * mLiveBpm / 60.0 : 0.0); }
		float							getAudioFileBpm() { return mAudioFileBpm; }
		double							getAudioFilePosition() { return mSamplePlayerNode ? mSamplePlayerNode->getReadPositionTime() : 0.0; }
		double							getAudioFileDuration() { return mSamplePlayerNode ? mSamplePlayerNode->getNumSeconds() : 0.0; }
		// full path of the loaded wav/mp3 ("" if none)
		std::string						getLoadedAudioFile() { return mSamplePlayerNode ? mLoadedAudioFile : std::string(); }
		void							seekAudioFile(double aSeconds);
		// paused at 0 with ITIME at 0 and following it: a folder load or a dropped file waits for Play
		void							cueAudioFile();
		void							toggleUseWaveMonitor() { mUseAudio = !mUseAudio; };


		// audio
		bool							isAudioBuffered() { return mAudioBuffered; };
		void							toggleAudioBuffered() {
			mAudioBuffered = !mAudioBuffered; 
		};
		bool							getUseRandom() { return mUseRandom; };
		void							toggleUseRandom() { mUseRandom = !mUseRandom; };

		// shaders
		int								getUniformTypeByName(const std::string& aName) {
			return mVDUniforms->getUniformTypeByName(aName);
		}
		bool							isExistingUniform(const std::string& aName) { 
			return mVDUniforms->isExistingUniform(aName); 
		};
		
		int								getUniformIndexForName(const std::string& aName) {
			return mVDUniforms->getUniformIndexForName(aName);
			//return shaderUniforms[stringToIndex(aName)].index;
		};
		bool							toggleValue(unsigned int aIndex);

		void							setAnim(unsigned int aCtrl, unsigned int aAnim) {
			mVDUniforms->setAnim(aCtrl, aAnim);
		}
		unsigned int					getAnim(unsigned int aCtrl) {
			return mVDUniforms->getAnim(aCtrl);
		}
		unsigned int					getBlendModesCount() { return mBlendModes; };
		bool							renderBlend() { return mBlendRender; };

		// timed animation
		unsigned int					getFreqIndexSize() { return (unsigned int)freqIndexes.size(); };
		unsigned int					getFreqIndex(unsigned int aFreqIndex) { return (unsigned int)freqIndexes[aFreqIndex]; };
		void							setFreqIndex(unsigned int aFreqIndex, unsigned int aFreq) { freqIndexes[aFreqIndex] = aFreq; };
		//float							getFreq(unsigned int aFreqIndex) { return iFreqs[freqIndexes[aFreqIndex]]; };
	
	private:
		// Settings
		VDSettingsRef					mVDSettings;
		VDUniformsRef					mVDUniforms;
		// Audio
		ci::audio::Context				*ctx = audio::Context::master();
		std::vector<ci::audio::DeviceRef> inputDevices;
		std::vector<ci::audio::DeviceRef> outputDevices;
		std::string						mPreferredAudioInputDevice;
		std::string						mPreferredAudioOutputDevice;
		std::string						mDefaultAudioInputDevice;
		bool							mLineInAtStartup = true;
		std::string						mDefaultAudioOutputDevice;
		std::string						mMachineId;
		std::string						mMachineName;
		void							saveAudioDefaults();
		// routes the audio context's output (the audio file player) to mPreferredAudioOutputDevice,
		// as movies already are (ciWMFVideoPlayer gets the device name directly)
		void							applyPreferredAudioOutput();
		bool							mUseAudio = true;
		bool							mUseRandom = false;
		bool							mUseLineIn = false;
		// FFT source follows the audio file: file playing -> file, file ended/paused -> mic (update())
		bool							mAudioFileWasPlaying = false;
		bool							mAudioFileClock = false;
		float							mAudioFileBpm = 0.0f;
		bool							mLivePlaying = false;
		double							mLiveBeat = 0.0;
		double							mLiveBpm = 0.0;
		double							mLiveAt = -100.0;
		std::map<int, int>				freqIndexes;
		bool							mAudioBuffered = false;
		ci::gl::TextureRef				mAudioTexture;
		gl::Texture2d::Format			mAudioFormat;
		//unsigned char					dTexture[256];// MUST be < mWindowSize

		// shaders
		ci::JsonTree					uniformToJson(int i);

		// time
		ci::Timer						mTimer;
		std::deque <double>				buffer;
		void							calculateTempo();
		int								counter;
		double							averageTime;
		double							currentTime;
		double							startTime;
		float							previousTime;
		float							previousTimeBeatPerBar;
		float							mLastBar = 0.0f; // 20210101 was int
		std::unordered_map<int, float>	mBadTV;
		bool							mBlendRender;
		
	};
}
