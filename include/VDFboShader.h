/*
	VDFboShader
	Handles the frame buffer objects to draw into, from shaders, images, video.
*/
// TODO avoid duplicate get(Float/Int/Bool)UniformValueBy(Name/Index) which exist in VDAnimation too
// TODO recycle using object pool

#pragma once
#if defined( _WIN32 ) && ! defined( WIN32_LEAN_AND_MEAN )
// must be defined before the first Windows header (pulled in by cinder/app/App.h) is seen,
// otherwise asio/websocketpp later in the translation unit hits "WinSock.h has already been included"
#define WIN32_LEAN_AND_MEAN
#endif
#include "cinder/app/App.h"
#include "cinder/app/RendererGl.h"
#include "cinder/gl/gl.h"
#include "cinder/Xml.h"
#include "cinder/JsonTree.h"
#include "cinder/Capture.h"
#include "cinder/Log.h"
#include "cinder/Timeline.h"
#include "cinder/ImageIo.h"
#include "cinder/CameraUi.h"

// textures
//#include "VDTexture.h"
//! Uniforms
#include "VDUniforms.h"
//! Animation
#include "VDAnimation.h"
// Params
#include "VDParams.h"
// video (Windows-only, see Cinder-WMFVideo/cinderblock.xml's <supports os="msw" />)
#if defined( CINDER_MSW )
#endif
// Spout (Windows-only)
#if defined( CINDER_MSW )
#include "CiSpoutIn.h"
#endif
// NDI (Windows-only, see Cinder-NDI/cinderblock.xml's <supports os="msw"/>)
#if defined( CINDER_MSW )
#include "CinderNDIReceiver.h"
#endif
// Syphon (Mac-only)
#if defined( CINDER_MAC )
#include "cinderSyphon.h"
#endif

#include <atomic>
#include <memory>
#include <vector>

using namespace ci;
using namespace ci::app;

namespace videodromm
{
	// stores the pointer to the VDFboShader instance
	typedef std::shared_ptr<class VDFboShader> 		VDFboShaderRef;
	typedef std::vector<VDFboShaderRef>				VDFboShaderList;
	// for profiling
	typedef std::chrono::high_resolution_clock		Clock;
	struct VDTextureStruct
	{
		std::string						name;
		unsigned int					ms;
		gl::TextureRef					texture;
		bool							isValid;
	};
	class VDFboShader {
	public:
		VDFboShader(VDUniformsRef aVDUniforms, VDAnimationRef aVDAnimation, const JsonTree &json, unsigned int aFboIndex, const std::string& aAssetsPath);
		~VDFboShader(void);
		static VDFboShaderRef create(VDUniformsRef aVDUniforms, VDAnimationRef aVDAnimation, const JsonTree &json, unsigned int aFboIndex, const std::string& aAssetsPath) {
			return std::make_shared<VDFboShader>(aVDUniforms, aVDAnimation, json, aFboIndex, aAssetsPath);
		}

		ci::gl::Texture2dRef					getTexture(); //TODO 20200610; = 0
		ci::gl::Texture2dRef					getRenderedTexture();
		// lets a caller that already has this fbo's weight decide whether a fresh render is
		// worth it at all (see VDMix::getFboRenderedTexture()) - getTexture() always re-renders,
		// getRenderedTexture() never does (just returns whatever was last rendered); this says
		// whether that "whatever was last rendered" is actually valid content yet
		bool									hasRenderedOnce() { return isReady; }
		void									saveThumbnail(bool overwrite = true);
		bool									isValid();
		std::string								getShaderName();
		std::vector<ci::gl::GlslProg::Uniform>	getUniforms();
		//new 
		bool									setFragmentShaderString(const std::string& aFragmentShaderString, const std::string& aName = "");
		float									getUniformValueByLocation(unsigned int aLocationIndex) {
			return mUniformValueByLocation[aLocationIndex];
		};
		void									setUniformValueByLocation(unsigned int aLocationIndex, float aValue) {
			mUniformValueByLocation[aLocationIndex] = aValue;
		};

		void									setInputTextureRefByIndex(unsigned int aTexIndex, ci::gl::Texture2dRef aTextureRef, const std::string& aName = "") {
			mInputTextureList[aTexIndex].texture = aTextureRef;
			mInputTextureList[aTexIndex].name = aName.empty() ? ("texture " + toString(aTexIndex)) : aName;
			mInputTextureList[aTexIndex].isValid = true;
		};
		void									setFboTextureAudioMode() {
			mCurrentFilename = mTextureName = mVDAnimation->getAudioTextureName();// "audio";
			mTextureMode = VDTextureMode::AUDIO;
			mInputTextureList[0].texture = mVDAnimation->getAudioTexture();
			mInputTextureList[0].name = mVDAnimation->getAudioTextureName();
			mInputTextureList[0].ms = 0;
			mInputTextureList[0].isValid = true;
		}
		ci::gl::Texture2dRef					getFboInputTextureListItem(unsigned int aTexIndex) {
			return mInputTextureList[aTexIndex].texture;
		};
		std::string								getTextureName(unsigned int aTexIndex = 0) {
			/* 20220101 hydra checkif (mIsHydraTex) {
				return "fbotex" + mInputTextureIndex;
			}
			else {*/
			return mInputTextureList[aTexIndex].name;
			//}
		};
		unsigned int							getFboMs(unsigned int aTexIndex = 0) {
			return mInputTextureList[aTexIndex].ms;
		};
		unsigned int							getFboMsTotal() {
			return msTotal;
		};
		// full path (dnd)
		void									loadImageFile(const std::string& aFile, unsigned int aCurrentIndex = 0);
		// videos are pool sources (VDVideoSource, owned by VDMix): an fbo json naming a video only
		// records it here; VDMix::updateVideoSources() loads it into the pool and assigns it
		std::string								takePendingVideoFile() { std::string file = mPendingVideoFile; mPendingVideoFile.clear(); return file; }
		const std::string&						getPendingVideoFile() const { return mPendingVideoFile; }
		// input = a pool video's texture (stable for the source's lifetime): MOVIE mode
		void									assignVideoInput(ci::gl::Texture2dRef aTextureRef, const std::string& aName) {
			mTextureMode = VDTextureMode::MOVIE;
			mTypestr = "video";
			mCurrentFilename = mTextureName = aName;
			setInputTextureRefByIndex(0, aTextureRef, aName);
		}
		// an image file loaded into slot 0 (drag-and-drop): IMAGE mode, so a previous AUDIO/MOVIE/...
		// mode doesn't keep overwriting it
		void									setImageMode() { mTextureMode = VDTextureMode::IMAGE; mTypestr = "image"; }
		// a wav/mp3 dropped on this fbo (2026-11-14): played by VDAnimation's file player, paused at 0, and this fbo
		// becomes its audio fbo, as if its json named it (Play/Pause/Loop in its pane, the song's transport)
		bool									setAudioFile(const std::string& aPath) {
			if (!mVDAnimation->loadAudioFile(aPath)) return false;
			mVDAnimation->cueAudioFile();
			mPlaysAudioFile = true;
			mAudioBpm = 0.0f;
			mTypestr = "audio";
			setFboTextureAudioMode();
			return true;
		}
		unsigned int							getInputTexturesCount() {
			return mInputTextureList.size();
		}
		std::string								getFboMsg() {
			return mFboMsg;
		};
		std::string								getFboError() {
			return mFboError;
		};
		std::string								getFboStatus() {
			return mFboStatus;
		};
		bool									loadFragmentShaderFromFile(const string& aFileOrPath, bool isAudio = false);
		void									setInputTextureIndex(unsigned int aTexIndex = 0) {
			mInputTextureIndex = getValidTexIndex(aTexIndex);
		};
		unsigned int							getInputTextureIndex() {
			return mInputTextureIndex;
		};
		bool									isHydraTex() {
			return mIsHydraTex;
		}
		ci::gl::Texture2dRef					getInputTexture(unsigned int aTexIndex = 0) {
			//return (mtexMode == 8 && aTexIndex < getInputTexturesCount()) ? mInputTextureList[aTexIndex] : mInputTextureRef;
			//CI_LOG_E("getInputTexture " << aTexIndex << " size " << mInputTextureList.size());

			return mInputTextureList[getValidTexIndex(aTexIndex)].texture;
		};
		bool									isValidInputTexture(unsigned int aTexIndex) {
			return mInputTextureList[getValidTexIndex(aTexIndex)].isValid;
		};
		int										getInputTextureWidth() {
			return mInputTextureList[0].texture->getWidth();
		};
		int										getInputTextureHeight() {
			return mInputTextureList[0].texture->getHeight();
		};
		void									selectSenderPanel() {
			#if defined( CINDER_MSW )
			mSpoutIn.getSpoutReceiver().SelectSender();//Panel
			#endif
		}
		int										getInputTextureMode() {
			return mTextureMode;
		}
		// playback controls - for SEQUENCE these drive mSequence* below (independent of the
		// app-wide IBARBEAT-synced default, only once one of these is actually used); for MOVIE
		// (Windows only) these drive mVideo directly. On any other mode, or MOVIE on a platform
		// without a player, these are safe no-ops.
		bool									isSequence() {
			return mTextureMode == VDTextureMode::SEQUENCE;
		}
		bool									isMovie() {
			return mTextureMode == VDTextureMode::MOVIE;
		}
		bool									isLoadingFromDisk() {
			return mPreloadTextures && mCacheImageIndex < mTextureCount;
		}
		void									toggleLoadingFromDisk() {
			mPreloadTextures = !mPreloadTextures;
		}
		// stops manual sequence control, reverting to the app-wide IBARBEAT-synced default
		void									syncToBeat() {
			mSequenceManualControl = false;
		}
		// optional second input image, "texture1" in the fbo json, bound to iChannel1
		bool									hasTexture1() { return (bool)mTexture1; }
		std::string								getTexture1Name() { return mTexture1Name; }
		// assigned from the Textures panel (right-click), by reference; null clears it (2026-10-15)
		void									setTexture1(ci::gl::TextureRef aTexture, const std::string& aName) { mTexture1 = aTexture; mTexture1Name = aTexture ? aName : ""; }
		// audio fbo whose "texturename" is a wav/mp3 (played by VDAnimation's file player)
		bool									isAudioFile() {
			return mTextureMode == VDTextureMode::AUDIO && mPlaysAudioFile;
		}
		// the audio file's tempo from the fbo json ("bpm" in "texture"), 0 when not given
		float									getAudioBpm() { return mAudioBpm; }
		// playback controls for sequences and audio-file fbos; a video input (MOVIE) is a pool source,
		// controlled through VDMix (which checks for one first)
		bool									isPlaying() {
			if (isAudioFile()) return mVDAnimation->isAudioFilePlaying();
			// a sequence follows IBARBEAT (always running) until its manual controls are touched
			if (mTextureMode == VDTextureMode::SEQUENCE) return !mSequenceManualControl || mSequencePlaying;
			return false;
		}
		bool									isLooping() {
			if (isAudioFile()) return mVDAnimation->isAudioFileLooping();
			return false;
		}
		void									toggleLoop() {
			if (isAudioFile()) mVDAnimation->setAudioFileLoop(!mVDAnimation->isAudioFileLooping());
		}
		// a Pause also rewinds to the start (2026-10-29): the next Play starts from the top
		void									togglePlayPause() {
			if (isAudioFile()) {
				const bool pausing = mVDAnimation->isAudioFilePlaying();
				mVDAnimation->toggleAudioFilePlayPause();
				if (pausing) mVDAnimation->seekAudioFile(0.0);
				return;
			}
			if (mTextureMode == VDTextureMode::SEQUENCE) {
				const bool pausing = isPlaying();
				mSequenceManualControl = true;
				mSequencePlaying = !pausing;
				if (pausing) setPlayheadPosition(0);
			}
		}
		void									reverse() {
			if (mTextureMode == VDTextureMode::SEQUENCE) {
				mSequenceManualControl = true;
				mSequenceReversed = !mSequenceReversed;
			}
		}
		float									getSpeed() {
			return mSequenceSpeed;
		}
		void									setSpeed(float aSpeed) {
			mSequenceManualControl = true;
			mSequenceSpeed = aSpeed;
		}
		// actual output volume of an audio-file fbo (the audio file player's)
		void									setVideoVolume(float aVolume) {
			if (isAudioFile()) mVDAnimation->setAudioFileVolume(aVolume);
		}
		// per-fbo volume level of an audio-file fbo (the pane's volume slider); the UI applies level x weight
		float									getVolumeLevel() const { return mVolumeLevel; }
		void									setVolumeLevel(float aLevel) { mVolumeLevel = ci::math<float>::clamp(aLevel, 0.0f, 1.0f); }
		// true when the shader samples its input texture (iChannel0, or ISF's inputImage)
		bool									usesInputTexture() {
			if (!mShader) return false;
			for (const auto& uniform : mShader->getActiveUniforms()) {
				if (uniform.getName() == "iChannel0" || uniform.getName() == "inputImage") return true;
			}
			return false;
		}
		// assigns a non-video pool texture as this fbo's input (see VDFboShader.cpp)
		void									assignInputTexture(ci::gl::Texture2dRef aTextureRef, const std::string& aName);
		float									getVideoVolume() {
			return 0.0f;
		}
		int										getPosition() {
			return mCurrentImageSequenceIndex;
		}
		// sequence images are numbered 1..mTextureCount (no image 0): the last one used to be
		// out of reach (clamped to count - 1), the deck's last slide among them
		void									setPlayheadPosition(int aPosition) {
			mSequenceManualControl = true;
			if (aPosition < 1) aPosition = 1;
			if (mTextureCount > 0 && aPosition > (int)mTextureCount) aPosition = (int)mTextureCount;
			loadNextTexture((unsigned int)aPosition);
		}
		// one still image of the sequence, held (a slide picked by the deck: websocket "slide" event)
		void									showSequenceFrame(int aPosition) {
			if (mTextureMode != VDTextureMode::SEQUENCE) return;
			mSequencePlaying = false;
			setPlayheadPosition(aPosition);
		}
		// previous/next image, held (the Fbos pane's < > buttons), wrapping around
		void									stepSequenceFrame(int aDelta) {
			if (mTextureMode != VDTextureMode::SEQUENCE || mTextureCount < 1) return;
			const int count = (int)mTextureCount;
			int position = mCurrentImageSequenceIndex < 1 ? 1 : mCurrentImageSequenceIndex;
			position = ((position - 1 + aDelta) % count + count) % count + 1;
			showSequenceFrame(position);
		}
		int										getMaxFrame() {
			return mTextureCount > 0 ? (int)mTextureCount : 1;
		}
		bool handleMouseDown(MouseEvent event)
		{
			bool handled = false;
			mx = event.getPos().x;
			my = event.getPos().y;
			//mCamUi.mouseDown(event);
			event.setHandled(handled);
			return event.isHandled();
		}
		bool handleMouseDrag(MouseEvent event)
		{
			//mCamUi.mouseDrag(event);
			return true;
		}

	private:
		// Params
		VDParamsRef						mVDParams;
		// Animation
		const VDAnimationRef			mVDAnimation;
		// uniforms
		VDUniformsRef					mVDUniforms;

		//! Input textures
		std::string						mCurrentFilename;
		std::map<unsigned int, VDTextureStruct>		mInputTextureList;
		unsigned int					mCacheImageIndex = 0;
		#if defined( CINDER_MSW )
		SpoutIn							mSpoutIn;
		CinderNDIReceiver				mNdiReceiver;
		#endif
		// webcam (texturemode CAMERA, 2026-11-17): one capture per device, shared by every fbo using it
		std::shared_ptr<struct VDSharedCamera>	mCamera;
		#if defined( CINDER_MAC )
		syphonClient					mClientSyphon;
		bool							mSyphonInitialized = false;
		// received Syphon texture is GL_TEXTURE_RECTANGLE_ARB (non-normalized UVs); blit it into
		// a normal GL_TEXTURE_2D each frame so it works with every shader unmodified (sampler2D,
		// normalized UVs), same as every other input texture mode here
		ci::gl::FboRef					mSyphonBlitFbo;
		#endif
		// Syphon blit shader (videos are blitted by VDVideoSource)
		ci::gl::GlslProgRef				mGlslVideoTexture;
		unsigned int					mInputTextureIndex = 0;
		unsigned int					createInputTexture(const JsonTree &json);
		// second input image ("texture1": {"texturename": "x.jpg"}), bound to texture unit 1;
		// when present, every iChannelN sampler is bound to unit N
		void							loadTexture1(const JsonTree &json);
		ci::gl::TextureRef				mTexture1;
		std::string						mTexture1Name;
		bool							mLoadTopDown = false;
		// 20211115
		int								mCurrentImageSequenceIndex = 0;
		// 20211107
		string							mTextureName = "";
		//string							mStatus = "";
		string							mTypestr = "";
		string							mExt = "jpg";
		int								mTextureMode = VDTextureMode::UNKNOWN;
		int								mTextureCount = 1;
		bool							mPreloadTextures = false;
		unsigned int					msTotal = 0;
		// independent per-fbo sequence playback state, only used once mSequenceManualControl is
		// set (by touching one of the playback controls) - false keeps today's exact IBARBEAT-
		// synced behavior unchanged for every fbo that never touches these
		bool							mSequenceManualControl = false;
		bool							mSequencePlaying = true;
		bool							mPlaysAudioFile = false;
		float							mAudioBpm = 0.0f;
		bool							mSequenceReversed = false;
		float							mSequenceSpeed = 1.0f;
		float							mSequenceAccumulator = 0.0f;
		double							mLastSequenceUpdateTime = 0.0;
		int								dotIndex = std::string::npos;
		int								colonIndex = std::string::npos;
		// hydra
		bool							mIsHydraTex = false;

		fs::path						texFileOrPath;
		bool							fileExists;
		//! shader
		gl::GlslProgRef					mShader;
		std::vector<ci::gl::GlslProg::Uniform> mUniforms;
		std::map<unsigned int, float>	mUniformValueByLocation;
		std::string						mShaderName = "";
		std::string						mName = "";
		std::string						mShaderFileName = "";
		fs::path						mFragFilePath = "";
		bool							loadFragmentStringFromFile();
		// live coding from any editor (2026-11-16): the file the shader came from, re-read when its
		// modification time changes (checked every 0.5 s on the GL thread, in getFboTexture). Cleared by a
		// shader string from elsewhere (websocket "frag", hydra), so a file save never replaces live code.
		fs::path						mWatchedPath;
		fs::file_time_type				mWatchedTime{};
		double							mNextWatchCheck = 0.0;
		void							checkShaderFile();
		std::string						mShaderFragmentString;

		std::string						mFileNameWithExtension;

		// include shader lines
		std::string						shaderInclude;
		bool							mValid = false;
		//! Fbo
		gl::FboRef						mFbo;

		gl::Texture::Format				fmt;
		gl::Fbo::Format					fboFmt;
		bool							isReady;
		ci::gl::Texture2dRef			mRenderedTexture;
		ci::gl::Texture2dRef			getFboTexture();
		void							loadNextTexture(unsigned int aCurrentIndex);
		// messages
		static const int				mFboMsgLength = 150;
		std::string						mFboMsg;
		std::string						mFboError = "";
		std::string						mFboStatus = "";
		std::string						mAssetsPath = "";
		unsigned int					mFboIndex = 0;
		// audio-file fbo volume level
		float							mVolumeLevel = 1.0f;
		// video named by the fbo json, waiting for VDMix to load it into the pool
		std::string						mPendingVideoFile;
		// mouse
		float mx = 0.0f;
		float my = 0.0f;
		unsigned int					getValidTexIndex(unsigned int aTexIndex) {
			return math<unsigned int>::min(aTexIndex, (unsigned int)mInputTextureList.size() - 1);
		}
		// text
		gl::TextureRef		mTextTexture;
		vec2				mSize;
		Font				mFont;
		TextBox				mTextbox;
	};
}