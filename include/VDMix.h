/*
	VDMix
	Handles mixing shaders.
	Maintains a Fbo list
	Outputs severals Fbos depending on the context: mix 2 shaders or several with weights
*/

#pragma once

#if defined( _WIN32 ) && ! defined( WIN32_LEAN_AND_MEAN )
// must be defined before the first Windows header (pulled in by cinder/app/App.h) is seen,
// otherwise asio/websocketpp later in the translation unit hits "WinSock.h has already been included"
#define WIN32_LEAN_AND_MEAN
#endif
#include "cinder/app/App.h"
#include "cinder/app/RendererGl.h"
#include "cinder/gl/gl.h"
#include "cinder/gl/GlslProg.h"
#include "cinder/JsonTree.h"
#include "cinder/Capture.h"
#include "cinder/Log.h"
#include "cinder/Timeline.h"

// Settings
#include "VDSettings.h"
// Animation
#include "VDAnimation.h"
// Uniforms
#include "VDUniforms.h"
#include "VDGpuTimer.h"
// Fbos
#include "VDFboShader.h"
// videos in the texture pool
#include "VDVideoSource.h"
// Params
#include "VDParams.h"

// Syphon is optional; disabled by default for compatibility with modern macOS toolchains.
#if defined( CINDER_MAC ) && defined( VD_ENABLE_SYPHON )
#include "cinderSyphon.h"
#endif

#include <atomic>
#include <vector>

using namespace ci;
using namespace ci::app;

using namespace videodromm;

namespace videodromm
{
	// stores the pointer to the VDMix instance
	typedef std::shared_ptr<class VDMix> 	VDMixRef;

	class VDMix {
	public:
		VDMix(VDSettingsRef aVDSettings, VDAnimationRef aVDAnimation, VDUniformsRef aVDUniforms);
		static VDMixRef					create(VDSettingsRef aVDSettings, VDAnimationRef aVDAnimation, VDUniformsRef aVDUniforms)
		{
			return std::shared_ptr<VDMix>(new VDMix(aVDSettings, aVDAnimation, aVDUniforms));
		}

		// fbolist
		unsigned int					getFboShaderListSize() {
			return (unsigned int)mFboShaderList.size();
		};
		bool							isFboValid(unsigned int aFboIndex) {
			bool valid = false;
			if (mFboShaderList.size() > 0) {
				valid = mFboShaderList[getValidFboIndex(aFboIndex)]->isValid();
			}
			return valid;

		};
		std::string						getFboMsg(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getFboMsg();
		};
		std::string						getFboError(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getFboError();
		};
		std::string						getFboStatus(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getFboStatus();
		};
		bool							isValidInputTexture(unsigned int aTexIndex = 0) {
			return mFboShaderList[getValidFboIndex(mSelectedFbo)]->isValidInputTexture(aTexIndex);
		};
		unsigned int					getFboMs(unsigned int aTexIndex = 0) {
			return mFboShaderList[getValidFboIndex(mSelectedFbo)]->getFboMs(aTexIndex);
		};
		unsigned int					getFboMsTotal(unsigned int aFboIndex = 0) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getFboMsTotal();
		};

		std::string						getAssetsPath() {
			return mAssetsPath;
		};
		unsigned int					findAvailableIndex(unsigned int aFboShaderIndex, const JsonTree &json);
		bool							setFragmentShaderString(const string& aFragmentShaderString, const std::string& aName = "", unsigned int aFboShaderIndex = 0);
		// sets the fragment shader on exactly aFboShaderIndex (an existing fbo), never creating one
		// like findAvailableIndex does - for callers that already picked a slot (e.g. the folder/shader browser UI)
		bool							setFragmentShaderStringAtIndex(const string& aFragmentShaderString, const std::string& aName, unsigned int aFboShaderIndex);
		// first fbo shader slot (0..7) whose iWeight uniform is 0.0f, i.e. not currently mixed in -
		// used to load a new shader without a sudden change in the rendering
		unsigned int					findFirstZeroWeightFboIndex();

		int								loadFragmentShader(const std::string& aFilePath, unsigned int aFboShaderIndex);
		std::vector<ci::gl::GlslProg::Uniform>			getUniforms(unsigned int aFboIndex = 0) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getUniforms();
		}
		
		void							setSelectedFbo(unsigned int aFboIndex = 0) {
			mSelectedFbo = getValidFboIndex(aFboIndex);
		}
		unsigned int					getSelectedFbo() {
			return mSelectedFbo;
		};
		void							setFboInputTexture(unsigned int aFboIndex, ci::gl::Texture2dRef aTextureRef, const std::string& aName = "") {
			if (mFboShaderList.size() > 0) {
				VDVideoSourceRef video = getVideoSource(aName);
				if (video) mFboShaderList[getValidFboIndex(aFboIndex)]->assignVideoInput(video->getTexture(), aName);
				else mFboShaderList[getValidFboIndex(aFboIndex)]->assignInputTexture(aTextureRef, aName);
			}
		}
		// iChannel1 ("texture1" in the fbo json): a still image only, since a video's texture is
		// replaced as it plays and the audio texture is rebuilt every frame; false when refused.
		// A null texture clears it (the fbo then binds its samplers the old way, see VDFboShader)
		bool							setFboTexture1(unsigned int aFboIndex, ci::gl::Texture2dRef aTextureRef, const std::string& aName = "") {
			if (mFboShaderList.empty()) return false;
			if (aTextureRef && (aName == "audio" || getVideoSource(aName))) return false;
			mFboShaderList[getValidFboIndex(aFboIndex)]->setTexture1(aTextureRef, aName);
			return true;
		}
		std::string						getFboTexture1Name(unsigned int aFboIndex) {
			return mFboShaderList.empty() ? "" : mFboShaderList[getValidFboIndex(aFboIndex)]->getTexture1Name();
		}
		// selects which already-loaded input texture slot is the active one for this fbo
		void							setFboInputTexture(unsigned int aFboIndex, unsigned int aTexIndex) {
			mFboShaderList[getValidFboIndex(aFboIndex)]->setInputTextureIndex(aTexIndex);
		}
		unsigned int					getFboInputTextureIndex(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getInputTextureIndex();
		}
		int								getInputTextureMode(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getInputTextureMode();
		}

		ci::gl::Texture2dRef			getFboInputTexture(unsigned int aTexIndex = 0) {
			return mFboShaderList[getValidFboIndex(mSelectedFbo)]->getInputTexture(aTexIndex);
		}
		std::string						getInputTextureName(unsigned int aFboIndex, unsigned int aTexIndex = 0) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getTextureName(aTexIndex);
		}
		std::string						getFboTextureName(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getTextureName(); // useless or duplic
		};

		int								getFboInputTextureWidth(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getInputTextureWidth();
		};
		int								getFboInputTextureHeight(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getInputTextureHeight();
		};

		void							setFboTextureAudioMode(unsigned int aFboIndex) {
			mFboShaderList[getValidFboIndex(aFboIndex)]->setFboTextureAudioMode();
		}
		void							saveThumbnail(unsigned int aFboIndex) {
			mFboShaderList[getValidFboIndex(aFboIndex)]->saveThumbnail();
		}
		ci::gl::Texture2dRef			getFboInputTextureListItem(unsigned int aFboIndex, unsigned int aTexIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getFboInputTextureListItem(aTexIndex);
		}
		unsigned int					getInputTexturesCount(unsigned int aFboIndex = 0) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getInputTexturesCount();
		}
		// playback controls (sequence/movie), forwarded straight to the fbo - see VDFboShader.h
		bool							isSequence(unsigned int aFboIndex) { return mFboShaderList[getValidFboIndex(aFboIndex)]->isSequence(); }
		bool							isMovie(unsigned int aFboIndex) { return mFboShaderList[getValidFboIndex(aFboIndex)]->isMovie(); }
		// ---- videos: pool sources (VDVideoSource), any fbo can show one (MOVIE mode, input named
		// after the source). The fbo-index playback API below acts on the fbo's video source when it
		// shows one, else on the fbo itself (sequence, audio file)
		VDVideoSourceRef				getVideoSource(const std::string& aName) {
			for (auto& source : mVideoSources) if (source->getName() == aName) return source;
			return nullptr;
		}
		unsigned int					getVideoSourceCount() const { return (unsigned int)mVideoSources.size(); }
		VDVideoSourceRef				getVideoSourceByIndex(unsigned int aIndex) { return aIndex < mVideoSources.size() ? mVideoSources[aIndex] : nullptr; }
		// loads a video into the pool (deduplicated by file name); returns its name, "" on failure
		std::string						addVideoSource(const std::string& aPath, bool aAutoPlay);
		// the audio output changed: reopen every video on the new device (Media Foundation picks
		// it only when a video is opened), keeping position, play state, loop and volume
		void							reloadVideosOnAudioDevice();
		// every frame, before any fbo renders (VDSession::update): loads videos named by fbo jsons,
		// decodes every source, sets each one's volume
		void							updateVideoSources();
		// a folder load: no clock video, no audio file clock, ITIME back to 0 (free-running)
		void							resetClocks();
		// the folder's song, for the WebApp's transport (Cinder plays the sound, the WebApp follows):
		// the audio file (an fbo playing a wav/mp3), else the clock video, else the first video
		// aCommand: "play", "pause" or "seek"; aPosition in seconds (< 0: keep the position)
		void							transport(const std::string& aCommand, double aPosition);
		bool							hasTransportSong();
		bool							isTransportPlaying();
		double							getTransportPosition();
		std::string						getTransportSongName();
		// the song's file (wav/mp3, else the video), for the video export's sound ("" if none)
		std::string						getTransportSongPath();
		// starting a video/audio file pauses every other playing video/audio file (one sound at a time)
		void							togglePlayPauseSource(const std::string& aName);
		float							getVolumeLevel(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) return video->getVolumeLevel();
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getVolumeLevel();
		}
		void							setVolumeLevel(unsigned int aFboIndex, float aLevel) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) video->setVolumeLevel(aLevel);
			else mFboShaderList[getValidFboIndex(aFboIndex)]->setVolumeLevel(aLevel);
		}
		void							togglePlayPause(unsigned int aFboIndex);
		bool							isAudioFile(unsigned int aFboIndex) { return mFboShaderList[getValidFboIndex(aFboIndex)]->isAudioFile(); }
		// its video or song isn't ready to play yet (cueing the first frame, decoding into memory)
		bool							isLoading(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) return video->isLoading();
			return isAudioFile(aFboIndex) && mVDAnimation->isAudioFileLoading();
		}
		float							getAudioBpm(unsigned int aFboIndex) { return mFboShaderList[getValidFboIndex(aFboIndex)]->getAudioBpm(); }
		bool							isPlaying(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) return video->isPlaying();
			return mFboShaderList[getValidFboIndex(aFboIndex)]->isPlaying();
		}
		bool							isLooping(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) return video->isLooping();
			return mFboShaderList[getValidFboIndex(aFboIndex)]->isLooping();
		}
		void							toggleLoop(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) video->toggleLoop();
			else mFboShaderList[getValidFboIndex(aFboIndex)]->toggleLoop();
		}
		void							syncToBeat(unsigned int aFboIndex) { mFboShaderList[getValidFboIndex(aFboIndex)]->syncToBeat(); }
		void							reverse(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) video->toggleReverse();
			else mFboShaderList[getValidFboIndex(aFboIndex)]->reverse();
		}
		bool							isLoadingFromDisk(unsigned int aFboIndex) { return mFboShaderList[getValidFboIndex(aFboIndex)]->isLoadingFromDisk(); }
		void							toggleLoadingFromDisk(unsigned int aFboIndex) { mFboShaderList[getValidFboIndex(aFboIndex)]->toggleLoadingFromDisk(); }
		float							getSpeed(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) return video->getSpeed();
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getSpeed();
		}
		void							setSpeed(unsigned int aFboIndex, float aSpeed) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) video->setSpeed(aSpeed);
			else mFboShaderList[getValidFboIndex(aFboIndex)]->setSpeed(aSpeed);
		}
		int								getPosition(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) return video->getPosition();
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getPosition();
		}
		// a slide: hold image aPosition of fbo aFboIndex's sequence (nothing if that fbo isn't a sequence)
		void							showSequenceFrame(unsigned int aFboIndex, int aPosition) {
			if (aFboIndex < mFboShaderList.size() && mFboShaderList[aFboIndex]->isSequence()) mFboShaderList[aFboIndex]->showSequenceFrame(aPosition);
		}
		// previous (-1) / next (+1) image of fbo aFboIndex's sequence, held
		void							stepSequenceFrame(unsigned int aFboIndex, int aDelta) {
			if (aFboIndex < mFboShaderList.size() && mFboShaderList[aFboIndex]->isSequence()) mFboShaderList[aFboIndex]->stepSequenceFrame(aDelta);
		}
		void							setPlayheadPosition(unsigned int aFboIndex, int aPosition) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) video->setPlayheadPosition(aPosition);
			else mFboShaderList[getValidFboIndex(aFboIndex)]->setPlayheadPosition(aPosition);
		}
		int								getMaxFrame(unsigned int aFboIndex) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) return video->getMaxFrame();
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getMaxFrame();
		}
		// audio-file fbos only: a video's output volume is set by updateVideoSources()
		void							setVideoVolume(unsigned int aFboIndex, float aVolume) {
			if (!videoFor(aFboIndex)) mFboShaderList[getValidFboIndex(aFboIndex)]->setVideoVolume(aVolume);
		}
		float							getVideoVolume(unsigned int aFboIndex) { return mFboShaderList[getValidFboIndex(aFboIndex)]->getVideoVolume(); }
		// muted while its scrub slider is dragged
		void							setScrubbing(unsigned int aFboIndex, bool aScrubbing) {
			if (VDVideoSourceRef video = videoFor(aFboIndex)) video->setScrubbing(aScrubbing);
		}

		std::string						getFboShaderName(unsigned int aFboIndex) {
			return mFboShaderList[getValidFboIndex(aFboIndex)]->getShaderName();
		};
		void							loadImageFile(const std::string& aFile, unsigned int aFboIndex = 0);
		void							loadVideoFile(const std::string& aFile, unsigned int aFboIndex = 0);
		// a drop that landed on no fbo pane: image or video -> shared texture pool (a video paused)
		bool							addDroppedTextureOutsideFbos(const std::string& aFile);
		// removes a pool entry (e.g. a Spout sender that went away); fbos using it keep their ref
		void							unregisterLoadedTexture(const std::string& aName) {
			for (auto it = mLoadedTextures.begin(); it != mLoadedTextures.end(); ++it) {
				if (it->name == aName) { mLoadedTextures.erase(it); return; }
			}
		}
		// drag-and-drop onto an existing fbo's own window - dispatches by extension to
		// loadImageFile/loadVideoFile at that fbo's active slot (0)
		bool							loadTextureIntoFboActiveSlot(unsigned int aFboIndex, const std::string& aFile);
		// shared, deduplicated-by-name pool of every loaded texture (any fbo's own, or dropped
		// standalone) - lets any fbo pick any of them, not just the ones it loaded itself
		void							registerLoadedTexture(const std::string& aName, ci::gl::Texture2dRef aTexture);
		unsigned int					getLoadedTextureCount() { return (unsigned int)mLoadedTextures.size(); }
		ci::gl::Texture2dRef			getLoadedTexture(unsigned int aIndex) { return mLoadedTextures[aIndex].texture; }
		std::string						getLoadedTextureName(unsigned int aIndex) { return mLoadedTextures[aIndex].name; }
		// drag-and-drop that didn't land on any specific fbo window - loads the image standalone
		// and registers it in the pool above, unattached to any fbo until manually assigned via
		// setFboInputTexture(); returns false if the file isn't an image (video needs its own
		// ciWMFVideoPlayer, tied to a specific fbo - no standalone equivalent)
		bool							addStandaloneTexture(const std::string& aFile);

		std::vector<ci::gl::GlslProg::Uniform>	getFboShaderUniforms(unsigned int aFboShaderIndex);
		float							getUniformValueByLocation(unsigned int aFboShaderIndex, unsigned int aLocationIndex);
		void							setUniformValueByLocation(unsigned int aFboShaderIndex, unsigned int aLocationIndex, float aValue);

		unsigned int					createFboShaderTexture(const JsonTree &json, unsigned int aFboIndex = 0, const std::string& aFolder = "");
		ci::gl::TextureRef				getMixetteTexture(unsigned int aFboIndex);
		ci::gl::TextureRef				getRenderedMixetteTexture(unsigned int aFboIndex) { return mMixetteTexture; };
		// GPU time of the last getMixetteTexture(): the active fbos' shaders, then the mixette pass (Fps window)
		const VDGpuTimer&				getGpuTimerFbos() const { return mGpuTimerFbos; }
		const VDGpuTimer&				getGpuTimerMixette() const { return mGpuTimerMixette; }
		int								getRenderedFboCount() const { return mRenderedFboCount; }
		void							clearFboShaderList() {
			mFboShaderList.clear();
		}
		// VDSession::loadFolder: the previous list is taken out before loading a folder, and put
		// back if not a single fbo of the new folder loaded (an empty list breaks every fbo getter)
		VDFboShaderList					takeFboShaderList() { VDFboShaderList list; list.swap(mFboShaderList); return list; }
		void							restoreFboShaderList(VDFboShaderList aList) { mFboShaderList.swap(aList); }
		// after a folder load: video players no fbo shows (or will show: a pending video) are
		// closed and leave the texture pool; they used to pile up, one per video ever loaded
		void							releaseUnusedVideoSources();
		// Previews (fbo panes, the main window's fbo list): an fbo's shader runs at most once per
		// frame (renderFbo()), and a preview reuses it. An fbo the mix doesn't render (weight 0)
		// is rendered for its preview once a second at most: previews aren't worth a shader pass
		// each frame. Before 2026-10-11 every call re-rendered: an active fbo ran 4-5 times a frame.
		ci::gl::TextureRef				getFboRenderedTexture(unsigned int aFboIndex) {
			if (mFboShaderList.size() == 0) return mDefaultTexture;
			const unsigned int idx = getValidFboIndex(aFboIndex);
			ensureRenderClock();
			if (mFboShaderList[idx]->hasRenderedOnce() && ci::app::getElapsedSeconds() - mFboRenderedAt[idx] < PREVIEW_INTERVAL) {
				return mFboShaderList[idx]->getRenderedTexture();
			}
			return renderFbo(idx);
		}
		// live: this frame's render (display mode showing one fbo, a warp showing one fbo)
		ci::gl::TextureRef				getFboTexture(unsigned int aFboIndex) {
			if (mFboShaderList.size() == 0) return mDefaultTexture;
			return renderFbo(getValidFboIndex(aFboIndex));
		}

		
		 
			
		
		
		bool handleMouseDown(MouseEvent event)
		{
			bool handled = false;
			if (mFboShaderList.size() > 0) {
				for (unsigned int i = 0; i < mFboShaderList.size() - 1; i++)
				{
					if (mFboShaderList[i]->handleMouseDown(event)) handled = true;// event.getPos()
				}
			}
			event.setHandled(handled);
			return event.isHandled();			
		}
		bool handleMouseDrag(MouseEvent event)
		{
			if (mFboShaderList.size() == 0) return false;
			for (unsigned int i = 0; i < mFboShaderList.size() - 1; i++)
			{
				mFboShaderList[i]->handleMouseDrag(event);
			}
			return true;
		}
		
		void							selectSenderPanel() {
			if (mFboShaderList.size() == 0) return;
			mFboShaderList[0]->selectSenderPanel();
			/* CI_LOG_E("selectSenderPanel " << (unsigned int)mFboShaderList.size());
			for (size_t i{ 0 }; i < mFboShaderList.size() - 1; i++)
			{
				if (mFboShaderList[i]->getInputTextureMode() == VDTextureMode::SHARED) {
					mFboShaderList[i]->selectSenderPanel();
				}
				
			} */
		};
		void							restore(const fs::path& aFilePath);
	private:
		// Params
		VDParamsRef						mVDParams;
		// Animation
		VDAnimationRef					mVDAnimation;
		// Settings
		VDSettingsRef					mVDSettings;
		// Uniforms
		VDUniformsRef					mVDUniforms;

		//! FboShaders
		VDFboShaderRef					mMixFboShader;
		VDFboShaderRef					mFboShader;
		// maintain a list of fbos specific to this mix
		VDFboShaderList					mFboShaderList;
		unsigned int					mSelectedFbo = 0;
		// shared, deduplicated-by-name pool of every loaded texture - see registerLoadedTexture()
		std::vector<VDTextureStruct>	mLoadedTextures;
		// videos in the pool (see VDVideoSource.h)
		std::vector<VDVideoSourceRef>	mVideoSources;
		// the video whose position is ITIME ("" = none): the folder's video, or the last one played
		std::string						mClockVideo;
		// websocket seeks on a video: at most 4 a second (each restarts the Media Foundation
		// session; a client sending one every 100 ms made it scrub non-stop), the last one kept
		double							mLastTransportSeekAt = 0.0;
		double							mQueuedTransportSeek = -1.0;
		// Ableton Live leads (2026-12-29): the transport video follows Live's timeline (update())
		bool							mVideoFollowsLive = false;
		double							mLastLiveVideoSeekAt = 0.0;
		// renderFbo(): when each fbo last ran its shader (frame number, seconds)
		static constexpr double			PREVIEW_INTERVAL = 1.0;
		std::vector<uint64_t>			mFboRenderedFrame;
		std::vector<double>				mFboRenderedAt;
		void							ensureRenderClock() {
			if (mFboRenderedFrame.size() != mFboShaderList.size()) {
				mFboRenderedFrame.assign(mFboShaderList.size(), UINT64_MAX);
				mFboRenderedAt.assign(mFboShaderList.size(), -100.0);
			}
		}
		// runs the fbo's shader unless it already ran this frame
		ci::gl::TextureRef				renderFbo(unsigned int aIndex) {
			ensureRenderClock();
			const uint64_t frame = ci::app::getElapsedFrames();
			if (mFboRenderedFrame[aIndex] == frame && mFboShaderList[aIndex]->hasRenderedOnce()) return mFboShaderList[aIndex]->getRenderedTexture();
			mFboRenderedFrame[aIndex] = frame;
			mFboRenderedAt[aIndex] = ci::app::getElapsedSeconds();
			return mFboShaderList[aIndex]->getTexture();
		}
		int								audioFileFbo();
		VDVideoSourceRef				transportVideo();
		// the video source an fbo shows, if it shows one
		VDVideoSourceRef				videoFor(unsigned int aFboIndex) {
			if (mFboShaderList.empty()) return nullptr;
			VDFboShaderRef fbo = mFboShaderList[getValidFboIndex(aFboIndex)];
			return fbo->isMovie() ? getVideoSource(fbo->getTextureName(0)) : nullptr;
		}
		// textures
		bool							save();
		gl::Texture::Format				fmt;
		gl::Fbo::Format					fboFmt;
		std::string						mError;
		const unsigned int				MAXSHADERS = 8;
		std::string						mAssetsPath = "";
		fs::path						mixPath;
		unsigned int					getValidFboIndex(unsigned int aFboIndex);
		ci::gl::Texture2dRef			mDefaultTexture; //in case no fbos
		gl::FboRef						mMixetteFbo;
		gl::GlslProgRef					mGlslMixette;
		VDGpuTimer						mGpuTimerFbos;
		VDGpuTimer						mGpuTimerMixette;
		int								mRenderedFboCount = 0;
		ci::gl::Texture2dRef			mMixetteTexture;
		bool							mMixetteEdge = true;	// current wrap of the mixette fbo (iEdge), the format starts clamp to edge
	};
}
