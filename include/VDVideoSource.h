#pragma once
#include "cinder/Cinder.h"
#if defined( _WIN32 ) && ! defined( WIN32_LEAN_AND_MEAN )
// must be defined before the first Windows header (pulled in by cinder/app/App.h) is seen,
// otherwise asio/websocketpp later in the translation unit hits "WinSock.h has already been included"
#define WIN32_LEAN_AND_MEAN
#endif
#include "cinder/app/App.h"
#include "cinder/gl/gl.h"
#include "cinder/Log.h"
#include "cinder/Filesystem.h"
#if defined( CINDER_MSW )
// WIN32_LEAN_AND_MEAN leaves OLE automation (V_VT...) out of windows.h; the player's
// Media Foundation headers (propvarutil.h) need it
#include <ole2.h>
#include "ciWMFVideoPlayer.h"
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
// AVFoundation (QuickTimeGlImplAvf), part of libcinder: no extra block
#include "cinder/qtime/QuickTimeGl.h"
#endif
#include <algorithm>
#include <memory>
#include <string>

namespace videodromm
{
	// A video in the shared texture pool (VDMix): its own player, independent of any fbo. Fbos
	// only reference its texture (a plain GL_TEXTURE_2D, stable for the source's lifetime), so
	// several fbos can show it, and it keeps playing when an fbo switches to another input.
	// Windows: Media Foundation (Cinder-WMFVideo). Mac: AVFoundation (ci::qtime::MovieGl, no audio
	// device choice: the video's sound goes to the default output). Linux (2026-11-14): the same
	// ci::qtime::MovieGl, on GStreamer. create() returns nullptr elsewhere.
	typedef std::shared_ptr<class VDVideoSource> VDVideoSourceRef;

	class VDVideoSource {
	public:
		// aAudioDevice: output device name for the video's sound (VDAnimation's preferred output)
		static VDVideoSourceRef create(const std::string& aPath, const std::string& aAudioDevice, const ci::ivec2& aSize, bool aAutoPlay) {
#if defined( CINDER_MSW ) || defined( CINDER_MAC ) || defined( CINDER_LINUX )
			VDVideoSourceRef source(new VDVideoSource());
			if (source->load(aPath, aAudioDevice, aSize, aAutoPlay)) return source;
#endif
			return nullptr;
		}
		// basename, the pool entry's name
		const std::string&		getName() const { return mName; }
		const std::string&		getPath() const { return mPath; }
		const std::string&		getAudioDevice() const { return mAudioDevice; }
		// position to restore once the video is open and showing (a reload on another audio device)
		void					seekWhenReady(float aSeconds) { mPendingSeek = aSeconds; }
		ci::gl::Texture2dRef	getTexture() const { return mBlitFbo ? mBlitFbo->getColorTexture() : nullptr; }

		// decodes and copies the current frame, every frame (VDMix::updateVideoSources)
		void update() {
#if defined( CINDER_MSW )
			mVideo.update();
			// not autoplaying: once the video is open (a folder load opens it asynchronously, and a
			// play()/pause() issued before that is turned into a delayed play by the player), play
			// it muted until its first frame is decoded, then pause
			if (mCue == CUE_WAIT && mVideo.isStopped()) {
				mVideo.setVolume(0.0f);
				mVideo.play();
				mCue = CUE_PLAYING;
			}
			else if (mCue == CUE_PLAYING && mVideo.isPlaying() && mVideo.hasTexture()) {
				mVideo.pause();
				endCue();
			}
			if (mPendingSeek >= 0.0f && mCue == CUE_DONE && mVideo.hasTexture() && (mVideo.isPlaying() || mVideo.isPaused())) {
				mVideo.setPosition(mPendingSeek);
				mPendingSeek = -1.0f;
			}
			if (mReversed && mVideo.isPlaying()) {
				// native negative-rate playback isn't reliable on this backend: step backward by hand
				float fps = mVideo.getFrameRate();
				if (fps > 0.0f) {
					float newPos = mVideo.getPosition() - (1.0f / fps);
					if (newPos < 0.0f) newPos = mVideo.isLooping() ? (mVideo.getDuration() + newPos) : 0.0f;
					mVideo.setPosition(newPos);
				}
			}
			if (!mVideo.hasTexture() || !mBlitShader || !mBlitFbo) return;
			// the player's texture is GL_TEXTURE_RECTANGLE: blit it into a plain GL_TEXTURE_2D for
			// every shader (sampler2D, normalized UVs). The DX/GL interop object must be locked
			// around any GL access, or the GL side never sees the decoded frames (black texture)
			ci::gl::TextureRef rectTex = mVideo.getTexture();
			// fails once the player is closed (app quit: the window's close signal shuts it down)
			if (!mVideo.lockSharedTexture()) return;
			{
				ci::gl::ScopedFramebuffer scopedFbo(mBlitFbo);
				ci::gl::ScopedViewport scopedViewport(ci::ivec2(0), mBlitFbo->getSize());
				ci::gl::ScopedMatrices scopedMatrices;
				ci::gl::setMatricesWindow(mBlitFbo->getSize());
				rectTex->bind(0);
				ci::gl::ScopedGlslProg scopedShader(mBlitShader);
				mBlitShader->uniform("uSampler", 0);
				mBlitShader->uniform("uVideoSize", ci::vec2((float)rectTex->getWidth(), (float)rectTex->getHeight()));
				// Y span swapped: the decoded frame is top-down (loadTopDown(true) in ciWMFVideoPlayer)
				ci::gl::drawSolidRect(ci::Rectf(0, (float)mBlitFbo->getHeight(), (float)mBlitFbo->getWidth(), 0));
				rectTex->unbind(0);
			}
			mVideo.unlockSharedTexture();
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			if (!mMovie) return;
			// not autoplaying: once the player exists (it loads asynchronously, and setVolume() before
			// that is ignored), play it muted until its first frame is decoded, then pause at 0
			if (mCue == CUE_WAIT && mMovie->getCurrentTime() >= 0.0f) {
				mMovie->setVolume(0.0f);
				mMovie->play();
				mCue = CUE_PLAYING;
			}
			// pulls the frame for the current time, if a new one is decoded
			ci::gl::TextureRef rectTex = mMovie->getTexture();
			if (mCue == CUE_PLAYING && rectTex) {
				mMovie->stop();
				mMovie->seekToTime(0.0f);
				endCue();
			}
			if (mPendingSeek >= 0.0f && mCue == CUE_DONE && rectTex) {
				mMovie->seekToTime(mPendingSeek);
				mPendingSeek = -1.0f;
			}
			if (mReversed && mMovie->isPlaying()) {
				// same hand stepping as on Windows
				float fps = mMovie->getFramerate();
				if (fps > 0.0f) {
					float newPos = mMovie->getCurrentTime() - (1.0f / fps);
					if (newPos < 0.0f) newPos = mLoop ? (mMovie->getDuration() + newPos) : 0.0f;
					mMovie->seekToTime(newPos);
				}
			}
			if (!rectTex || !mBlitShader || !mBlitFbo) return;
			// GL_TEXTURE_RECTANGLE (IOSurface) into a plain GL_TEXTURE_2D, like on Windows; no interop lock
			{
				ci::gl::ScopedFramebuffer scopedFbo(mBlitFbo);
				ci::gl::ScopedViewport scopedViewport(ci::ivec2(0), mBlitFbo->getSize());
				ci::gl::ScopedMatrices scopedMatrices;
				ci::gl::setMatricesWindow(mBlitFbo->getSize());
				rectTex->bind(0);
				ci::gl::ScopedGlslProg scopedShader(mBlitShader);
				mBlitShader->uniform("uSampler", 0);
#if defined( CINDER_MAC )
				mBlitShader->uniform("uVideoSize", ci::vec2((float)rectTex->getWidth(), (float)rectTex->getHeight()));
#endif
				// Y span swapped: AVFoundation's frame is top-down too (setTopDown(true) in QuickTimeGlImplAvf), and
				// GStreamer's on Linux (setTopDown() in GstPlayer)
				ci::gl::drawSolidRect(ci::Rectf(0, (float)mBlitFbo->getHeight(), (float)mBlitFbo->getWidth(), 0));
				rectTex->unbind(0);
			}
#endif
		}

		bool isPlaying() {
#if defined( CINDER_MSW )
			return mVideo.isPlaying();
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			return mMovie && mMovie->isPlaying();
#else
			return false;
#endif
		}
		void play() {
			endCue();
#if defined( CINDER_MSW )
			// a non-looping video pauses on its last frame: play it again from the start
			if (mVideo.getDuration() > 0.0f && mVideo.getPosition() >= mVideo.getDuration() - 0.05f) mVideo.setPosition(0.0f);
			mVideo.play();
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			if (!mMovie) return;
			if (mMovie->getDuration() > 0.0f && mMovie->getCurrentTime() >= mMovie->getDuration() - 0.05f) mMovie->seekToTime(0.0f);
			mMovie->play();
			// AVPlayer's play() runs at rate 1
			if (mSpeed != 1.0f) mMovie->setRate(mSpeed);
#endif
		}
		void pause() {
			endCue();
#if defined( CINDER_MSW )
			if (mVideo.isPlaying()) mVideo.pause();
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			if (mMovie && mMovie->isPlaying()) mMovie->stop();
#endif
		}
		void togglePlayPause() { if (isPlaying()) pause(); else play(); }
		// still opening or cueing its first frame (the panes' Play shows "Loading...", 2026-11-14)
		bool isLoading() const { return mCue != CUE_DONE; }
		bool isLooping() const { return mLoop; }
		void toggleLoop() {
			mLoop = !mLoop;
#if defined( CINDER_MSW )
			mVideo.setLoop(mLoop);
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			if (mMovie) mMovie->setLoop(mLoop);
#endif
		}
		bool isReversed() const { return mReversed; }
		void toggleReverse() { mReversed = !mReversed; }
		float getSpeed() {
#if defined( CINDER_MSW )
			return mVideo.getSpeed();
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			return mSpeed;
#else
			return 1.0f;
#endif
		}
		void setSpeed(float aSpeed) {
#if defined( CINDER_MSW )
			// many codecs reject a non-1.0 rate unless thinning (dropping delta frames) is enabled
			if (!mVideo.setSpeed(aSpeed, false) && !mVideo.setSpeed(aSpeed, true) && !mSpeedWarningLogged) {
				mSpeedWarningLogged = true;
				CI_LOG_W("video " << mName << ": setSpeed(" << aSpeed << ") rejected by the codec, with and without thinning");
			}
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			mSpeed = aSpeed;
			// a non-zero rate also starts AVPlayer: only applied while playing (play() applies it otherwise)
			if (mMovie && mMovie->isPlaying() && !mMovie->setRate(aSpeed) && !mSpeedWarningLogged) {
				mSpeedWarningLogged = true;
				CI_LOG_W("video " << mName << ": setSpeed(" << aSpeed << ") not supported by this file");
			}
#endif
		}
		// volume level (texture/fbo pane slider); VDMix applies level x the highest weight of the
		// fbos showing it, 0 while scrubbing
		float getVolumeLevel() const { return mVolumeLevel; }
		void setVolumeLevel(float aLevel) { mVolumeLevel = ci::math<float>::clamp(aLevel, 0.0f, 1.0f); }
		// pauses while the scrub slider is held (a seek restarts the session, so muting alone still
		// let sound through), resumes on release if it was playing
		void setScrubbing(bool aScrubbing) {
			if (aScrubbing == mScrubbing) return;
			mScrubbing = aScrubbing;
			if (aScrubbing) {
				mResumeAfterScrub = isPlaying();
				if (mResumeAfterScrub) pause();
			}
			else if (mResumeAfterScrub) {
				mResumeAfterScrub = false;
				play();
			}
		}
		bool isScrubbing() const { return mScrubbing; }
		void setOutputVolume(float aVolume) {
#if defined( CINDER_MSW )
			// silent while cueing the first frame
			if (mCue != CUE_DONE) return;
			// only on change: every frame otherwise
			if (aVolume != mOutputVolume) {
				mOutputVolume = aVolume;
				mVideo.setVolume(aVolume);
			}
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			if (mCue != CUE_DONE || !mMovie) return;
			if (aVolume != mOutputVolume) {
				mOutputVolume = aVolume;
				mMovie->setVolume(aVolume);
			}
#endif
		}
		// length in seconds, 0 while unknown (Ableton Live's timeline past the video's end, VDMix::update())
		float getDurationSeconds() {
#if defined( CINDER_MSW )
			return std::max(0.0f, mVideo.getDuration());
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			return mMovie ? std::max(0.0f, mMovie->getDuration()) : 0.0f;
#else
			return 0.0f;
#endif
		}
		// play position in seconds: the shader clock (ITIME) while this video is the folder's clock
		float getPositionSeconds() {
#if defined( CINDER_MSW )
			return mVideo.getPosition();
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			// -1 before the player exists
			return mMovie ? std::max(0.0f, mMovie->getCurrentTime()) : 0.0f;
#else
			return 0.0f;
#endif
		}
		int getPosition() {
#if defined( CINDER_MSW )
			float fps = mVideo.getFrameRate();
			return fps > 0.0f ? (int)(mVideo.getPosition() * fps + 0.5f) : 0;
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			float fps = mMovie ? mMovie->getFramerate() : 0.0f;
			return fps > 0.0f ? (int)(getPositionSeconds() * fps + 0.5f) : 0;
#else
			return 0;
#endif
		}
		void setPositionSeconds(float aSeconds) {
#if defined( CINDER_MSW )
			mVideo.setPosition(std::max(0.0f, aSeconds));
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			if (mMovie) mMovie->seekToTime(std::max(0.0f, aSeconds));
#endif
		}
		void setPlayheadPosition(int aFrame) {
#if defined( CINDER_MSW )
			float fps = mVideo.getFrameRate();
			if (fps > 0.0f) mVideo.setPosition(aFrame / fps);
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			float fps = mMovie ? mMovie->getFramerate() : 0.0f;
			if (fps > 0.0f) mMovie->seekToTime(aFrame / fps);
#endif
		}
		int getMaxFrame() {
#if defined( CINDER_MSW )
			float fps = mVideo.getFrameRate();
			return fps > 0.0f ? (int)(mVideo.getDuration() * fps + 0.5f) : 0;
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
			float fps = mMovie ? mMovie->getFramerate() : 0.0f;
			return fps > 0.0f ? (int)(mMovie->getDuration() * fps + 0.5f) : 0;
#else
			return 0;
#endif
		}

	private:
		VDVideoSource() = default;
#if defined( CINDER_MSW )
		bool load(const std::string& aPath, const std::string& aAudioDevice, const ci::ivec2& aSize, bool aAutoPlay) {
			mPath = aPath;
			mAudioDevice = aAudioDevice;
			mName = ci::fs::path(aPath).filename().string();
			if (!mVideo.loadMovie(aPath, aAudioDevice)) {
				CI_LOG_E("video " << aPath << " could not be loaded");
				return false;
			}
			mVideo.setLoop(mLoop);
			// WMF only presents a frame once the session has started: when not autoplaying, update()
			// cues the first frame (muted play, pause on the first decoded frame)
			if (aAutoPlay) mVideo.play();
			else mCue = CUE_WAIT;
			try {
				mBlitShader = ci::gl::GlslProg::create(ci::gl::GlslProg::Format()
					.vertex(ci::app::loadAsset("video_texture.vs.glsl"))
					.fragment(ci::app::loadAsset("video_texture.fs.glsl")));
			}
			catch (const std::exception& ex) {
				CI_LOG_E("video blit shader: " << ex.what());
			}
			mBlitFbo = ci::gl::Fbo::create(aSize.x, aSize.y, ci::gl::Fbo::Format());
			return true;
		}
		ciWMFVideoPlayer		mVideo;
#elif defined( CINDER_MAC ) || defined( CINDER_LINUX )
		bool load(const std::string& aPath, const std::string& aAudioDevice, const ci::ivec2& aSize, bool aAutoPlay) {
			mPath = aPath;
			mAudioDevice = aAudioDevice;
			mName = ci::fs::path(aPath).filename().string();
			try {
				// AVFoundation loads the asset asynchronously; an unreadable file throws here or never plays
				mMovie = ci::qtime::MovieGl::create(ci::fs::path(aPath));
			}
			catch (const std::exception& ex) {
				CI_LOG_E("video " << aPath << " could not be loaded: " << ex.what());
				return false;
			}
			catch (...) {
				CI_LOG_E("video " << aPath << " could not be loaded");
				return false;
			}
			if (!mMovie) return false;
			mMovie->setLoop(mLoop);
			// play() before the player is ready is kept and applied once it is
			if (aAutoPlay) mMovie->play();
			else mCue = CUE_WAIT;
			try {
#if defined( CINDER_LINUX )
				// 2026-11-14: GStreamer's frame (Cinder's GstPlayer) is a plain GL_TEXTURE_2D, not a rectangle one:
				// same blit with a sampler2D and normalized coordinates
				mBlitShader = ci::gl::GlslProg::create(ci::gl::GlslProg::Format()
					.vertex(ci::app::loadAsset("video_texture.vs.glsl"))
					.fragment("#version 330 core\n"
						"uniform sampler2D uSampler;\n"
						"in VertexData { vec2 texcoord0; } vVertex;\n"
						"out vec4 oFragColor;\n"
						"void main() { oFragColor = texture(uSampler, vVertex.texcoord0); }\n"));
#else
				mBlitShader = ci::gl::GlslProg::create(ci::gl::GlslProg::Format()
					.vertex(ci::app::loadAsset("video_texture.vs.glsl"))
					.fragment(ci::app::loadAsset("video_texture.fs.glsl")));
#endif
			}
			catch (const std::exception& ex) {
				CI_LOG_E("video blit shader: " << ex.what());
			}
			mBlitFbo = ci::gl::Fbo::create(aSize.x, aSize.y, ci::gl::Fbo::Format());
			return true;
		}
		ci::qtime::MovieGlRef	mMovie;
		float					mSpeed = 1.0f;
#endif
		std::string				mName;
		std::string				mPath;
		ci::gl::FboRef			mBlitFbo;
		ci::gl::GlslProgRef		mBlitShader;
		bool					mLoop = false;
		std::string				mAudioDevice;
		float					mPendingSeek = -1.0f;
		bool					mReversed = false;
		bool					mScrubbing = false;
		bool					mResumeAfterScrub = false;
		float					mVolumeLevel = 1.0f;
		float					mOutputVolume = -1.0f;
		bool					mSpeedWarningLogged = false;
		enum Cue { CUE_DONE, CUE_WAIT, CUE_PLAYING };
		Cue						mCue = CUE_DONE;
		// back to normal volume handling (setOutputVolume re-applies the level on its next call)
		void endCue() {
			mCue = CUE_DONE;
			mOutputVolume = -1.0f;
		}
	};
}
