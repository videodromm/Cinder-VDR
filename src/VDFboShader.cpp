#include "VDFboShader.h"
#include "cinder/ip/Resize.h"
#include "cinder/Capture.h"

using namespace videodromm;

// true when the shader declares a uniform of its own, so it gets no shadertoy.vd preamble (2026-11-14): the text
// "uniform " anywhere used to count, even in a comment, and such a shader lost the preamble (iSpeed0-15 etc.)
// silently after a hand edit. Comments are skipped, "uniform" must be a whole word followed by a space/tab/newline.
static bool declaresUniform(const std::string& src) {
	const size_t n = src.size();
	size_t i = 0;
	while (i < n) {
		if (src[i] == '/' && i + 1 < n && src[i + 1] == '/') { while (i < n && src[i] != '\n') i++; continue; }
		if (src[i] == '/' && i + 1 < n && src[i + 1] == '*') { size_t e = src.find("*/", i + 2); i = (e == std::string::npos) ? n : e + 2; continue; }
		if (src.compare(i, 7, "uniform") == 0) {
			const bool startOk = i == 0 || !(std::isalnum((unsigned char)src[i - 1]) || src[i - 1] == '_');
			const bool endOk = i + 7 < n && (src[i + 7] == ' ' || src[i + 7] == '\t' || src[i + 7] == '\n' || src[i + 7] == '\r');
			if (startOk && endOk) return true;
		}
		i++;
	}
	return false;
}

namespace videodromm {
	// a webcam (texturemode CAMERA, 2026-11-17), opened once per device and shared by every fbo that uses it:
	// a second Capture on the same device fails, and checkNewFrame() would let only the first fbo see each frame
	struct VDSharedCamera {
		ci::CaptureRef			capture;
		ci::gl::Texture2dRef	texture;
		std::string				name;
		uint32_t				frame = UINT32_MAX;
	};
}
namespace {
	std::map<std::string, std::weak_ptr<videodromm::VDSharedCamera>> sCameras;
	// "texturename": part of the device's name ("USB2.0 PC CAMERA", "Logitech"...); empty, "camera" or no match:
	// the first device
	std::shared_ptr<videodromm::VDSharedCamera> openSharedCamera(const std::string& aWanted, std::string& aError) {
		const auto& devices = ci::Capture::getDevices();
		if (devices.empty()) { aError = "no webcam found"; return nullptr; }
		ci::Capture::DeviceRef device = devices[0];
		for (const auto& d : devices) {
			if (!aWanted.empty() && d->getName().find(aWanted) != std::string::npos) { device = d; break; }
		}
		auto& slot = sCameras[device->getName()];
		if (auto existing = slot.lock()) return existing;
		auto cam = std::make_shared<videodromm::VDSharedCamera>();
		cam->name = device->getName();
		try {
			cam->capture = ci::Capture::create(640, 480, device);
			cam->capture->start();
		}
		catch (const std::exception& e) {
			aError = "webcam " + cam->name + ": " + e.what();
			return nullptr;
		}
		slot = cam;
		return cam;
	}
	// once per app frame, whichever fbo asks first
	void updateSharedCamera(videodromm::VDSharedCamera& aCam, bool aTopDown) {
		const uint32_t f = ci::app::getElapsedFrames();
		if (aCam.frame == f || !aCam.capture) return;
		aCam.frame = f;
		if (!aCam.capture->checkNewFrame()) return;
		ci::Surface8uRef s = aCam.capture->getSurface();
		if (!s) return;
		if (!aCam.texture || aCam.texture->getSize() != s->getSize()) {
			aCam.texture = ci::gl::Texture::create(*s, ci::gl::Texture::Format().loadTopDown(aTopDown));
		}
		else {
			aCam.texture->update(*s);
		}
	}
}

namespace {
	// audio/video/image files live in shared folders (assets/audio, assets/videos, assets/images)
	// so one file serves every shader folder, and the ts projects too. Then, for older mixes: next to the fbo json
	// (assets/<folder>), then the assets root. A full path ("C:...") is used as is.
	fs::path resolveMediaFile(const std::string& aName, const std::string& aSharedFolder, const std::string& aAssetsPath) {
		if (aName.find(':') != std::string::npos) return fs::path(aName);
		const fs::path assets = getAssetPath("");
		const fs::path candidates[3] = { assets / aSharedFolder / aName, assets / aAssetsPath / aName, assets / aName };
		for (const auto& candidate : candidates) {
			if (fs::exists(candidate)) return candidate;
		}
		return candidates[0];
	}
	// image sequence folders: assets/imgseq/<name>, else (older mixes) assets/<name>
	fs::path resolveSequenceFolder(const std::string& aName) {
		const fs::path shared = getAssetPath("") / "imgseq" / aName;
		return fs::exists(shared) ? shared : getAssetPath("") / aName;
	}
}
/* hydra
uniform float time;
uniform vec2 resolution;
varying vec2 uv;
uniform sampler2D prevBuffer;
*/

VDFboShader::VDFboShader(VDUniformsRef aVDUniforms, VDAnimationRef aVDAnimation, const JsonTree &json, unsigned int aFboIndex, const std::string& aAssetsPath)
	:mVDUniforms{ aVDUniforms },
	mVDAnimation{ aVDAnimation }
{
	CI_LOG_V("VDFboShader constructor");
	// Params
	mVDParams = VDParams::create();
	mAssetsPath = aAssetsPath;
	mFboIndex = aFboIndex;
	std::string shaderType = "fs";
	// hydra
	mIsHydraTex = false;
	/* 20211227 check is hydra needs init:
	for (size_t i{ 0 }; i < 4; i++)
	{
		mInputTextureList[i] = ci::gl::Texture::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), ci::gl::Texture::Format().loadTopDown(mLoadTopDown));
	}*/
	// load default fragment shader
	mShaderName = mShaderFileName = "inputImage.fs";
	mShaderFragmentString = mVDParams->getDefaultShaderFragmentString();
	shaderInclude = loadString(loadAsset("shadertoy.vd"));

	//mInputTextureIndex = 0;
	// 20211107 only if no texture ?
	setFboTextureAudioMode();
	CI_LOG_V(json.serialize());
	if (json.hasChild("shader")) {
		JsonTree shaderJsonTree(json.getChild("shader"));
		mShaderName = mShaderFileName = (shaderJsonTree.hasChild("shadername")) ? shaderJsonTree.getValueForKey<string>("shadername") : "inputImage.fs";
		mShaderFragmentString = (shaderJsonTree.hasChild("shadertext")) ? shaderJsonTree.getValueForKey<string>("shadertext") : "";
		shaderType = (json.hasChild("shadertype")) ? json.getValueForKey<string>("shadertype") : "fs";
	}
	if (json.hasChild("texture")) {

		JsonTree textureJsonTree(json.getChild("texture"));
		createInputTexture(textureJsonTree);
	}
	if (json.hasChild("texture1")) {
		loadTexture1(json.getChild("texture1"));
	}

	// init texture
	mRenderedTexture = ci::gl::Texture::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), ci::gl::Texture::Format().loadTopDown(mLoadTopDown));
	isReady = false;

	// init texture
	// init the fbo whatever happens next
	fboFmt.setColorTextureFormat(fmt);
	mFbo = gl::Fbo::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), fboFmt);
	mFboMsg = "";
	mFboError = "";
	if (mShaderFragmentString.length() > 0) {
		mValid = setFragmentShaderString(mShaderFragmentString, mShaderName);
	}
	else {
		mValid = loadFragmentShaderFromFile(mShaderName);
	}

	if (mValid) {
		CI_LOG_V("VDFbo constructor success");
	}
	else {
		mFboError = "VDFbo constructor failed";
	}
}
VDFboShader::~VDFboShader(void) {
}
void VDFboShader::loadTexture1(const JsonTree &json) {
	std::string name = json.hasChild("texturename") ? json.getValueForKey<string>("texturename") : "";
	if (name.empty()) return;
	// full path, else assets/images, else next to the fbo json, else the assets root
	fs::path file = resolveMediaFile(name, "images", mAssetsPath);
	if (!fs::exists(file)) {
		CI_LOG_W("texture1 not found: " << name);
		return;
	}
	try {
		mTexture1 = gl::Texture::create(loadImage(file), gl::Texture2d::Format().loadTopDown(mLoadTopDown).mipmap(true).minFilter(GL_LINEAR_MIPMAP_LINEAR));
		mTexture1Name = file.filename().string();
	}
	catch (const std::exception& ex) {
		CI_LOG_E("texture1 " << name << ": " << ex.what());
	}
}
unsigned int VDFboShader::createInputTexture(const JsonTree &json) {
	unsigned int rtn = 0;
	//unsigned int listIndex = 0;
	mCurrentFilename = mTextureName = (json.hasChild("texturename")) ? json.getValueForKey<string>("texturename") : "0.jpg";
	mTypestr = (json.hasChild("texturetype")) ? json.getValueForKey<string>("texturetype") : "UNKNOWN";
	mPlaysAudioFile = false;
	// optional song tempo of an audio file ("bpm" in the texture block), for the bar/beat display
	mAudioBpm = (json.hasChild("bpm")) ? json.getValueForKey<float>("bpm") : 0.0f;
	mTextureMode = (json.hasChild("texturemode")) ? json.getValueForKey<int>("texturemode") : VDTextureMode::UNKNOWN;
	mTextureCount = (json.hasChild("texturecount")) ? json.getValueForKey<int>("texturecount") : 1;
	mPreloadTextures = (json.hasChild("preloadtextures")) ? json.getValueForKey<bool>("preloadtextures") : false;
	msTotal = 0;
	CI_LOG_V("createInputTexture: mCurrentFilename " + toString(mTextureCount) + " mTextureCount: " + mCurrentFilename + " mPreloadTextures: " + toString(mPreloadTextures));

	switch (mTextureMode)
	{
	case VDTextureMode::AUDIO: // audio
		{
			// a "texturename" naming a wav/mp3 (assets/audio, else next to the fbo json, else the
			// assets root) is played and drives the audio texture; any other name keeps the current source
			std::string ext = fs::path(mTextureName).extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
			if (ext == ".wav" || ext == ".mp3") {
				fs::path audioFile = resolveMediaFile(mTextureName, "audio", mAssetsPath);
				mPlaysAudioFile = mVDAnimation->loadAudioFile(audioFile.string());
				// its tempo drives iBar/iBeat while it's the clock (also when it was already loaded;
				// another fbo naming the same file without "bpm" keeps it)
				if (mPlaysAudioFile && mAudioBpm > 0.0f) mVDAnimation->setAudioFileBpm(mAudioBpm);
				// a loaded folder starts paused at 0 (shaders included), even when reloading the
				// file already playing
				if (mPlaysAudioFile) mVDAnimation->cueAudioFile();
			}
		}
		setFboTextureAudioMode();
		break;
	case VDTextureMode::SEQUENCE: // img seq loaded when ableton runs
		// init with number 1 then getFboTexture will load next images
		mInputTextureList[0].isValid = false; // remove audio texture
		// "sequencemanual": true holds image 1 until told otherwise (slides: the "slide" event),
		// instead of following IBARBEAT
		if (json.hasChild("sequencemanual") && json.getValueForKey<bool>("sequencemanual")) {
			mSequenceManualControl = true;
			mSequencePlaying = false;
		}
		// "sequencebpm": 128 plays the sequence on its own clock (no Live, no audio file), one image
		// every "sequencebeats" beats (default 1; 4 = one per bar in 4/4): manual playback at
		// bpm / 60 / beats images per second (speed 1.0 = 15 fps, see getFboTexture())
		else if (json.hasChild("sequencebpm") && json.getValueForKey<float>("sequencebpm") > 0.0f) {
			const float beats = json.hasChild("sequencebeats") && json.getValueForKey<float>("sequencebeats") > 0.0f
				? json.getValueForKey<float>("sequencebeats") : 1.0f;
			mSequenceManualControl = true;
			mSequencePlaying = true;
			mSequenceSpeed = json.getValueForKey<float>("sequencebpm") / 60.0f / beats / 15.0f;
		}
		loadNextTexture(1);
		break;
	case VDTextureMode::TEXT: // text
		mInputTextureList[0].isValid = false; // remove audio texture
		
		break;
	case VDTextureMode::PARTS: // img parts
		mInputTextureList[0].isValid = false; // remove audio texture
		for (size_t i{ 0 }; i < mTextureCount; i++)
		{
			loadNextTexture(i);
		}
		break;
	case VDTextureMode::CAMERA: // a webcam (Cinder's Capture: DirectShow on Windows, AVFoundation on the Mac)
		mInputTextureList[0].isValid = false; // remove audio texture
		{
			std::string wanted = json.hasChild("texturename") ? json.getValueForKey<string>("texturename") : "";
			if (wanted == "camera" || wanted == "webcam") wanted.clear();
			std::string error;
			mCamera = openSharedCamera(wanted, error);
			if (mCamera) mCurrentFilename = mTextureName = mCamera->name;
			else mFboError = error;
		}
		break;
	case VDTextureMode::NDI: // video streamed over the network via NDI (Windows only)
		mInputTextureList[0].isValid = false; // remove audio texture
#if defined( CINDER_MSW )
		{
			// "texturename" (if present) is the preferred NDI sender name to connect to; absent
			// means connect to the first source found (see CinderNDIReceiver::setup()'s own
			// behavior for an empty name) - re-checked directly against json rather than
			// mTextureName, since that member already defaulted to the generic "0.jpg" sentinel
			// above when no texturename was given, which isn't a real NDI sender name
			std::string preferredSender = json.hasChild("texturename") ? json.getValueForKey<string>("texturename") : "";
			mNdiReceiver.setup(preferredSender);
			mCurrentFilename = mTextureName = "ndi in";
		}
#else
		// TODO: NDI is Windows-only (Cinder-NDI's vendored SDK ships no Mac binaries)
		mFboError = "NDI input not available on this platform";
#endif
		break;
	case VDTextureMode::SHARED: // shared
		#if defined( CINDER_MSW )
		{
			// texturename = the Spout sender to receive (e.g. OBS's "Ableton"); none = Spout's active
			// sender, which may be Cinder's own output (2026-11-28)
			std::string spoutSender = json.hasChild("texturename") ? json.getValueForKey<string>("texturename") : "";
			if (spoutSender == "audio" || spoutSender == "spout") spoutSender.clear();
			mSpoutIn.setReceiverName(spoutSender);
		}
		mInputTextureList[0].texture = mSpoutIn.receiveTexture();
		// set name for UI
		mInputTextureList[0].name = mSpoutIn.getSenderName();
		mCurrentFilename = mTextureName = "spout in";// mSpoutIn.getSenderName();
		mInputTextureList[0].ms = 0;
		mInputTextureList[0].isValid = true;
		#elif defined( CINDER_MAC )
		if (!mSyphonInitialized) {
			mClientSyphon.setup();
			// texturename (if any, from the fbo*.json "texturename" field) selects which Syphon
			// server to bind to; empty/"audio" (the default when not specified) means "any"
			if (!mTextureName.empty() && mTextureName != "audio") {
				mClientSyphon.setServerName(mTextureName);
			}
			try {
				mGlslVideoTexture = gl::GlslProg::create(gl::GlslProg::Format()
					.vertex(loadAsset("video_texture.vs.glsl"))
					.fragment(loadAsset("video_texture.fs.glsl")));
			}
			catch (const std::exception& ex) {
				CI_LOG_E("<< Syphon blit GlslProg error >> " << ex.what());
			}
			gl::Fbo::Format blitFmt;
			mSyphonBlitFbo = gl::Fbo::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), blitFmt);
			mSyphonInitialized = true;
		}
		mCurrentFilename = mTextureName = "syphon in";
		mInputTextureList[0].ms = 0;
		mInputTextureList[0].isValid = true;
		#else
		// Spout is Windows-only; fallback to audio texture on non-Windows builds.
		setFboTextureAudioMode();
		#endif
		break;

	default:
		colonIndex = mTextureName.find(":"); 
		if (colonIndex != std::string::npos) {
			// full path
			texFileOrPath = mTextureName;
		}
		else {
			// relative path 
			texFileOrPath = getAssetPath("") / mAssetsPath / mTextureName;
		}
		mExt = "";
		dotIndex = texFileOrPath.filename().string().find_last_of(".");
		if (dotIndex != std::string::npos)  mExt = texFileOrPath.filename().string().substr(dotIndex + 1);
		for (auto& ch : mExt) ch = (char)std::tolower((unsigned char)ch);
		// videos: assets/videos first (shared), see resolveMediaFile()
		if (mExt == "mp4" || mExt == "mov") texFileOrPath = resolveMediaFile(mTextureName, "videos", mAssetsPath);
		// images: assets/images first (shared), see resolveMediaFile()
		if (mExt == "jpg" || mExt == "png") texFileOrPath = resolveMediaFile(mTextureName, "images", mAssetsPath);
		// image
		if (mExt == "jpg" || mExt == "png") {
			mFboMsg = "jpg or png";
			mTextureMode = VDTextureMode::IMAGE;
			mTypestr = "image";
			loadImageFile(texFileOrPath.string(), 0);
		}
		else {
			// video
			if (mExt == "mp4" || mExt == "mov") {
				bool fileExists = fs::exists(texFileOrPath);
				if (!fileExists) {
					mFboError = texFileOrPath.string() + " video does not exist, trying with parent folder";
					CI_LOG_V(mFboError);
					/*texFileOrPath = getAssetPath("") / mTextureName;
					fileExists = fs::exists(texFileOrPath);
					if (!fileExists) {
						mFboError = texFileOrPath.string() + " video does not exist in parent folder";
						CI_LOG_V(mFboError);
					}*/
				}
				if (fileExists) {
					// loaded into the texture pool and assigned by VDMix::updateVideoSources()
					mPendingVideoFile = texFileOrPath.string();
					mTextureMode = VDTextureMode::MOVIE;
					mTypestr = "video";
				}
				else {
					// default to audio
					mFboMsg = "audio, video does not exist: " + mTextureName;
					setFboTextureAudioMode();
				}
			}
			else {
				// default to audio
				mFboMsg = "audio, not image or video: " + mTextureName;
				setFboTextureAudioMode();
			}
		}
		break;
	}
	int slashIndex = mTextureName.find_last_of("\\");
	(slashIndex != std::string::npos) ? mFboStatus = mTextureName.substr(slashIndex + 1) : mFboStatus = mTextureName;
	rtn = mInputTextureList.size() - 1;
	return rtn;

}
bool VDFboShader::loadFragmentShaderFromFile(const string& aFileOrPath, bool isAudio) {
	mValid = false;
	bool fileExists = true;
	if (aFileOrPath.length() > 0) {
		if (fs::exists(aFileOrPath)) {
			// it's a full path
			mFragFilePath = aFileOrPath;
		}
		else {
			// try in assets folder			
			if (!fs::exists(mFragFilePath)) {
				mFragFilePath = getAssetPath("") / mAssetsPath / aFileOrPath;
				if (!fs::exists(mFragFilePath)) {
					mFragFilePath = getAssetPath("") / aFileOrPath;
					if (!fs::exists(mFragFilePath)) {
						fileExists = false;
						mFboError = "VDFboShader file does not exist in assets root or current subfolder:" + aFileOrPath;
					}
				}
			}
		}
	}
	else {
		mFboError = "VDFboShader file empty";
	}
	if (fileExists) {
		// file exists
		mValid = loadFragmentStringFromFile();
	}
	if (isAudio && mValid) {
		setFboTextureAudioMode();
	}
	return mValid;
}
// private
bool VDFboShader::loadFragmentStringFromFile() {
	mValid = false;
	// load fragment shader
	mFileNameWithExtension = mFragFilePath.filename().string();
	CI_LOG_V("loadFragmentStringFromFile, loading " << mFileNameWithExtension);
	mValid = setFragmentShaderString(loadString(loadFile(mFragFilePath)), mFileNameWithExtension);
	CI_LOG_V(mFragFilePath.string() << " loaded and compiled");
	// watched even when it didn't compile: the next save (the fix) reloads it
	std::error_code ec;
	auto t = fs::last_write_time(mFragFilePath, ec);
	if (!ec) {
		mWatchedPath = mFragFilePath;
		mWatchedTime = t;
	}
	return mValid;
}
void VDFboShader::checkShaderFile() {
	if (mWatchedPath.empty()) return;
	double now = getElapsedSeconds();
	if (now < mNextWatchCheck) return;
	mNextWatchCheck = now + 0.5;
	std::error_code ec;
	auto t = fs::last_write_time(mWatchedPath, ec);
	if (ec || t == mWatchedTime) return;
	mWatchedTime = t;
	// an editor may still be writing it: wait for a non-empty file (the next check retries)
	if (fs::file_size(mWatchedPath, ec) == 0 || ec) { mWatchedTime = {}; return; }
	CI_LOG_I("shader file changed, reloading " << mWatchedPath.string());
	mFragFilePath = mWatchedPath;
	loadFragmentStringFromFile();
}
bool VDFboShader::setFragmentShaderString(const std::string& aFragmentShaderString, const std::string& aName) {
	std::string mOriginalFragmentString = aFragmentShaderString;
	std::string mOutputFragmentString = aFragmentShaderString;
	mFboError = "";
	mWatchedPath.clear(); // set again by loadFragmentStringFromFile when the string comes from a file
	mName = aName;
	mIsHydraTex = false;
	isReady = false;
	// we would like a name without extension
	if (mName.length() == 0) {
		mName = toString((int)getElapsedSeconds());
	}
	else {
		int dotIndex = mName.find_last_of(".");
		int slashIndex = mName.find_last_of("\\");

		if (dotIndex != std::string::npos && dotIndex > slashIndex) {
			mName = mName.substr(slashIndex + 1, dotIndex - slashIndex - 1);
		}
	}
	mShaderName = mName + ".fs";

	std::string mNotFoundUniformsString = "/* " + mName + "\n";

	// load fragment shader
	CI_LOG_V("setFragmentShaderString, loading " << mName);
	try
	{
		if (!declaresUniform(mOriginalFragmentString)) {
			CI_LOG_V("setFragmentShaderString, no uniforms found, we add from shadertoy.vd");
			mOutputFragmentString = "/* " + mName + " */\n" + shaderInclude + mOriginalFragmentString;
		}
		else {
			mOutputFragmentString = "/* " + mName + " */\n" + mOriginalFragmentString;
		}

		// try to compile a first time to get active mUniforms
		mShader = gl::GlslProg::create(mVDParams->getDefaultVertexString(), mOutputFragmentString);
		// update only if success
		mShaderFragmentString = mOutputFragmentString;
		mFboMsg = mName;
		mFboStatus = "";
		mValid = true;
	}
	catch (gl::GlslProgCompileExc& exc)
	{
		mFboStatus = mName + std::string(exc.what());
		CI_LOG_V("setFragmentShaderString, unable to compile fragment shader -95:" << mFboError << " frag: " << mName << " status " << mFboStatus);
	}
	catch (const std::exception& e)
	{
		mFboStatus = mName + std::string(e.what());
		CI_LOG_V("setFragmentShaderString, error on live fragment shader:" << mFboError << " frag:" << mName);
	}
	return mValid;
}
void VDFboShader::loadImageFile(const std::string& aFile, unsigned int aCurrentIndex) {
	if (!mInputTextureList[aCurrentIndex].isValid || aCurrentIndex == 0) {
		fs::path texFileOrPath = aFile;
		bool fileExists = fs::exists(texFileOrPath);
		if (fileExists) {
			// start profiling
			auto start = Clock::now();
			int slashIndex = aFile.find_last_of("\\");
			if (slashIndex != std::string::npos) {
				mCurrentFilename = aFile.substr(slashIndex + 1);
			}
			else {
				mCurrentFilename = aFile;
			}
			try
			{
				mInputTextureList[aCurrentIndex].texture = gl::Texture::create(loadImage(texFileOrPath), gl::Texture2d::Format().loadTopDown(mLoadTopDown).mipmap(true).minFilter(GL_LINEAR_MIPMAP_LINEAR));
			}
			catch (const std::exception& ex)
			{
				CI_LOG_E("<< loadImageFile >> " << mCurrentFilename << " error: " << ex.what());
			}
			mInputTextureList[aCurrentIndex].name = mCurrentFilename;
			mInputTextureList[aCurrentIndex].isValid = true;
			auto end = Clock::now();
			auto msdur = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
			mInputTextureList[aCurrentIndex].ms = msdur.count();
			msTotal += mInputTextureList[aCurrentIndex].ms;
			//mInputTextureListIndexes[mCurrentImageSequenceIndex] = aTexIndex;// = listIndex
			mFboMsg = mCurrentFilename = mCurrentFilename + " " + toString(mInputTextureList[aCurrentIndex].ms) + "ms";
		}
		else {
			// default to audio
			mFboMsg = "audio, jpg or png does not exist: " + mTextureName;
			setFboTextureAudioMode();
		}
	}
	else {
		// in cache
		mFboMsg = mInputTextureList[aCurrentIndex].name + " cached";
	}
}
// next in sequence
void VDFboShader::loadNextTexture(unsigned int aCurrentIndex) {
	if (mCurrentImageSequenceIndex != aCurrentIndex) {
		mCurrentImageSequenceIndex = aCurrentIndex;
		const fs::path sequenceFolder = resolveSequenceFolder(mTextureName);
		// try with jpg (space) explorer
		mCurrentFilename = mTextureName + " (" + toString(mCurrentImageSequenceIndex) + ").jpg";
		fs::path texFileOrPath = sequenceFolder / mCurrentFilename;
		fileExists = fs::exists(texFileOrPath);

		if (!fileExists) {
			// try with jpg (-) photoshop
			mCurrentFilename = mTextureName + "-(" + toString(mCurrentImageSequenceIndex) + ").jpg";
			texFileOrPath = sequenceFolder / mCurrentFilename;
			fileExists = fs::exists(texFileOrPath);
		}
		if (!fileExists) {
			// try with png (space) explorer
			mCurrentFilename = mTextureName + " (" + toString(mCurrentImageSequenceIndex) + ").png";
			texFileOrPath = sequenceFolder / mCurrentFilename;
			fileExists = fs::exists(texFileOrPath);
		}
		if (!fileExists) {
			// try with png (-) photoshop
			mCurrentFilename = mTextureName + "-(" + toString(mCurrentImageSequenceIndex) + ").png";
			texFileOrPath = sequenceFolder / mCurrentFilename;
			fileExists = fs::exists(texFileOrPath);
		}
		if (fileExists) {
			loadImageFile(texFileOrPath.string(), mCurrentImageSequenceIndex);
		}
	}
	
}
ci::gl::Texture2dRef VDFboShader::getFboTexture() {
	std::string uniformName;
	checkShaderFile();
	if (mValid) {
		switch (mTextureMode)
		{
		case VDTextureMode::TEXT: 
			mFboMsg = "text";
			mFont = Font("Gill Sans Ultra Bold", mVDUniforms->getUniformValue(mVDUniforms->ISMOOTH) * 256.0f);
			mSize = vec2(mVDParams->getFboWidth(), mVDParams->getFboHeight());
			//gl::ScopedViewport scopedViewport(getWindowSize());
			//mTextbox = TextBox().alignment(TextBox::CENTER).font(mFont).size(ivec2(mSize.x, TextBox::GROW)).text(mTextureName);
			mTextbox = TextBox().alignment(TextBox::CENTER).font(mFont).size(mSize).text(mTextureName);
			mTextbox.setColor(Color(1.0f, 1.0f, 1.0f));
			mTextbox.setBackgroundColor(ColorA(0.0f, 0.0f, 0.0f, mVDUniforms->getUniformValue(mVDUniforms->IALPHA)));
			//ivec2 sz = mTextbox.measure();
			mTextTexture = gl::Texture2d::create(mTextbox.render());
			break; 
		case VDTextureMode::AUDIO: // audio
			setFboTextureAudioMode();
			break;
		case VDTextureMode::SEQUENCE:
			if (mSequenceManualControl) {
				// independent playback, driven by the UI's play/pause/speed/reverse/scrub
				// controls instead of the shared IBARBEAT uniform
				double now = ci::app::getElapsedSeconds();
				double dt = now - mLastSequenceUpdateTime;
				mLastSequenceUpdateTime = now;
				if (mSequencePlaying && mTextureCount > 0 && dt > 0.0 && dt < 1.0) {
					const float kBaseFps = 15.0f; // speed == 1.0 maps to this frame rate
					mSequenceAccumulator += (float)dt * kBaseFps * mSequenceSpeed * (mSequenceReversed ? -1.0f : 1.0f);
					// frames are numbered 1..mTextureCount (no frame 0): wrap within that range
					while (mSequenceAccumulator >= 1.0f) {
						mSequenceAccumulator -= 1.0f;
						loadNextTexture(mCurrentImageSequenceIndex >= (int)mTextureCount ? 1 : mCurrentImageSequenceIndex + 1);
					}
					while (mSequenceAccumulator <= -1.0f) {
						mSequenceAccumulator += 1.0f;
						loadNextTexture(mCurrentImageSequenceIndex <= 1 ? (int)mTextureCount : mCurrentImageSequenceIndex - 1);
					}
				}
				// manual control never runs the mPreloadTextures progress-tracking branch below
				// (that one only updates mFboStatus while !mSequenceManualControl) - without this,
				// mFboStatus stays frozen forever at whatever preload progress string it last had
				// before manual control was engaged (e.g. play/pause/speed/scrub touched), even
				// though the sequence keeps advancing correctly - "always shows 0/522 ... although
				// images are loaded" was this: the images were fine, only the status text was stale
				mFboStatus = toString(mCurrentImageSequenceIndex) + "/" + toString(mTextureCount);
			}
			else {
				// image at IBARBEAT must be loaded before bind()
				loadNextTexture((int)mVDUniforms->getUniformValue(mVDUniforms->IBARBEAT));
				if (mPreloadTextures) {
					//CI_LOG_E("IBARBEAT " << (unsigned int)mVDUniforms->getUniformValue(mVDUniforms->IBARBEAT) << " IBEAT " << (unsigned int)mVDUniforms->getUniformValue(mVDUniforms->IBEAT));
					if (mVDUniforms->getUniformValue(mVDUniforms->IBEAT) > 1) {
						// try to load next images
						if (mCacheImageIndex < mTextureCount) {
							mCacheImageIndex++;
							mFboStatus = " " + toString(mCacheImageIndex) + "/" + toString(mTextureCount);
							loadNextTexture(mCacheImageIndex);
						}
					}
					else {
						mFboStatus = toString(mCacheImageIndex) + "/" + toString(mTextureCount) + " loaded in " + toString(msTotal) + "ms";
					}
				}
			}

			break;
		case VDTextureMode::CAMERA:
			mFboMsg = "webcam";
			if (mCamera) {
				updateSharedCamera(*mCamera, mLoadTopDown);
				if (mCamera->texture) {
					mInputTextureList[0].texture = mCamera->texture;
					mInputTextureList[0].name = mCamera->name;
					mInputTextureList[0].isValid = true;
				}
			}
			break;
		case VDTextureMode::NDI:
			mFboMsg = "ndi";
#if defined( CINDER_MSW )
			mNdiReceiver.update();
			if (mNdiReceiver.isReady()) {
				auto videoTexture = mNdiReceiver.getVideoTexture();
				if (videoTexture.first) {
					mInputTextureList[0].texture = videoTexture.first;
					mInputTextureList[0].name = mNdiReceiver.getCurrentSenderName();
					mInputTextureList[0].isValid = true;
				}
			}
#endif
			break;
		case VDTextureMode::SHARED:
			#if defined( CINDER_MSW )
			if (mInputTextureList[0].isValid) {
				mInputTextureList[0].texture = mSpoutIn.receiveTexture();
				mInputTextureList[0].name = mSpoutIn.getSenderName();
				mInputTextureList[0].isValid = true;
			}
			#elif defined( CINDER_MAC )
			if (mSyphonInitialized) {
				mClientSyphon.bind();
				ci::gl::TextureRef rectTex = mClientSyphon.getTexture();
				if (rectTex && mGlslVideoTexture && mSyphonBlitFbo) {
					gl::ScopedFramebuffer blitFbScp(mSyphonBlitFbo);
					gl::ScopedViewport blitVp(ivec2(0), mSyphonBlitFbo->getSize());
					gl::ScopedMatrices blitMat;
					gl::setMatricesWindow(mSyphonBlitFbo->getSize());
					rectTex->bind(0);
					gl::ScopedGlslProg blitShader(mGlslVideoTexture);
					mGlslVideoTexture->uniform("uSampler", 0);
					mGlslVideoTexture->uniform("uVideoSize", vec2((float)rectTex->getWidth(), (float)rectTex->getHeight()));
					gl::drawSolidRect(Rectf(0, 0, (float)mSyphonBlitFbo->getWidth(), (float)mSyphonBlitFbo->getHeight()));
					rectTex->unbind(0);
					mInputTextureList[0].texture = mSyphonBlitFbo->getColorTexture();
					mInputTextureList[0].name = "syphon: " + mClientSyphon.getServerName();
					mInputTextureList[0].isValid = true;
				}
				mClientSyphon.unbind();
			}
			#else
			setFboTextureAudioMode();
			#endif
			break;
		case VDTextureMode::MOVIE:
			// slot 0 holds a pool video source's texture (VDVideoSource, decoded by VDMix::updateVideoSources)
			mFboMsg = "video";
			break;
		}
		gl::ScopedFramebuffer fbScp(mFbo);
		// own viewport + matrices: otherwise this inherits the window's (set in the app's draw()),
		// and the fbo-sized quad below only covers part of the fbo once the window is resized
		gl::ScopedViewport scpVp(ivec2(0), mFbo->getSize());
		gl::ScopedMatrices scpMtx;
		gl::setMatricesWindow(mFbo->getSize());
		if (mVDUniforms->getUniformValue(mVDUniforms->ICLEAR)) {
			gl::clear(Color::black());
		}
		// bind texture
		switch (mTextureMode)
		{
		case VDTextureMode::TEXT:
			// nothing
			break;
		case VDTextureMode::PARTS:
			for (size_t i{ 0 }; i < mInputTextureList.size(); i++)
			{
				if (mInputTextureList[i].texture) mInputTextureList[i].texture->bind(i);
			}
			break;
		case VDTextureMode::SEQUENCE: {
			unsigned int seqIdx = mSequenceManualControl ? (unsigned int)mCurrentImageSequenceIndex : (unsigned int)mVDUniforms->getUniformValue(mVDUniforms->IBARBEAT);
			if (mInputTextureList[seqIdx].isValid && mInputTextureList[seqIdx].texture) {
				mInputTextureList[seqIdx].texture->bind(0);
			}
			break;
		}
		default:
			// MOVIE falls through to here too - it populates mInputTextureList[0] above like
			// every other mode in this branch, so no special-casing needed at bind time
			if (mIsHydraTex) {
				// any sampler named "*tex*" sets mIsHydraTex (a "frag" from the network too); slots
				// 1..3 are usually empty: operator[] created them with a null texture, and binding
				// that was an access violation. Bind only what exists.
				auto bindIfAny = [this](unsigned int aSlot, unsigned int aUnit) {
					auto it = mInputTextureList.find(aSlot);
					if (it != mInputTextureList.end() && it->second.texture) it->second.texture->bind(aUnit);
				};
				bindIfAny(0, 253);
				for (unsigned int i{ 0 }; i < 4; i++) bindIfAny(i, 254 + i);
			}
			else {// case VDTextureMode::SHARED, AUDIO, MOVIE,..
				unsigned int activeIdx = getValidTexIndex(mInputTextureIndex);
				if (mInputTextureList[activeIdx].isValid && mInputTextureList[activeIdx].texture) {
					mInputTextureList[activeIdx].texture->bind(0);
				}
			}
			break;
		}
		// second input (iChannel1); PARTS and hydra use the other units themselves
		const bool texture1Bound = mTexture1 && mTextureMode != VDTextureMode::PARTS && !mIsHydraTex;
		if (texture1Bound) mTexture1->bind(1);

		// before setting uniforms!
		gl::ScopedGlslProg glslScope(mShader);
		int texNameEndIndex = 0;
		int channelIndex = 0;
		mUniforms = mShader->getActiveUniforms();
		for (const auto& uniform : mUniforms) {

			uniformName = uniform.getName();
			//CI_LOG_E(mShader->getLabel() + ", getShader uniform name:" + uniform.getName() + ", type:" + toString(uniform.getType()) + ", Location:" + toString(uniform.getLocation()));
			//if (mVDAnimation->isExistingUniform(name)) {
			int uniformType = uniform.getType();
			switch (uniformType)
			{

			case GL_FLOAT: // float 5126 0x1406
				if (uniformName == "TIME" || uniformName == "time") {
					mShader->uniform(uniformName, mVDUniforms->getUniformValue(mVDUniforms->ITIME));
				}
				else {
					if (mVDUniforms->isExistingUniform(uniformName)) {
						mShader->uniform(uniformName, mVDUniforms->getUniformValueByName(uniformName));
					}
					else {
						int l = uniform.getLocation();
						mShader->uniform(uniformName, mUniformValueByLocation[l]);
					}
				}
				break;
			case GL_SAMPLER_2D: // sampler2D 35678 0x8B5E
				texNameEndIndex = uniformName.find("iChannel");
				if (texNameEndIndex != std::string::npos && texNameEndIndex != -1) {
					// NASTY BUG! mShader->uniform(name, (uint32_t)(channelIndex));
					if (mTexture1) {
						// with a second texture, iChannelN is unit N (iChannel0 = input, iChannel1 = texture1);
						// otherwise the samplers in use get units 0, 1, ... in order, which shaders that only
						// sample iChannel1 rely on
						mShader->uniform(uniformName, atoi(uniformName.c_str() + texNameEndIndex + 8));
					}
					else {
						mShader->uniform(uniformName, channelIndex);
					}
					channelIndex++;
				}
				else {
					texNameEndIndex = uniformName.find("tex");
					if (texNameEndIndex != std::string::npos && texNameEndIndex != -1) {
						// hydra fbo
						mIsHydraTex = true;
						// 20210116 TODO 
						mShader->uniform(uniformName, 254 + channelIndex);
						/*
							osc(1,0.5,2).mult(shape(3)).out(o0)
							osc(2,0.5,2).mult(shape(4)).out(o1)
							osc(3,0.5).mult(shape(5)).out(o2)
							osc(4,0.5,2).mult(shape(6)).out(o3)
							src(o2).scale(1.05).rotate(0.1).blend(o1,0.1).blend(o3,0.1).blend(o0,0.1).out(o2)
							render(o2)
						*/
						channelIndex++;
					}
					else {
						// onezero, inputImage
						mShader->uniform(uniformName, 0);
					}
				}

				break;
			case GL_FLOAT_VEC2:// vec2 35664 0x8B50
				if (uniformName == "RENDERSIZE" || uniformName == "resolution") {
					mShader->uniform(uniformName, vec2(mVDParams->getFboWidth(), mVDParams->getFboHeight()));
				}
				else {
					mShader->uniform(uniformName, mVDUniforms->getVec2UniformValueByName(uniformName));
				}
				break;
			case GL_FLOAT_VEC3:// vec3 35665 0x8B51
				mShader->uniform(uniformName, mVDUniforms->getVec3UniformValueByName(uniformName));
				break;
			case GL_FLOAT_VEC4:// vec4 35666 0x8B52
				/*if (uniformName == "iMouse") {
					// mx my =0.0...
					mShader->uniform(uniformName, vec4(mVDUniforms->getUniformValue(mVDUniforms->IMOUSEX), mVDUniforms->getUniformValue(mVDUniforms->IMOUSEY), mVDUniforms->getUniformValue(mVDUniforms->IMOUSEZ), mVDUniforms->getUniformValue(mVDUniforms->IMOUSEW)));
				}
				else {*/
					if (uniformName == "iDate") {
						mShader->uniform(uniformName, vec4(mVDUniforms->getUniformValue(mVDUniforms->IDATEX), mVDUniforms->getUniformValue(mVDUniforms->IDATEY), mVDUniforms->getUniformValue(mVDUniforms->IDATEZ), mVDUniforms->getUniformValue(mVDUniforms->IDATEW)));
						//CI_LOG_E(mShader->getLabel() + ", getShader uniform name:" + uniform.getName() + ", IDATEX:" + toString(mVDUniforms->getUniformValue(mVDUniforms->IDATEX)) + ", IDATEY:" + toString(mVDUniforms->getUniformValue(mVDUniforms->IDATEY)) + ", IDATEZ:" + toString(mVDUniforms->getUniformValue(mVDUniforms->IDATEZ)) + ", IDATEW:" + toString(mVDUniforms->getUniformValue(mVDUniforms->IDATEW)));
					}
					else {
						mShader->uniform(uniformName, mVDUniforms->getVec4UniformValueByName(uniformName));
					}
				//}
				break;
			case GL_INT: // int 5124 0x1404
				// IBEAT 51
				// IBAR 52
				// IBARBEAT 53
				// as an int (2026-11-14): passing the float called glUniform1f on an int uniform, which GL refuses
				// (GL_INVALID_OPERATION), so every "uniform int" of shadertoy.vd (iSteps, iInvert) stayed 0 in the fbo
				// shaders; loops "for (i < iSteps)" never ran. The WebApp's previews already rounded it.
				mShader->uniform(uniformName, (int)std::lround(mVDUniforms->getUniformValueByName(uniformName)));
				break;
			case GL_BOOL: // boolean 35670 0x8B56
				//createBoolUniform(name, mVDAnimation->getUniformIndexForName(name), getBoolUniformValueByName(name)); // get same index as vdanimation
				mShader->uniform(uniformName, mVDUniforms->getUniformValueByName(uniformName));
				break;
			case GL_FLOAT_MAT4: // 35676 0x8B5C ciModelViewProjection
				break;
			default:
				break;
			}
		}

		gl::drawSolidRect(Rectf(0, 0, mVDParams->getFboWidth(), mVDParams->getFboHeight()));
		// don't leave it on unit 1 for the next fbo's shader
		if (texture1Bound) mTexture1->unbind(1);
		// 20220421 TODO use with shader, not directly
		if (mTextureMode == VDTextureMode::MOVIE)
		{			
			gl::ScopedColor scopedColor(Colorf::white());
			gl::ScopedModelMatrix scopedModelMatrix;
			// video disabled
			// 20220421 TODO for not 720p:  gl::scale(vec3(1.0f));
			
		}
		if (mTextureMode == VDTextureMode::TEXT)
		{			
			gl::ScopedColor scopedColor(Colorf::white());
			gl::ScopedModelMatrix scopedModelMatrix;
			if (mTextTexture)
				gl::draw(mTextTexture);
		}

		mRenderedTexture = mFbo->getColorTexture();
		if (!isReady) {
			saveThumbnail(false);
		/*	std::string filename = mName + ".jpg";
			fs::path fr = getAssetPath("") / "thumbs" / filename;

			if (!fs::exists(fr)) {
				CI_LOG_V(fr.string() << " does not exist, creating");
				Surface s8(mRenderedTexture->createSource());
				writeImage(writeFile(fr), s8);
			}*/
		}
	}
	return mRenderedTexture;
}
void VDFboShader::saveThumbnail(bool overwrite) {
	// mName can come from the network (a "frag" event's name): keep [A-Za-z0-9_-], max 40 chars,
	// so it can't leave assets/thumbs, and never let a write error escape into the render loop
	std::string safeName;
	for (char c : mName) {
		if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') safeName += c;
		if (safeName.size() >= 40) break;
	}
	if (safeName.empty()) return;
	try {
		fs::path fr = getAssetPath("") / "thumbs" / (safeName + ".jpg");
		if (!fs::exists(fr) || overwrite) {
			// 320 wide at the fbo's aspect (320x180 for 16:9), like TSWebsocketServer's
			// scripts/thumbs.ts, so the WebApp's Shaders pane loads small files
			Surface s8(mRenderedTexture->createSource());
			const int w = 320;
			const int h = std::max(1, (int)std::lround(w * (double)s8.getHeight() / std::max(1, s8.getWidth())));
			writeImage(writeFile(fr), ip::resizeCopy(s8, s8.getBounds(), ivec2(w, h)));
		}
	}
	catch (const std::exception& e) {
		CI_LOG_W("thumbnail not saved: " << e.what());
	}
}

ci::gl::Texture2dRef VDFboShader::getTexture() {
	if (mValid) {
		if (!isReady) {
			// render once for thumb
			getFboTexture();
			isReady = true;
		}
		getFboTexture();
	}
	return mRenderedTexture;
}
ci::gl::Texture2dRef VDFboShader::getRenderedTexture() {

	return mRenderedTexture;
}

bool									VDFboShader::isValid() {
	return mValid;
};

std::string								VDFboShader::getShaderName() {
	return mShaderName;
};

std::vector<ci::gl::GlslProg::Uniform>	VDFboShader::getUniforms() {
	return mUniforms;
};

void VDFboShader::assignInputTexture(ci::gl::Texture2dRef aTextureRef, const std::string& aName) {
	// the live audio texture (AUDIO mode refreshes it every frame); "audio" is its pool entry
	if (aName == "audio" || aName == mVDAnimation->getAudioTextureName()) {
		setFboTextureAudioMode();
		return;
	}
	// any other texture: IMAGE mode, so this fbo's own source (AUDIO/SHARED/NDI/SEQUENCE refresh
	// slot 0 every frame) doesn't overwrite it. A video it showed keeps playing in the pool
	if (mTextureMode != VDTextureMode::IMAGE && mTextureMode != VDTextureMode::PARTS) mTextureMode = VDTextureMode::IMAGE;
	mTypestr = "image";
	mCurrentFilename = mTextureName = aName;
	setInputTextureRefByIndex(0, aTextureRef, aName);
}
