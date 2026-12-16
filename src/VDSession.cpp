//
//  VDsession.cpp
//

#include "jsoncpp/json.h"
#include <cctype>
#include "VDSession.h"
#include "VDAccessToken.h"
#include "cinder/Json.h"

using namespace videodromm;

namespace {
	// cinder::log::Entry's destructor (implicitly noexcept, see Cinder/src/cinder/Log.cpp) writes
	// to every registered logger, including the always-on Windows Event Log logger, which runs
	// codecvt_utf8_utf16::from_bytes() on the text unconditionally and throws std::range_error if
	// it isn't valid UTF-8. That throw escapes the noexcept destructor straight into
	// std::terminate(), bypassing any try/catch around the CI_LOG_E(...) call that triggered it -
	// asio::error_code::message() returns OS error text in the system's ANSI codepage (e.g. on a
	// French Windows install, common socket errors come back with accented characters), which is
	// not valid UTF-8, so it must never be logged as-is. Strip anything non-ASCII before it can
	// reach CI_LOG_E.
	std::string sanitizeForLog(const std::string &in) {
		std::string out;
		out.reserve(in.size());
		for (unsigned char c : in) {
			out += (c < 0x80) ? static_cast<char>(c) : '?';
		}
		return out;
	}
}

VDSession::VDSession(VDSettingsRef aVDSettings, VDAnimationRef aVDAnimation, VDUniformsRef aVDUniforms, VDMixRef aVDMix)
{
	CI_LOG_V("VDSession ctor");
	{
		GLint maxTexUnits = 0, maxCombined = 0;
		glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxTexUnits);
		glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &maxCombined);
		CI_LOG_V( "GL_MAX_TEXTURE_IMAGE_UNITS=" << maxTexUnits << " GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS=" << maxCombined ); // 32 on my machine, 16 on Mac
	}
	mVDSettings = aVDSettings;
	mVDAnimation = aVDAnimation;
	mVDUniforms = aVDUniforms;
	// Mix
	mVDMix = aVDMix;
	// Params
	mVDParams = VDParams::create();

	// Animation
	// TODO: needed? mVDAnimation->tapTempo();
	// fbo
	gl::Fbo::Format format;
	//format.setSamples( 4 ); // uncomment this to enable 4x antialiasing

	fboFmt.setColorTextureFormat(fmt);
	mWarpsFbo = gl::Fbo::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), format.depthTexture());
	mPostFbo = gl::Fbo::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), format.depthTexture());
	mPostFboPrevious = gl::Fbo::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), format.depthTexture());
	mFxFbo = gl::Fbo::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), format.depthTexture());
	mGlslPost = gl::GlslProg::create(gl::GlslProg::Format().vertex(mVDParams->getDefaultVertexString()).fragment(loadAsset("post.glsl")));
	mGlslFx = gl::GlslProg::create(gl::GlslProg::Format().vertex(mVDParams->getDefaultVertexString()).fragment(loadAsset("fx.glsl")));
	mWarpTexture = ci::gl::Texture::create(mVDParams->getFboWidth(), mVDParams->getFboHeight(), ci::gl::Texture::Format().loadTopDown());
	// adjust the content size of the warps

	// TODO 20200305 if (getFboRenderedTexture(0)) Warp::setSize(mWarpList, getFboRenderedTexture(0)->getSize());
	Warp::setSize(mWarpList, ivec2(mVDParams->getFboWidth(), mVDParams->getFboHeight())); //
	// initialize warps
	mSettings = getAssetPath("") / resolveFolder(mVDMix->getAssetsPath()) / "warps.xml";
	if (fs::exists(mSettings)) {
		// load warp settings from file if one exists
		mWarpList = Warp::readSettings(loadFile(mSettings));
	}
	else {
		// otherwise create a warp from scratch
		mWarpList.push_back(WarpPerspectiveBilinear::create());
	}
	loadFolder(mVDMix->getAssetsPath());

	// Modes
	mModesList[VDDisplayMode::FX] = "Fx";
	mModesList[VDDisplayMode::POST] = "Post";
	mModesList[VDDisplayMode::WARP] = "Warp";

	// reset no matter what, so we don't miss anything
	cmd = -1;
	mFreqWSSend = false;
	reset();

	mCurrentBlend = 0;

}
void VDSession::loadFromJsonFile(const fs::path& jsonFile) {
	if (fs::exists(jsonFile)) {
		JsonTree json(loadFile(jsonFile));
		fboFromJson(json);
	}
}
void VDSession::setupHttpClient() {

}
void VDSession::loadShaderFromHttp(const std::string& url, unsigned int aFboIndex) {
	httpsUrl = std::make_shared<http::Url>(access::withToken(mApiurl + url));
	makeRequest(httpsUrl, aFboIndex);
}
void VDSession::makeRequest(http::UrlRef url, unsigned int aFboIndex)
{
	auto request = std::make_shared<http::Request>(http::RequestMethod::GET, url);
	request->appendHeader(http::Connection(http::Connection::Type::CLOSE));
	request->appendHeader(http::Accept());

	// aFboIndex by value: this handler runs after makeRequest() has returned
	auto onComplete = [&, aFboIndex](asio::error_code ec, http::ResponseRef response) {
		// asio's io_context::poll() has no exception safety net around handler dispatch: any
		// exception escaping this lambda (bad JSON, formatting, logging, ...) reaches
		// std::terminate() and takes down the whole app, so it must never propagate out.
		try {
			//texture = ci::gl::Texture::create(loadImage(ci::DataSourceBuffer::create(response->getContent()),
			//	ImageSource::Options(), ".jpg"));
			app::console() << response->getHeaders() << std::endl;
			app::console() << "Content: " << std::endl;
			auto content = response->getContent();
			std::string jsonStr(static_cast<const char*>(content->getData()), content->getSize());
			::Json::Features features;
			features.allowComments_ = true;
			features.strictRoot_ = true;
			::Json::Reader reader(features);
			::Json::Value value;
			reader.parse(jsonStr, value, false);
			CI_LOG_I(value.toStyledString());
			int found = 0;
			auto types = value.getMemberNames();
			for (auto &typeName : types) {
				auto &typeObj = value[typeName];
				if (typeName == "title") {
					found++;
				}
				if (typeName == "content") {
					found++;
				}
			}
			if (found == 2) {
				auto &titleObj = value["title"];
				auto &contentObj = value["content"];
				// aFboIndex was previously ignored here, so loadShaderFromHttp always landed on fbo 0
				mVDMix->setFragmentShaderString(contentObj.asString(), titleObj.asString(), aFboIndex);
			}
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeRequest onComplete exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeRequest onComplete: unknown exception" << std::endl;
		}
	};
	auto onError = [](asio::error_code ec, const http::UrlRef &url, http::ResponseRef response) {
		try {
			// see sanitizeForLog's comment above: ec.message() can be non-UTF-8 localized OS text
			CI_LOG_E(sanitizeForLog(ec.message()) << " val: " << ec.value() << " Url: " << url->to_string());
			if (response) {
				app::console() << "Headers: " << std::endl;
				app::console() << response->getHeaders() << std::endl;
			}
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeRequest onError exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeRequest onError: unknown exception" << std::endl;
		}
	};

	// dispatch by protocol, not port: the folder/shader browser API runs on a non-standard
	// port (e.g. http://localhost:40088/), which port()==80/443 would silently miss
	if (url->protocol() == "https") {
		sslSession = std::make_shared<http::SslSession>(request, onComplete, onError);
		sslSession->start();
	}
	else {
		session = std::make_shared<http::Session>(request, onComplete, onError);
		session->start();
	}
}
namespace {
	// both /api/folders and /api/folders/{folder}/{extension} return a plain JSON array of
	// strings (folder names, and shader filenames with their extension, e.g. "BinarySerpents.glsl")
	void parseStringArray(const ::Json::Value& aValue, std::vector<std::string>& aOut) {
		aOut.clear();
		for (::Json::ArrayIndex i = 0; i < aValue.size(); i++) {
			if (aValue[i].isString()) {
				aOut.push_back(aValue[i].asString());
			}
		}
	}
}
// each listed folder's project from its track.json (small files, read once per listing); a missing or broken file = no project
void VDSession::readFolderProjects() {
	mFolderProjects.clear();
	const fs::path glsl = getAssetPath("") / "glsl";
	for (const auto& folder : mFolderList) {
		try {
			const fs::path file = glsl / folder / "track.json";
			if (!fs::exists(file)) continue;
			std::string text = loadString(loadFile(file));
			::Json::Reader reader;
			::Json::Value value;
			if (!reader.parse(text, value, false) || !value.isObject()) continue;
			const ::Json::Value project = value["project"];
			if (project.isString() && !project.asString().empty()) {
				std::string p = project.asString();
				for (auto& c : p) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
				mFolderProjects[folder] = p;
			}
		}
		catch (const std::exception& e) {
			CI_LOG_W("track.json of " << folder << " not read: " << e.what());
		}
	}
}
void VDSession::listFolders() {
	httpsUrl = std::make_shared<http::Url>(access::withToken(mApiurl + "api/folders"));
	makeFolderListRequest(httpsUrl);
}
void VDSession::listShaders(const std::string& aFolder, const std::string& aExtension) {
	httpsUrl = std::make_shared<http::Url>(access::withToken(mApiurl + "api/folders/" + aFolder + "/" + aExtension));
	makeShaderListRequest(httpsUrl);
}
void VDSession::loadShaderFromFolder(const std::string& aFolder, const std::string& aExtension, const std::string& aName) {
	// into the selected fbo (the last fbo pane clicked, highlighted in purple)
	unsigned int aFboIndex = mVDMix->getSelectedFbo();
	httpsUrl = std::make_shared<http::Url>(access::withToken(mApiurl + "api/folders/" + aFolder + "/" + aExtension + "/" + aName));
	// aName is the listed filename (e.g. "BinarySerpents.glsl") - strip the extension for a cleaner display title
	std::string title = aName;
	std::size_t dotIndex = title.find_last_of('.');
	if (dotIndex != std::string::npos) title = title.substr(0, dotIndex);
	makeShaderContentRequest(httpsUrl, aFboIndex, title);
}
void VDSession::makeFolderListRequest(http::UrlRef url) {
	app::console() << "VDSession::makeFolderListRequest url: " << url->to_string() << std::endl;

	auto request = std::make_shared<http::Request>(http::RequestMethod::GET, url);
	request->appendHeader(http::Connection(http::Connection::Type::CLOSE));
	request->appendHeader(http::Accept());

	auto onComplete = [&](asio::error_code ec, http::ResponseRef response) {
		// see the comment in makeRequest's onComplete: never let an exception escape a
		// handler dispatched from asio::io_context::poll(), or the app terminates.
		try {
			auto content = response->getContent();
			std::string jsonStr(static_cast<const char*>(content->getData()), content->getSize());
			::Json::Features features;
			features.allowComments_ = true;
			features.strictRoot_ = false;
			::Json::Reader reader(features);
			::Json::Value value;
			reader.parse(jsonStr, value, false);
			parseStringArray(value, mFolderList);
			readFolderProjects();
			CI_LOG_I("listFolders: " << mFolderList.size() << " folders");
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeFolderListRequest onComplete exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeFolderListRequest onComplete: unknown exception" << std::endl;
		}
	};
	auto onError = [](asio::error_code ec, const http::UrlRef &url, http::ResponseRef response) {
		try {
			// see sanitizeForLog's comment above: ec.message() can be non-UTF-8 localized OS text
			CI_LOG_E(sanitizeForLog(ec.message()) << " val: " << ec.value() << " Url: " << url->to_string());
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeFolderListRequest onError exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeFolderListRequest onError: unknown exception" << std::endl;
		}
	};

	if (url->protocol() == "https") {
		sslSession = std::make_shared<http::SslSession>(request, onComplete, onError);
		sslSession->start();
	}
	else {
		session = std::make_shared<http::Session>(request, onComplete, onError);
		session->start();
	}
}
void VDSession::makeShaderListRequest(http::UrlRef url) {
	auto request = std::make_shared<http::Request>(http::RequestMethod::GET, url);
	request->appendHeader(http::Connection(http::Connection::Type::CLOSE));
	request->appendHeader(http::Accept());

	auto onComplete = [&](asio::error_code ec, http::ResponseRef response) {
		// see the comment in makeRequest's onComplete: never let an exception escape a
		// handler dispatched from asio::io_context::poll(), or the app terminates.
		try {
			auto content = response->getContent();
			std::string jsonStr(static_cast<const char*>(content->getData()), content->getSize());
			::Json::Features features;
			features.allowComments_ = true;
			features.strictRoot_ = false;
			::Json::Reader reader(features);
			::Json::Value value;
			reader.parse(jsonStr, value, false);
			parseStringArray(value, mShaderList);
			CI_LOG_I("listShaders: " << mShaderList.size() << " shaders");
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeShaderListRequest onComplete exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeShaderListRequest onComplete: unknown exception" << std::endl;
		}
	};
	auto onError = [](asio::error_code ec, const http::UrlRef &url, http::ResponseRef response) {
		try {
			// see sanitizeForLog's comment above: ec.message() can be non-UTF-8 localized OS text
			CI_LOG_E(sanitizeForLog(ec.message()) << " val: " << ec.value() << " Url: " << url->to_string());
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeShaderListRequest onError exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeShaderListRequest onError: unknown exception" << std::endl;
		}
	};

	if (url->protocol() == "https") {
		sslSession = std::make_shared<http::SslSession>(request, onComplete, onError);
		sslSession->start();
	}
	else {
		session = std::make_shared<http::Session>(request, onComplete, onError);
		session->start();
	}
}
void VDSession::makeShaderContentRequest(http::UrlRef url, unsigned int aFboIndex, const std::string& aName) {
	auto request = std::make_shared<http::Request>(http::RequestMethod::GET, url);
	request->appendHeader(http::Connection(http::Connection::Type::CLOSE));
	request->appendHeader(http::Accept());

	// unlike loadShaderFromHttp's endpoint (a {"title":...,"content":...} JSON wrapper), this one
	// returns the raw GLSL fragment shader source directly as the response body
	auto onComplete = [&, aFboIndex, aName](asio::error_code ec, http::ResponseRef response) {
		// see the comment in makeRequest's onComplete: never let an exception escape a
		// handler dispatched from asio::io_context::poll(), or the app terminates.
		try {
			auto content = response->getContent();
			std::string shaderSource(static_cast<const char*>(content->getData()), content->getSize());
			mVDMix->setFragmentShaderStringAtIndex(shaderSource, aName, aFboIndex);
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeShaderContentRequest onComplete exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeShaderContentRequest onComplete: unknown exception" << std::endl;
		}
	};
	auto onError = [](asio::error_code ec, const http::UrlRef &url, http::ResponseRef response) {
		try {
			// see sanitizeForLog's comment above: ec.message() can be non-UTF-8 localized OS text
			CI_LOG_E(sanitizeForLog(ec.message()) << " val: " << ec.value() << " Url: " << url->to_string());
		}
		catch (const std::exception &e) {
			app::console() << "VDSession::makeShaderContentRequest onError exception: " << e.what() << std::endl;
		}
		catch (...) {
			app::console() << "VDSession::makeShaderContentRequest onError: unknown exception" << std::endl;
		}
	};

	if (url->protocol() == "https") {
		sslSession = std::make_shared<http::SslSession>(request, onComplete, onError);
		sslSession->start();
	}
	else {
		session = std::make_shared<http::Session>(request, onComplete, onError);
		session->start();
	}
}

// assets/mix.json's "settings": {"assetspath": "<name>", "assetsfolder": "glsl"} is what the app
// loads at startup. Only those two keys are rewritten; the rest of the file is kept.
std::string VDSession::getDefaultFolder() {
	if (!mDefaultFolderRead) {
		mDefaultFolderRead = true;
		try {
			ci::Json mix = ci::loadJson(getAssetPath("") / "mix.json");
			mDefaultFolder = mix.value("settings", ci::Json::object()).value("assetspath", std::string());
		}
		catch (const std::exception& e) {
			CI_LOG_W("getDefaultFolder: assets/mix.json not read: " << e.what());
		}
	}
	return mDefaultFolder;
}

bool VDSession::setDefaultFolder(const string& aFolder) {
	const fs::path mixPath = getAssetPath("") / "mix.json";
	try {
		ci::Json mix = fs::exists(mixPath) ? ci::loadJson(mixPath) : ci::Json::object();
		// "glsl/ambivalence" -> assetsfolder "glsl" + assetspath "ambivalence" (the vs2017 apps
		// only read assetspath, so it stays a bare name)
		const std::string resolved = resolveFolder(aFolder);
		const size_t slash = resolved.find_last_of('/');
		ci::Json& settings = mix["settings"];
		if (!settings.is_object()) settings = ci::Json::object();
		settings["assetspath"] = slash == std::string::npos ? resolved : resolved.substr(slash + 1);
		if (slash == std::string::npos) settings.erase("assetsfolder");
		else settings["assetsfolder"] = resolved.substr(0, slash);
		ci::writeJson(mixPath, mix, 2);
		mDefaultFolder = settings["assetspath"].get<std::string>();
		mDefaultFolderRead = true;
		CI_LOG_I("default folder: " << resolved << " (assets/mix.json)");
		return true;
	}
	catch (const std::exception& e) {
		CI_LOG_E("setDefaultFolder " << aFolder << ": " << e.what());
		return false;
	}
}

std::string VDSession::resolveFolder(const string& aFolder) {
	if (aFolder.empty()) return aFolder;
	const fs::path assets = getAssetPath("");
	// assets/glsl first (where TSWebsocketServer's /api/folders lists them), then the assets root.
	// A name present in both (e.g. "audio") goes to whichever holds a mix.json or fbo0.json.
	const std::string candidates[2] = { "glsl/" + aFolder, aFolder };
	for (const auto& c : candidates) {
		if (fs::exists(assets / c / "mix.json") || fs::exists(assets / c / "fbo0.json")) return c;
	}
	for (const auto& c : candidates) {
		if (fs::is_directory(assets / c)) return c;
	}
	return aFolder;
}

bool VDSession::loadFolder(const string& aFolderName) {
	// already-resolved paths ("glsl/boomer", e.g. a saved mix.json assetspath) resolve to themselves
	const std::string aFolder = resolveFolder(aFolderName);
	unsigned int f = 0;
	bool found = true;
	mVDSettings->setMsg(aFolder);
	{
		const size_t slash = aFolder.find_last_of('/');
		mLoadedFolder = slash == std::string::npos ? aFolder : aFolder.substr(slash + 1);
		mFolderLoadCount++;
	}
	// cursor follow: the folder's mix.json "settings": {"cursorfollow": "<part of a window title>"}; a folder
	// without it stops it, so iMouse is free again for the other folders' shaders
	{
		std::string follow;
		const fs::path mixFile = getAssetPath("") / aFolder / "mix.json";
		if (fs::exists(mixFile)) {
			try {
				ci::Json mix = ci::loadJson(mixFile);
				follow = mix.value("settings", ci::Json::object()).value("cursorfollow", std::string());
			}
			catch (const std::exception& e) {
				CI_LOG_W("loadFolder " << aFolder << ": mix.json cursorfollow not read: " << e.what());
			}
		}
		setCursorFollowWindow(follow);
		mCursorFollowFound = false;
	}
	// a folder with its own fbos replaces every fbo of the previous one (without this, fbos past
	// this folder's count stayed, and fbo0 was appended at the end, see createFboShaderTexture)
	// the previous fbos, put back if not one fbo of this folder loads
	VDFboShaderList previousFbos;
	const bool replacesFbos = fs::exists(getAssetPath("") / aFolder / "fbo0.json");
	if (replacesFbos) {
		// a new folder starts its shaders from 0 on the free clock (no wav or video: they run at
		// once); a wav (cueAudioFile) or a video (updateVideoSources) then takes the clock, paused
		mVDMix->resetClocks();
		previousFbos = mVDMix->takeFboShaderList();
	}
	if (aFolder != resolveFolder(mVDMix->getAssetsPath())) {
		// find mix.json
		std::string mixFileName = "mix.json";
		fs::path mixFile = getAssetPath("") / aFolder / mixFileName;
		if (fs::exists(mixFile)) {
			// only clear when the folder brings fbos: an empty list made every fbo getter index
			// mFboShaderList[size()-1] = [UINT_MAX] (access violation)
			if (fs::exists(getAssetPath("") / aFolder / "fbo0.json")) mVDMix->clearFboShaderList();
			try {
				mVDMix->restore(mixFile);
			}
			catch (const std::exception& e) {
				CI_LOG_W("mix.json not read: " << mixFile.string() << " " << e.what());
			}
		}
	}

	// find fbo...json
	while (found) {
		std::string jsonFileName = "fbo" + toString(f) + ".json";

		fs::path jsonFile = getAssetPath("") / aFolder / jsonFileName;
		if (fs::exists(jsonFile)) {
			//loadFromJsonFile(jsonFile)->createShader()->createUniforms()->compile()->createFboWhenSuccess()->addToFboList();
			// a malformed fbo json (e.g. half-synced, or edited live) skips that fbo instead of
			// crashing the app during draw()
			try {
				JsonTree json(loadFile(jsonFile));
				fboFromJson(json, f, aFolder);
			}
			catch (const std::exception& e) {
				CI_LOG_W("fbo json not loaded: " << jsonFile.string() << " " << e.what());
			}
			f++;
		}
		else {
			found = false;
		}
	} //while

	if (replacesFbos) {
		if (mVDMix->getFboShaderListSize() == 0 && !previousFbos.empty()) {
			CI_LOG_W("loadFolder " << aFolder << ": no fbo loaded, the previous ones are kept");
			mVDMix->restoreFboShaderList(std::move(previousFbos));
		}
		else {
			mVDMix->releaseUnusedVideoSources();
		}
	}

	return !found;
}
std::string VDSession::getLoadedFolder() {
	if (mLoadedFolder.empty()) {
		// nothing loaded through loadFolder() yet: the folder the mix was restored from at startup
		const std::string path = mVDMix->getAssetsPath();
		const size_t slash = path.find_last_of('/');
		return slash == std::string::npos ? path : path.substr(slash + 1);
	}
	return mLoadedFolder;
}
void VDSession::toggleUI() {
	mShowUI = !mShowUI;
};
bool VDSession::showUI() {
	return mShowUI;
};

#if defined( CINDER_MSW )
#include "cinder/msw/CinderMsw.h"
namespace {
	struct CursorFollowSearch {
		std::wstring	title;
		HWND			best = nullptr;
		LONG			bestArea = 0;
	};
	BOOL CALLBACK cursorFollowEnum(HWND aHwnd, LPARAM aParam) {
		auto* search = reinterpret_cast<CursorFollowSearch*>(aParam);
		if (!IsWindowVisible(aHwnd) || IsIconic(aHwnd)) return TRUE;
		DWORD pid = 0;
		GetWindowThreadProcessId(aHwnd, &pid);
		if (pid == GetCurrentProcessId()) return TRUE;	// never our own windows
		wchar_t text[512];
		if (GetWindowTextW(aHwnd, text, 512) <= 0) return TRUE;
		if (std::wstring(text).find(search->title) == std::wstring::npos) return TRUE;
		RECT rc;
		GetClientRect(aHwnd, &rc);
		const LONG area = (rc.right - rc.left) * (rc.bottom - rc.top);
		// several matches (Live's second window has the same title): the largest
		if (area > search->bestArea) { search->best = aHwnd; search->bestArea = area; }
		return TRUE;
	}
}
#endif

// iCursor back to "outside" (w = -1): a shader then shows the whole window. Written only when it isn't already,
// so a folder without cursorfollow (loadFolder clears it) doesn't keep the last cursor (review 2026-11-28)
static void cursorOutside(VDUniformsRef aUniforms) {
	if (aUniforms->getVec4UniformValueByName("iCursor").w != -1.0f)
		aUniforms->setVec4UniformValueByIndex(aUniforms->ICURSOR, vec4(0.0f, 0.0f, 0.0f, -1.0f));
}

void VDSession::updateCursorFollow() {
	if (!isCursorFollowing()) {
		cursorOutside(mVDUniforms);
		mCursorFollowFound = false;
		return;
	}
#if defined( CINDER_MSW )
	const double now = getElapsedSeconds();
	HWND hwnd = (HWND)mCursorFollowHwnd;
	// look the window up again every 2 s (moved to another window, or a second window opened), at once if it's gone
	if (!hwnd || !IsWindow(hwnd) || now - mCursorFollowLastFind > 2.0) {
		CursorFollowSearch search;
		search.title = ci::msw::toWideString(mCursorFollowWindow);
		EnumWindows(cursorFollowEnum, reinterpret_cast<LPARAM>(&search));
		hwnd = search.best;
		mCursorFollowHwnd = hwnd;
		mCursorFollowLastFind = now;
	}
	if (!hwnd || IsIconic(hwnd)) {
		cursorOutside(mVDUniforms);
		mCursorFollowFound = false;
		return;
	}
	// the client area: what OBS's Window Capture sends by default ("Client area" ticked)
	RECT rc;
	POINT topLeft = { 0, 0 };
	if (!GetClientRect(hwnd, &rc) || !ClientToScreen(hwnd, &topLeft) || rc.right <= 0 || rc.bottom <= 0) {
		cursorOutside(mVDUniforms);
		mCursorFollowFound = false;
		return;
	}
	mCursorFollowFound = true;
	POINT cursor;
	if (!GetCursorPos(&cursor)) return;
	const float u = (float)(cursor.x - topLeft.x) / (float)rc.right;
	const float v = (float)(cursor.y - topLeft.y) / (float)rc.bottom;
	const bool inside = u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f;
	// the primary button, also when the mouse's buttons are swapped
	const int button = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
	const bool down = (GetAsyncKeyState(button) & 0x8000) != 0;
	if (down && !mCursorFollowWasDown && inside) mCursorFollowClickTime = now;
	mCursorFollowWasDown = down;
	const float pulse = (float)math<double>::clamp(1.0 - (now - mCursorFollowClickTime) / 0.6, 0.0, 1.0);
	const float x = math<float>::clamp(u, 0.0f, 1.0f) * mVDParams->getFboWidth();
	const float y = (1.0f - math<float>::clamp(v, 0.0f, 1.0f)) * mVDParams->getFboHeight();
	const float w = inside ? (down ? 1.0f : 0.0f) : -1.0f;
	// straight into the uniform, not through the mediator: no websocket message 60 times a second.
	// Its own vec4 iCursor, not iMouse (which the UI uses).
	mVDUniforms->setVec4UniformValueByIndex(mVDUniforms->ICURSOR, vec4(x, y, pulse, w));
#else
	// TODO Mac: CGEventGetLocation + CGWindowListCopyWindowInfo for the window's bounds
	mCursorFollowFound = false;
#endif
}

std::string VDSession::getModeName(unsigned int aMode) {
	if (aMode > mModesList.size() - 1) aMode = mModesList.size() - 1;
	// with the program chain, Post mode shows the program: the mix with its effects
	if (mProgramChain && aMode == VDDisplayMode::POST) return "Mix";
	return mModesList[aMode];
}
unsigned int VDSession::getModesCount() {
	return mModesList.size();
};
void VDSession::update() {

	// fps calculated in main app
	mVDAnimation->update();
	// after the animation, which rebuilds iMouse from iMouseX..W every frame
	updateCursorFollow();
	// video frames first, so every fbo rendering below (and every fbo using a video from the
	// shared pool) sees this frame's image
	mVDMix->updateVideoSources();

	mVDMix->getMixetteTexture(0);

	// Post/Fx sample the mixette (not the warps), and warps can show Post or Fx: those first
	mGpuTimerPost.begin();
	renderPostToFbo();
	mGpuTimerPost.end();
	// Fx (a 64-step ray march) only when something shows it: Fx mode, a warp on Fx, or the UI's Fx thumbnail asked
	// for it (requestFxPreview(), once per frame while it's drawn). It used to also run every 100 frames for that
	// thumbnail alone: a periodic hitch (studies/mixette-fx.md).
	if (mVDUniforms->getUniformValue(mVDUniforms->IDISPLAYMODE) == VDDisplayMode::FX || isWarpUsingFx() || mFxPreviewRequested) {
		mGpuTimerFx.begin();
		renderFxToFbo();
		mGpuTimerFx.end();
	}
	mFxPreviewRequested = false;
	mGpuTimerWarps.begin();
	renderWarpsToFbo();
	mGpuTimerWarps.end();
}
void VDSession::renderPostToFbo()
{
	// last frame's post becomes iPrevious: the vignette's edge trail (iVignette + iEdge) pushes it outward
	std::swap(mPostFbo, mPostFboPrevious);
	{
		gl::ScopedFramebuffer fbScp(mPostFbo);
		// clear out the FBO with black
		gl::clear(Color::black());
		//gl::clear(ColorA(0.4f, 0.8f, 0.0f, 0.3f));

		// setup the viewport to match the dimensions of the FBO
		gl::ScopedViewport scpVp(ivec2(0), mPostFbo->getSize());
		// fbo-sized matrices, not the window's (a resized window truncated the output)
		gl::ScopedMatrices scpMtx;
		gl::setMatricesWindow(mPostFbo->getSize());

		// texture binding must be before ScopedGlslProg
		//
		// the flat, un-warped mixette - not mWarpTexture (renderWarpsToFbo()'s output). Post/Fx
		// used to look correct before any warp had actually been reshaped, purely because the
		// default warp mesh happened to be an undistorted full-frame rectangle - so sampling the
		// warped output here was invisible until a warp was genuinely resized/reshaped ("post/fx
		// mode worked fine until you started with warp mode"). Post/Fx are meant to preview the
		// flat composited content regardless of how it's physically projected; the warped/
		// distorted result belongs only to the dedicated Warp display mode.
		mVDMix->getRenderedMixetteTexture(0)->bind(10);
		mPostFboPrevious->getColorTexture()->bind(12);
		gl::ScopedGlslProg prog(mGlslPost);

		// not used yet mGlslPost->uniform("TIME", getUniformValue(mVDUniforms->ITIME) - mVDSettings->iStart);;
		mGlslPost->uniform("iResolution", vec3(mVDParams->getFboWidth(), mVDParams->getFboHeight(), 1.0));
		mGlslPost->uniform("iColor", vec3(mVDUniforms->getUniformValue(mVDUniforms->ICOLORX), mVDUniforms->getUniformValue(mVDUniforms->ICOLORY), mVDUniforms->getUniformValue(mVDUniforms->ICOLORZ)));
		mGlslPost->uniform("iChannel0", 10); // texture unit 10 (post)
		mGlslPost->uniform("iPrevious", 12); // texture unit 12: last frame's post output
		// tmp 20210102
		float iz = mVDUniforms->getUniformValue(mVDUniforms->IZOOM);
		mGlslPost->uniform("iTime", mVDUniforms->getUniformValue(mVDUniforms->ITIME));
		mGlslPost->uniform("iTempoTime", mVDUniforms->getUniformValue(mVDUniforms->ITEMPOTIME));
		mGlslPost->uniform("iRatio", mVDUniforms->getUniformValue(mVDUniforms->IRATIO));
		mGlslPost->uniform("iSobel", mVDUniforms->getUniformValue(mVDUniforms->ISOBEL));
		mGlslPost->uniform("iExposure", mVDUniforms->getUniformValue(mVDUniforms->IEXPOSURE));
		mGlslPost->uniform("iTrixels", mVDUniforms->getUniformValue(mVDUniforms->ITRIXELS)); // trixels if > 0.
		mGlslPost->uniform("iPixelate", mVDUniforms->getUniformValue(mVDUniforms->IPIXELATE)); // pixelate if < 1.
		mGlslPost->uniform("iZoom", mVDUniforms->getUniformValue(mVDUniforms->IZOOM));
		mGlslPost->uniform("iGlitch", mVDUniforms->getUniformValue(mVDUniforms->IGLITCH));
		mGlslPost->uniform("iChromatic", mVDUniforms->getUniformValue(mVDUniforms->ICHROMATIC));
		mGlslPost->uniform("iPar5", mVDUniforms->getUniformValue(mVDUniforms->IPAR5));
		mGlslPost->uniform("iFlipV", mVDUniforms->getUniformValue(mVDUniforms->IFLIPPOSTV));
		mGlslPost->uniform("iFlipH", mVDUniforms->getUniformValue(mVDUniforms->IFLIPPOSTH));
		mGlslPost->uniform("iInvert", mVDUniforms->getUniformValue(mVDUniforms->IINVERT));
		mGlslPost->uniform("iToggle", mVDUniforms->getUniformValue(mVDUniforms->ITOGGLE));
		mGlslPost->uniform("iGreyScale", mVDUniforms->getUniformValue(mVDUniforms->IGREYSCALE));
		mGlslPost->uniform("iVignette", mVDUniforms->getUniformValue(mVDUniforms->IVIGNETTE));
		mGlslPost->uniform("iVAmount", mVDUniforms->getUniformValue(mVDUniforms->IVAMOUNT)); // vignette size (1 = the frame height, 2026-12-08)
		mGlslPost->uniform("iEdge", mVDUniforms->getUniformValue(mVDUniforms->IEDGE)); // vignette: repeat its border pixels outside it
		mGlslPost->uniform("iSteps", mVDUniforms->getUniformValue(mVDUniforms->ISTEPS)); // vignette trail speed
		mGlslPost->uniform("iFrame", (float)getElapsedFrames()); // vignette trail: under 1 px per frame, moves on some frames only
		mGlslPost->uniform("iAlpha", mVDUniforms->getUniformValue(mVDUniforms->IALPHA));
		mGlslPost->uniform("iRedMultiplier", mVDUniforms->getUniformValue(mVDUniforms->IFRX));
		mGlslPost->uniform("iGreenMultiplier", mVDUniforms->getUniformValue(mVDUniforms->IFGX));
		mGlslPost->uniform("iBlueMultiplier", mVDUniforms->getUniformValue(mVDUniforms->IFBX));
		mGlslPost->uniform("iRenderXYX", mVDUniforms->getUniformValue(mVDUniforms->IRENDERXYX));
		mGlslPost->uniform("iRenderXYY", mVDUniforms->getUniformValue(mVDUniforms->IRENDERXYY));
		mGlslPost->uniform("iMouse", mVDUniforms->getVec4UniformValueByName("iMouse"));
		gl::drawSolidRect(Rectf(0, 0, mVDParams->getFboWidth(), mVDParams->getFboHeight()));
	}
}
void VDSession::renderFxToFbo()
{
	{
		gl::ScopedFramebuffer fbScp(mFxFbo);
		// clear out the FBO with black
		//gl::clear(Color::black());
		gl::clear(ColorA(0.4f, 0.8f, 0.0f, 0.3f));

		// setup the viewport to match the dimensions of the FBO
		gl::ScopedViewport scpVp(ivec2(0), mFxFbo->getSize());
		// fbo-sized matrices, not the window's (a resized window truncated the output)
		gl::ScopedMatrices scpMtx;
		gl::setMatricesWindow(mFxFbo->getSize());

		// texture binding must be before ScopedGlslProg
		//
		// same reasoning as renderPostToFbo(): the flat program, not the warped mWarpTexture; with the chain on, the
		// post output (rendered just before), so the height field shows the effects too
		getProgramTexture()->bind(11);
		gl::ScopedGlslProg prog(mGlslFx);

		mGlslFx->uniform("iResolution", vec3(mVDParams->getFboWidth(), mVDParams->getFboHeight(), 1.0));
		mGlslFx->uniform("iChannel0", 11); // texture unit 11 (fx)
		mGlslFx->uniform("iChannel1", 11); // texture audio (unused by fx.glsl; kept in range)
		mGlslFx->uniform("iTime", mVDUniforms->getUniformValue(mVDUniforms->ITIME));
		mGlslFx->uniform("iGreyScale", mVDUniforms->getUniformValue(mVDUniforms->IGREYSCALE));
		mGlslFx->uniform("iGlitch", mVDUniforms->getUniformValue(mVDUniforms->IGLITCH));
		mGlslFx->uniform("iFreq0", mVDUniforms->getUniformValue(mVDUniforms->IFREQ0));
		mGlslFx->uniform("iMouse", mVDUniforms->getVec4UniformValueByName("iMouse"));

		mGlslFx->uniform("iTempoTime", mVDUniforms->getUniformValue(mVDUniforms->ITEMPOTIME));
		mGlslFx->uniform("iRatio", mVDUniforms->getUniformValue(mVDUniforms->IRATIO));
		mGlslFx->uniform("iSobel", mVDUniforms->getUniformValue(mVDUniforms->ISOBEL));
		mGlslFx->uniform("iExposure", mVDUniforms->getUniformValue(mVDUniforms->IEXPOSURE));
		mGlslFx->uniform("iTrixels", mVDUniforms->getUniformValue(mVDUniforms->ITRIXELS)); // trixels if > 0.
		mGlslFx->uniform("iPixelate", mVDUniforms->getUniformValue(mVDUniforms->IPIXELATE)); // pixelate if < 1.
		mGlslFx->uniform("iZoom", mVDUniforms->getUniformValue(mVDUniforms->IZOOM));
		mGlslFx->uniform("iChromatic", mVDUniforms->getUniformValue(mVDUniforms->ICHROMATIC));
		// with the chain on, Fx's input is post's output, already flipped: 1.0 = no second flip
		mGlslFx->uniform("iFlipV", mProgramChain ? 1.0f : mVDUniforms->getUniformValue(mVDUniforms->IFLIPPOSTV));
		mGlslFx->uniform("iFlipH", mVDUniforms->getUniformValue(mVDUniforms->IFLIPPOSTH));
		mGlslFx->uniform("iInvert", mVDUniforms->getUniformValue(mVDUniforms->IINVERT));
		mGlslFx->uniform("iToggle", mVDUniforms->getUniformValue(mVDUniforms->ITOGGLE));
		mGlslFx->uniform("iVignette", mVDUniforms->getUniformValue(mVDUniforms->IVIGNETTE));
		mGlslFx->uniform("iRedMultiplier", mVDUniforms->getUniformValue(mVDUniforms->IFRX));
		mGlslFx->uniform("iGreenMultiplier", mVDUniforms->getUniformValue(mVDUniforms->IFGX));
		mGlslFx->uniform("iBlueMultiplier", mVDUniforms->getUniformValue(mVDUniforms->IFBX));
		mGlslFx->uniform("iRenderXYX", mVDUniforms->getUniformValue(mVDUniforms->IRENDERXYX));
		mGlslFx->uniform("iRenderXYY", mVDUniforms->getUniformValue(mVDUniforms->IRENDERXYY));

		gl::drawSolidRect(Rectf(0, 0, mVDParams->getFboWidth(), mVDParams->getFboHeight()));
	}
}
// shared by renderWarpsToFbo() (the real, composited output) and getWarpPreviewTexture() (one
// warp's own small preview in VDUIWarps.cpp) so both resolve "what should this warp show" the
// same way
bool VDSession::isWarpUsingFx() {
	for (auto& warp : mWarpList) if (warp->getAFboIndex() == WARP_INPUT_FX) return true;
	return false;
}

ci::gl::TextureRef VDSession::resolveWarpInputTexture(const WarpRef& aWarp) {
	unsigned int fboIndex = aWarp->getAFboIndex();
	// Post/Fx sample the mixette directly (not mWarpTexture), so a warp showing them isn't circular
	if (fboIndex == WARP_INPUT_POST) return getPostFboTexture();
	if (fboIndex == WARP_INPUT_FX) return getFxFboTexture();
	// WARP_INPUT_MIX (Warp::NO_FBO_INDEX, the default) or an fbo that no longer exists: the program
	// (the weighted mix of every active fboshader, with the post effects when the chain is on)
	if (fboIndex >= getFboShaderListSize()) return getProgramTexture();
	// a specific fbo (VDUIWarps.cpp's per-fbo buttons): just that fbo's own output
	return mVDMix->getFboTexture(fboIndex); // live: once per frame (VDMix::renderFbo)
}

// Warp::draw(texture) maps the whole texture to plain top-to-bottom (0,0)-(1,1) UVs with no
// notion of iFlipV (WarpBilinear::draw(Texture,Area,Rect) just divides area.y1/y2 by height,
// no inversion) - post.glsl/fx.glsl instead flip conditionally on iFlipV==0.0 (IFLIPPOSTV).
// Without this, Warp mode shows the same content upside-down relative to Post/Fx whenever the
// flip is active. Swapping the source Area's y1/y2 - the same trick WarpBilinear::draw(bool)
// already uses internally for its own fbo - flips without needing any change to Warp's shaders.
// Only raw inputs (the mixette, one fbo) get this swap: Post's and Fx's output already carry the flip, and swapping
// them too showed them upside down whenever iFlipPostV was 0 (2026-11-12).
bool VDSession::isWarpInputRaw(const WarpRef& aWarp) {
	unsigned int fboIndex = aWarp->getAFboIndex();
	if (fboIndex == WARP_INPUT_POST || fboIndex == WARP_INPUT_FX) return false;
	if (fboIndex >= getFboShaderListSize()) return !mProgramChain; // Mix: the program when the chain is on
	return true;
}
ci::gl::TextureRef VDSession::getProgramTexture() {
	return mProgramChain ? getPostFboTexture() : mVDMix->getRenderedMixetteTexture(0);
}
// 2026-11-12: a warp's mesh puts the source area's y1 at the top of the screen, but Cinder's fbo textures are stored
// bottom-up (isTopDown() false), so a default warp showed its input upside down (seen after the Warps pane's Reset:
// the warps used before had been flipped by hand). Swap for bottom-up textures, then once more for a raw input when
// post flips (iFlipPostV 0), so every warp input matches Mix/Post.
void VDSession::drawWarpWithInput(const WarpRef& aWarp, const ci::gl::TextureRef& aInputTex) {
	ci::Area srcArea = aInputTex->getBounds();
	bool swap = !aInputTex->isTopDown();
	if (isWarpInputRaw(aWarp) && mVDUniforms->getUniformValue(mVDUniforms->IFLIPPOSTV) == 0.0f) swap = !swap;
	if (swap) std::swap(srcArea.y1, srcArea.y2);
	aWarp->draw(aInputTex, srcArea);
}

void VDSession::renderWarpsToFbo()
{
	{
		gl::ScopedFramebuffer fbScp(mWarpsFbo);
		// clear out the FBO with black
		gl::clear(Color::black());
		// setup the viewport to match the dimensions of the FBO
		gl::ScopedViewport scpVp(ivec2(0), mWarpsFbo->getSize());
		// fbo-sized matrices, not the window's (a resized window truncated the output)
		gl::ScopedMatrices scpMtx;
		gl::setMatricesWindow(mWarpsFbo->getSize());
		// iterate over the warps and draw their content
		for (auto& warp : mWarpList) {
			drawWarpWithInput(warp, resolveWarpInputTexture(warp));
		}
		mWarpTexture = mWarpsFbo->getColorTexture();
	}
}

ci::gl::TextureRef VDSession::getWarpPreviewTexture(unsigned int aWarpIndex) {
	if (aWarpIndex >= mWarpList.size()) return nullptr;
	// one small, lazily-created fbo per warp slot, reused/overwritten every call - cheap enough
	// for a UI thumbnail, and indices staying valid after removeWarp() doesn't matter since
	// nothing here is stateful between calls (always redrawn from the warp's current state)
	if (mWarpPreviewFbos.size() <= aWarpIndex) mWarpPreviewFbos.resize(aWarpIndex + 1);
	if (!mWarpPreviewFbos[aWarpIndex]) {
		mWarpPreviewFbos[aWarpIndex] = gl::Fbo::create(mVDParams->getPreviewFboWidth(), mVDParams->getPreviewFboHeight(), gl::Fbo::Format());
	}
	auto& warp = mWarpList[aWarpIndex];
	ci::gl::TextureRef inputTex = resolveWarpInputTexture(warp);
	{
		gl::ScopedFramebuffer fbScp(mWarpPreviewFbos[aWarpIndex]);
		gl::clear(Color::black());
		gl::ScopedViewport scpVp(ivec2(0), mWarpPreviewFbos[aWarpIndex]->getSize());
		// setMatricesWindow(warp's own, larger mWidth/mHeight) rendering into this smaller
		// viewport scales down correctly (the ortho projection's logical extent and the actual
		// viewport pixel size are independent - the rasterizer stretches NDC to fit whatever
		// viewport is bound), same as how the whole app already scales its fixed-resolution
		// output to an arbitrary on-screen window size elsewhere.
		drawWarpWithInput(warp, inputTex);
	}
	return mWarpPreviewFbos[aWarpIndex]->getColorTexture();
}

void VDSession::drawWarpsToCurrentTarget(const ci::gl::TextureRef& aComposite) {
	// fbo-sized logical extent over whatever viewport is bound: same scaling trick as
	// getWarpPreviewTexture(), here scaling up to the projector(s) resolution
	gl::ScopedMatrices scpMtx;
	gl::setMatricesWindow(mVDParams->getFboWidth(), mVDParams->getFboHeight());
	// each warp shows its own input (Mix / Post / Fx / an fbo); aComposite is no longer used
	for (auto& warp : mWarpList) {
		drawWarpWithInput(warp, resolveWarpInputTexture(warp));
	}
}

void VDSession::removeWarp(unsigned int aWarpIndex) {
	if (aWarpIndex < mWarpList.size()) {
		mWarpList.erase(mWarpList.begin() + aWarpIndex);
	}
}


void VDSession::resetSomeParams() {
	// parameters not exposed in json file

}

void VDSession::reset()
{
	// parameters exposed in json file
	resetSomeParams();
}

void VDSession::blendRenderEnable(bool render) {
	mVDAnimation->blendRenderEnable(render);
}

void VDSession::fileDrop(FileDropEvent event) {
	std::string ext = "";
	//string fileName = "";

	// drop position (event.getX/Y) comes straight from glfwGetCursorPos - logical points, same units as
	// the VDUIParams layout constants below (unlike ImGui's own io.MousePos, this is never run through
	// toPixels()/uiScale) - so this must match VDUIFbos.cpp's xPos formula in logical units, not device pixels
	int index = (int)((event.getX() - (mVDParams->getUIMargin() + mVDParams->getUIXPosCol1())) / (mVDParams->getUILargePreviewW() + mVDParams->getUIMargin()));
	if (index < 0) index = (int)mVDMix->getFboShaderListSize(); // dropped left of the fbo row - treat as "empty area"
	//int y = (int)(event.getY());
	//if (index < 2 || y < mVDSettings->uiYPosRow3 || y > mVDSettings->uiYPosRow3 + mVDSettings->uiPreviewH) index = 0;
	ci::fs::path mPath = event.getFile(event.getNumFiles() - 1);
	std::string absolutePath = mPath.string();
	// a track folder, or its track.json: that track is loaded, as the WebApp does with the same drop (2026-12-16).
	// One from assets/archives/glsl (repos/scripts/archive-tracks.mjs) is moved back into assets/glsl first.
	{
		ci::fs::path dropped = mPath;
		const bool isTrackJson = dropped.filename().string() == "track.json";
		if (isTrackJson) dropped = dropped.parent_path();
		std::error_code ec;
		if (isTrackJson || ci::fs::is_directory(dropped, ec)) {
			const std::string name = dropped.filename().string();
			const ci::fs::path glsl = getAssetPath("") / "glsl";
			const ci::fs::path parent = dropped.parent_path();
			if (parent.filename() == "glsl" && parent.parent_path().filename() == "archives" && !ci::fs::exists(glsl / name, ec)) {
				ci::fs::rename(dropped, glsl / name, ec);
				if (ec) {
					CI_LOG_W("fileDrop: " << dropped.string() << " not moved back from the archives: " << ec.message());
					return;
				}
				CI_LOG_I("fileDrop: " << name << " restored from the archives");
				listFolders();
			}
			loadFolder(name);
			return;
		}
	}
	// use the last of the dropped files
	int dotIndex = absolutePath.find_last_of(".");
	int slashIndex = absolutePath.find_last_of("\\");

	if (dotIndex != std::string::npos && dotIndex > slashIndex) {
		ext = absolutePath.substr(dotIndex + 1);
		// files commonly arrive with an uppercase extension (phones, cameras, exports) - every
		// comparison below is against a lowercase literal, so without this an "IMG.JPG"/"Video.MP4"
		// would silently match nothing at all
		for (auto& c : ext) c = (char)std::tolower((unsigned char)c);
		//fileName = absolutePath.substr(slashIndex + 1, dotIndex - slashIndex - 1);
		if (ext == "json") {
			JsonTree json(loadFile(absolutePath));
			fboFromJson(json);
		}

		else if (ext == "glsl" || ext == "frag" || ext == "fs") {
			loadFragmentShader(absolutePath, index);
		}
		else if (ext == "png" || ext == "jpg" || ext == "mp4" || ext == "mov" || ext == "wav" || ext == "mp3") {
			// don't dispatch by the (stale, purely positional) index above - VDUIFbos.cpp hit-tests
			// this against each fbo's actual current ImGui window rect once per frame, and falls
			// back to loading it standalone into the shared texture pool if it doesn't land on any of them
			mPendingTextureDrop.active = true;
			mPendingTextureDrop.path = absolutePath;
			mPendingTextureDrop.pos = ci::app::toPixels(event.getPos());
		}
		/*
		else if (ext == "mov") {
			loadMovie(absolutePath, index);
		}

		else if (ext == "") {
			// 20211108 never called?
			// try loading image sequence from dir
			//if (!loadImageSequence(absolutePath, index)) {
				// try to load a folder of shaders
				//loadShaderFolder(absolutePath);
			//}
		}*/
	}
	else {
		// folder was dropped
		std::string folderName = absolutePath.substr(slashIndex + 1);
		loadFolder(folderName);
		// try loading image sequence from dir
		// if (!loadImageSequence(absolutePath, index)) {
			// try to load a folder of shaders
			//loadShaderFolder(absolutePath);
		//}
	}
}

/*bool VDSession::loadImageSequence(const string& aFolder, unsigned int aTextureIndex) {
	return mVDMix->loadImageSequence(aFolder, aTextureIndex);
}*/
void VDSession::loadAudioFile(const string& aFile) {
	if (mVDAnimation->loadAudioFile(aFile)) mVDAnimation->cueAudioFile();
}
#pragma region events
bool VDSession::handleMouseMove(MouseEvent& event)
{
	bool handled = true;
	// pass this mouse event to the warp editor first
	if (!Warp::handleMouseMove(mWarpList, event)) {
		// let your application perform its mouseMove handling here
		handled = false;
	}
	event.setHandled(handled);
	return event.isHandled();
}

bool VDSession::handleMouseDown(MouseEvent& event)
{
	bool handled = true;
	// pass this mouse event to the warp editor first
	if (!Warp::handleMouseDown(mWarpList, event)) {
		// let your application perform its mouseMove handling here event.getPos()
		handled = mVDMix->handleMouseDown(event);
	}
	event.setHandled(handled);
	return event.isHandled();
}

bool VDSession::handleMouseDrag(MouseEvent& event)
{

	bool handled = true;
	// pass this mouse event to the warp editor first
	if (!Warp::handleMouseDrag(mWarpList, event)) {
		// let your application perform its mouseMove handling here
		handled = false;
		mVDMix->handleMouseDrag(event);
	}
	event.setHandled(handled);
	return event.isHandled();
}

bool VDSession::handleMouseUp(MouseEvent& event)
{
	bool handled = true;
	// pass this mouse event to the warp editor first
	if (!Warp::handleMouseUp(mWarpList, event)) {
		// let your application perform its mouseMove handling here
		handled = false;
	}

	event.setHandled(handled);
	return event.isHandled();
}


bool VDSession::handleKeyDown(KeyEvent& event)
{
	bool handled = true;
	float newValue;
#if defined( CINDER_COCOA )
	bool isModDown = event.isMetaDown();
#else // windows
	bool isModDown = event.isControlDown();
#endif
	bool isShiftDown = event.isShiftDown();
	bool isAltDown = event.isAltDown();
	CI_LOG_V("session keydown: " + toString(event.getCode()) + " ctrl: " + toString(isModDown) + " shift: " + toString(isShiftDown) + " alt: " + toString(isAltDown));
	// pass this key event to the warp editor first
	if (!Warp::handleKeyDown(mWarpList, event)) {

		switch (event.getCode()) {
		case KeyEvent::KEY_s:
			// Spout UI
			mVDMix->selectSenderPanel();
			break;
		case KeyEvent::KEY_w:
			CI_LOG_V("oscConnect");
			if (isModDown) {
				//oscConnect();
			}
			else {
				// handled in main app
				//handled = false;
				// toggle warp edit mode
				Warp::enableEditMode(!Warp::isEditModeEnabled());
			}
			break;
		case KeyEvent::KEY_UP:
			// imgseq next
			//incrementSequencePosition();
			break;
		case KeyEvent::KEY_DOWN:
			// imgseq next
			//decrementSequencePosition();
			break;
		// v is Vignette now (VDKeyboard, 2026-11-28): this empty case used to swallow it
		case KeyEvent::KEY_h:
			if (isModDown) {
				//fboFlipH(0);// TODO other indexes mVDSettings->mFlipH = !mVDSettings->mFlipH; useless?
			}
			else {
				// ui visibility
				toggleUI();
			}
			break;
		case KeyEvent::KEY_d:
			/*if (isAltDown) {
				setSpeed(0, getSpeed(0) - 0.01f);
			}
			else {
				setSpeed(0, getSpeed(0) + 0.01f);
			}*/
			break;
		default:
			CI_LOG_V("session keydown: " + toString(event.getCode()));
			handled = false;
			break;
		}
	}
	CI_LOG_V((handled ? "session keydown handled " : "session keydown not handled "));
	event.setHandled(handled);
	return event.isHandled();
}

bool VDSession::handleKeyUp(KeyEvent& event) {
	bool handled = true;

	// pass this key event to the warp editor first
	if (!Warp::handleKeyUp(mWarpList, event)) {
		if (!mVDAnimation->handleKeyUp(event)) {
			// Animation did not handle the key, so handle it here
			switch (event.getCode()) {

			default:
				CI_LOG_V("session keyup: " + toString(event.getCode()));
				handled = false;
				break;
			}
		}
	}
	CI_LOG_V((handled ? "session keyup handled " : "session keyup not handled "));
	event.setHandled(handled);
	return event.isHandled();
}
#pragma endregion events
// fbos
#pragma region fbos

#pragma endregion fbos
// shaders

ci::gl::TextureRef VDSession::getFboRenderedTexture(unsigned int aFboIndex) {
	return mVDMix->getFboRenderedTexture(aFboIndex);
}
ci::gl::TextureRef VDSession::getFboTexture(unsigned int aFboIndex) {
	return mVDMix->getFboTexture(aFboIndex);
}

ci::gl::TextureRef VDSession::getFboShaderTexture(unsigned int aFboShaderIndex) {
	return mVDMix->getFboRenderedTexture(aFboShaderIndex); //20201229 or getTexture?
};

std::vector<ci::gl::GlslProg::Uniform> VDSession::getFboShaderUniforms(unsigned int aFboShaderIndex) {
	return mVDMix->getFboShaderUniforms(aFboShaderIndex);
}

float VDSession::getUniformValueByLocation(unsigned int aFboShaderIndex, unsigned int aLocationIndex) {
	return mVDMix->getUniformValueByLocation(aFboShaderIndex, aLocationIndex);
};
void VDSession::setUniformValueByLocation(unsigned int aFboShaderIndex, unsigned int aLocationIndex, float aValue) {
	//mFboShaderList[aFboShaderIndex]->setUniformValueByLocation(aLocationIndex, aValue);
	mVDMix->setUniformValueByLocation(aFboShaderIndex, aLocationIndex, aValue);
};
ci::gl::TextureRef VDSession::getPostFboTexture() {
	return mPostFbo->getColorTexture();
};
ci::gl::TextureRef VDSession::getFxFboTexture() {
	return mFxFbo->getColorTexture();
};
std::string VDSession::getGpuTimesText() {
	// a stage that hasn't run for 2 s (Fx not shown) reads "-" and isn't counted in the total
	auto part = [](const VDGpuTimer& t, double& total) -> std::string {
		if (t.ageSeconds() > 2.0) return "-";
		total += t.ms();
		char b[16]; snprintf(b, sizeof(b), "%.2f", t.ms()); return b;
	};
	double total = 0.0;
	std::string s = "fbos " + part(mVDMix->getGpuTimerFbos(), total) + " (" + toString(mVDMix->getRenderedFboCount()) + ")";
	s += "  mix " + part(mVDMix->getGpuTimerMixette(), total);
	s += "  post " + part(mGpuTimerPost, total);
	s += "  fx " + part(mGpuTimerFx, total);
	s += "  warps " + part(mGpuTimerWarps, total);
	char b[32]; snprintf(b, sizeof(b), "  = %.2f ms GPU", total);
	return s + b;
}
ci::gl::TextureRef VDSession::getWarpFboTexture() {
	return mWarpsFbo->getColorTexture();
};
ci::gl::TextureRef VDSession::getRenderedWarpFboTexture() {
	return mWarpTexture;
};
ci::gl::TextureRef VDSession::getMixetteTexture(unsigned int aFboIndex) {
	return mVDMix->getMixetteTexture(aFboIndex);
};
ci::gl::TextureRef VDSession::getRenderedMixetteTexture(unsigned int aFboIndex) {
	return mVDMix->getRenderedMixetteTexture(aFboIndex);
};
void VDSession::resize() {
	// tell the fbos our window has been resized, so they properly scale up or down
	Warp::handleResize(mWarpList);
	Warp::setSize(mWarpList, ivec2(mVDParams->getFboWidth(), mVDParams->getFboHeight()));
}
unsigned int VDSession::getWarpCount() { return mWarpList.size(); };
std::string	 VDSession::getWarpName(unsigned int aWarpIndex) { return mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->getName(); };// or trycatch
int VDSession::getWarpWidth(unsigned int aWarpIndex) { return mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->getWidth(); };
int VDSession::getWarpHeight(unsigned int aWarpIndex) { return mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->getHeight(); };
void VDSession::setWarpWidth(unsigned int aWarpIndex, int aWidth) {
	mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->setWidth(aWidth);
	mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->resize();
};
void VDSession::setWarpHeight(unsigned int aWarpIndex, int aHeight) {
	Warp::handleResize(mWarpList);
	Warp::setSize(mWarpList, ivec2(mVDParams->getFboWidth(), aHeight));
	mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->setHeight(aHeight);

};
unsigned int VDSession::getWarpAFboIndex(unsigned int aWarpIndex) { return mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->getAFboIndex(); };
unsigned int VDSession::getWarpBFboIndex(unsigned int aWarpIndex) { return mWarpList[math<int>::min(aWarpIndex, mWarpList.size() - 1)]->getBFboIndex(); };
void VDSession::setWarpAFboIndex(unsigned int aWarpIndex, unsigned int aWarpFboIndex) {
	// a real fbo, or one of the Mix / Post / Fx sentinels (VDUIWarps.cpp's buttons)
	const bool sentinel = aWarpFboIndex == WARP_INPUT_MIX || aWarpFboIndex == WARP_INPUT_POST || aWarpFboIndex == WARP_INPUT_FX;
	if (aWarpIndex < mWarpList.size() && (sentinel || aWarpFboIndex < mVDMix->getFboShaderListSize())) {
		mWarpList[aWarpIndex]->setAFboIndex(aWarpFboIndex);
	}
}
void VDSession::setWarpBFboIndex(unsigned int aWarpIndex, unsigned int aWarpFboIndex) {
	if (aWarpIndex < mWarpList.size() && aWarpFboIndex < mVDMix->getFboShaderListSize()) {
		mWarpList[aWarpIndex]->setBFboIndex(aWarpFboIndex);
	}
}

void VDSession::createWarp() {
	auto warp = WarpBilinear::create();
	warp->setName("New");
	warp->setAFboIndex(0);
	warp->setBFboIndex(0);
	warp->setAShaderIndex(0);
	warp->setBShaderIndex(0);
	warp->setAShaderFilename("inputImage.fs");
	warp->setBShaderFilename("inputImage.fs");
	warp->setATextureFilename("audio");
	warp->setBTextureFilename("audio");
	mWarpList.push_back(WarpBilinear::create());
}
std::string VDSession::getFboShaderName(unsigned int aFboIndex) {
	return mVDMix->getFboShaderName(aFboIndex);
}
std::string VDSession::getFboTextureName(unsigned int aFboIndex) {
	return mVDMix->getFboTextureName(aFboIndex);
}
void VDSession::saveWarps() {
	/*int i = 0;
	for (auto &warp : mWarpList) {
		//
		warp->setAShaderFilename(getFboShaderName(warp->getAFboIndex()));
		warp->setATextureFilename(getFboTextureName(warp->getAFboIndex()));
		JsonTree		json;
		string jsonFileName = "warp" + toString(i) + ".json";
		fs::path jsonFile = getAssetPath("") / mVDSettings->mAssetsPath / jsonFileName;
		// write file
		json.pushBack(warp->toJson());
		json.write(jsonFile);
		i++;
	}
	// save warp settings*/
	Warp::writeSettings(mWarpList, writeFile(mSettings));
}
void VDSession::setAnim(unsigned int aCtrl, unsigned int aAnim) {
	mVDAnimation->setAnim(aCtrl, aAnim);
}
unsigned int VDSession::getAnim(unsigned int aCtrl) {
	return mVDAnimation->getAnim(aCtrl);
}

// control values
void VDSession::toggleValue(unsigned int aCtrl) {
	float val = mVDUniforms->getUniformValue(aCtrl);
	if (val > 0.0f) {
		mVDUniforms->setUniformValue(aCtrl, 0.0f);
	}
	else {
		mVDUniforms->setUniformValue(aCtrl, 1.0f);
	}
};

float VDSession::getMinUniformValue(unsigned int aIndex) {
	return mVDUniforms->getMinUniformValue(aIndex);
};
float VDSession::getMaxUniformValue(unsigned int aIndex) {
	return mVDUniforms->getMaxUniformValue(aIndex);
};
float VDSession::getDefaultUniformValue(unsigned int aIndex) {
	return mVDUniforms->getDefaultUniformValue(aIndex);
}
int VDSession::getSampler2DUniformValueByName(const std::string& aName) {
	return mVDUniforms->getSampler2DUniformValueByName(aName);
};
float VDSession::getUniformValueByName(const std::string& aCtrlName) {
	return mVDUniforms->getUniformValueByName(aCtrlName);
};
