#include "VDSessionFacade.h"
#include "cinder/Json.h"
#include "VDVersion.h"
#include <cmath>

using namespace videodromm;

VDSessionFacadeRef VDSessionFacade::createVDSession(VDSettingsRef aVDSettings, VDAnimationRef aVDAnimation, VDUniformsRef aVDUniforms, VDMixRef aVDMix)
{
	VDMediatorObservableRef mediator =
		VDMediatorObservable::createVDMediatorObservable(aVDSettings, aVDAnimation, aVDUniforms, aVDMix);
	// OK ->addObserver(VDSocketIOObserver::connect(aVDSettings->mSocketIOHost, aVDSettings->mSocketIOPort))
	// OK ->addObserver(VDOscObserver::connect(aVDSettings->mOSCDestinationHost, aVDSettings->mOSCDestinationPort));
	// OK ->addObserver(VDUIObserver::connect(aVDSettings, aVDAnimation));// ->addObserver(new UIDisplay());	
		// check to see if session.json file exists and restore if it does	
	mediator->setupKeyboard();
#ifdef _DEBUG
	VDLog::create();
#endif 

	return VDSessionFacadeRef(new VDSessionFacade(VDSessionRef(new VDSession(aVDSettings, aVDAnimation, aVDUniforms, aVDMix)), mediator));
}
VDSessionFacadeRef VDSessionFacade::setUniformValue(unsigned int aCtrl, float aValue) {
	mVDMediator->setUniformValue(aCtrl, aValue);
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::getWindowsResolution() {
	mVDSession->getWindowsResolution();
	return shared_from_this();
}

VDSessionFacadeRef VDSessionFacade::addUIObserver(VDSettingsRef aVDSettings, VDUniformsRef aVDUniforms) {
	mVDMediator->addObserver(VDUIObserver::connect(aVDSettings, aVDUniforms));
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::setupOSCReceiver() {
	if (!mOscReceiverConnected) {
		mOscReceiverConnected = true;
		mVDMediator->setupOSCReceiver();
	}
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::setupMidi() {
	if (!mIsMidiSetup) {
		mIsMidiSetup = true;
		mVDMediator->setupMidi();
	}
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::setupSession() {
	sessionPath = getAssetPath("") / sessionFileName;
	if (fs::exists(sessionPath))
	{
		restore();
	}
	else
	{
		// Create json file if it doesn't already exist.
		std::ofstream oStream(sessionPath.string());
		oStream.close();
		save();
	}
	// this PC's default audio devices win over session.json's last selection (shared between PCs)
	mVDSession->loadAudioDefaults();
	// mic/line in from the default (or this PC's default) input, open from startup, unless this PC's
	// audio.json entry says "lineInAtStartup": false (then only the Mic In button opens it)
	if (mVDSession->isLineInAtStartup()) mVDSession->startLineIn();
	else CI_LOG_I("line in not opened at startup (audio.json lineInAtStartup false for this PC)");
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::setupWSClient() {
	if (!mVDMediator->isWSConnected()) {
		// mWSClientConnected = true;
		mVDMediator->setupWSClient();
	}
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::setupHttpClient() {
	mVDSession->setupHttpClient();
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::loadShaderFromHttp(const std::string& url, unsigned int aFboIndex) {
	mVDSession->loadShaderFromHttp(url, aFboIndex);
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::listFolders() {
	mVDSession->listFolders();
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::listShaders(const std::string& aFolder, const std::string& aExtension) {
	mVDSession->listShaders(aFolder, aExtension);
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::loadShaderFromFolder(const std::string& aFolder, const std::string& aExtension, const std::string& aName) {
	mVDSession->loadShaderFromFolder(aFolder, aExtension, aName);
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::setupKeyboard() {
	mVDMediator->setupKeyboard();
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::addOSCObserver(const std::string& host, unsigned int port) {
	if (!mOscSenderConnected) {
		mOscSenderConnected = true;
		mVDMediator->addObserver(VDOscObserver::connect(host, port));
	}
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::addSocketIOObserver(const std::string& host, unsigned int port) {
	//mVDMediator->addObserver(VDSocketIOObserver::connect(host, port));
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::setAnim(unsigned int aCtrl, unsigned int aAnim) {
	mVDSession->setAnim(aCtrl, aAnim);
	return shared_from_this();
}
unsigned int VDSessionFacade::getAnim(unsigned int aCtrl) { 
	return mVDSession->getAnim(aCtrl);
}
VDSessionFacadeRef VDSessionFacade::toggleValue(unsigned int aCtrl) {
	mVDSession->toggleValue(aCtrl);
	return shared_from_this();
}
VDSessionFacadeRef VDSessionFacade::toggleUseLineIn() { 
	mVDSession->toggleUseLineIn(); 
	return shared_from_this();
};
VDSessionFacadeRef VDSessionFacade::tapTempo() {
	mVDSession->tapTempo();
	return shared_from_this();
};
VDSessionFacadeRef VDSessionFacade::toggleUseTimeWithTempo() {
	mVDSession->toggleUseTimeWithTempo();
	return shared_from_this();
};
VDSessionFacadeRef VDSessionFacade::useTimeWithTempo() {
	mVDSession->useTimeWithTempo();
	return shared_from_this();
};

VDSessionFacadeRef VDSessionFacade::update() {
	mVDSession->update();
	mVDMediator->update();
	// everything below comes from the network or builds messages from file names: an exception here
	// (filesystem error, a name that isn't UTF-8...) is logged, never thrown out of update()
	try {
		// folder sync with the WebApp (WebApp/src/lib/folderSync.ts): load what it picked, unless
		// it's already loaded; tell it about every load, and answer its folderquery
		const std::string requested = mVDMediator->takeRequestedFolder();
		if (!requested.empty() && requested != mVDSession->getLoadedFolder()) {
			// only an existing folder (assets/glsl/<name> or assets/<name>): a missing one was still
			// recorded as loaded and announced, which confused the sync
			const fs::path assets = getAssetPath("");
			if (fs::is_directory(assets / "glsl" / requested) || fs::is_directory(assets / requested)) {
				mFolderSyncIn = "WebApp asked for " + requested + ": loaded";
				mVDSession->loadFolder(requested);
			}
			else {
				mFolderSyncIn = "WebApp asked for " + requested + ": folder not found";
				CI_LOG_W("folder requested by the WebApp not found: " << requested);
			}
			CI_LOG_I("folder sync: " << mFolderSyncIn);
		}
		// transport from the WebApp: Cinder plays the folder's song (wav, else video), the WebApp follows
		for (auto& request : mVDMediator->takeTransportRequests()) mVDSession->transport(request.first, request.second);
		// Ableton Live's clock (websocket "clock"): VDAnimation follows it while Live plays and no song of Cinder's plays
		{
			VDMediatorObservable::LiveClock clock;
			if (mVDMediator->takeLiveClock(clock)) mVDSession->setLiveClock(clock.playing, clock.beat, clock.bpm);
		}
		// slides from the deck: only for the folder they belong to (a late one never scrubs a set's fbo)
		for (auto& slide : mVDMediator->takeSlideRequests()) {
			if (slide.folder == mVDSession->getLoadedFolder()) mVDSession->showSequenceFrame(slide.fbo, slide.index);
		}
		// state to the WebApp: twice a second while playing, every 3 s otherwise (also tells it Cinder runs)
		{
			const bool playing = mVDSession->isTransportPlaying();
			const double now = app::getElapsedSeconds();
			if (playing != mTransportWasPlaying || now - mTransportSentAt > (playing ? 0.5 : 3.0)) {
				mTransportWasPlaying = playing;
				mTransportSentAt = now;
				ci::Json msg = {
					{ "event", "transport" }, { "message", "state" }, { "from", "cinder" },
					{ "playing", playing }, { "position", mVDSession->getTransportPosition() },
					{ "song", mVDSession->getTransportSongName() }, { "folder", mVDSession->getLoadedFolder() },
					// the app's average fps (iFps, set every frame by the app), shown in the WebApp's top bar (2026-11-14)
					{ "fps", (int)std::lround(getUniformValue(VDUniforms::IFPS)) },
				};
				mVDMediator->wsSend(msg.dump(-1, ' ', false, ci::Json::error_handler_t::replace));
			}
		}
		// iBeat / iBar to the WebApp when they change (its top bar shows "bar · beat"): params 61
		// and 62, as the WebApp's useIncomingMessageFlush reads them; "event":"beat" keeps them out
		// of the server's log (TSWebsocketServer ws.ts QUIET)
		{
			const int beat = (int)getUniformValue(VDUniforms::IBEAT);
			const int bar = (int)getUniformValue(VDUniforms::IBAR);
			if (beat != mSentBeat || bar != mSentBar) {
				mSentBeat = beat;
				mSentBar = bar;
				ci::Json msg = {
					{ "event", "beat" }, { "from", "cinder" },
					{ "params", ci::Json::array({ { { "name", (int)VDUniforms::IBEAT }, { "value", beat } }, { { "name", (int)VDUniforms::IBAR }, { "value", bar } } }) },
				};
				mVDMediator->wsSend(msg.dump(-1, ' ', false, ci::Json::error_handler_t::replace));
			}
		}
		// connected to the server: ask the WebApp for its folder, which wins over the one loaded at
		// startup (WebApp/src/lib/folderSync.ts answerFolderQuery). Our own loads aren't announced for
		// 2 s meanwhile, or the startup folder would switch the WebApp first.
		const bool wsConnected = mVDMediator->isWSConnected();
		if (wsConnected && !mWasWSConnected) {
			// who we are first: machine, app, VDR/VDRUI versions (logged by the server, VDVersion.h)
			mVDMediator->wsSend(version::hello().dump(-1, ' ', false, ci::Json::error_handler_t::replace));
			ci::Json query = { { "event", "folderquery" }, { "message", "" }, { "from", "cinder" } };
			mVDMediator->wsSend(query.dump(-1, ' ', false, ci::Json::error_handler_t::replace));
			mFolderQuerySentAt = app::getElapsedSeconds();
		}
		mWasWSConnected = wsConnected;
		const bool awaitingWebAppFolder = app::getElapsedSeconds() - mFolderQuerySentAt < 2.0;
		if (mVDMediator->takeFolderQuery() || (!awaitingWebAppFolder && mVDSession->getFolderLoadCount() != mAnnouncedFolderLoads)) {
			mAnnouncedFolderLoads = mVDSession->getFolderLoadCount();
			const std::string folder = mVDSession->getLoadedFolder();
			if (!folder.empty()) {
				ci::Json msg = { { "event", "folder" }, { "message", folder }, { "from", "cinder" } };
				mVDMediator->wsSend(msg.dump(-1, ' ', false, ci::Json::error_handler_t::replace));
				mFolderSyncOut = std::string(mVDMediator->isWSConnected() ? "told the WebApp: " : "not connected, not sent: ") + folder;
				CI_LOG_I("folder sync: " << mFolderSyncOut);
			}
		}
	}
	catch (const std::exception& e) {
		CI_LOG_W("folder/transport sync: " << e.what());
	}
	getAudioTexture(); // 20240518 force audio fft for fx.glsl even if no fboshader uses it (no performance drop)
	return shared_from_this();
}
// begin terminal operations
bool VDSessionFacade::getUseTimeWithTempo() {
	return mVDSession->getUseTimeWithTempo();
};
// midi
bool VDSessionFacade::isMidiSetup() {
	return mIsMidiSetup;
};
// osc
bool VDSessionFacade::isOscSenderConnected() {
	return mOscSenderConnected;
};
bool VDSessionFacade::isOscReceiverConnected() {
	return mOscReceiverConnected;
};
int VDSessionFacade::getOSCReceiverPort() {
	return mVDMediator->getOSCReceiverPort();
};
void VDSessionFacade::setOSCReceiverPort(int aReceiverPort) {
	mVDMediator->setOSCReceiverPort(aReceiverPort);
};
void VDSessionFacade::setOSCMsg(const std::string& aMsg) {
	if (mOscReceiverConnected) {
		mVDMediator->setOSCMsg(aMsg);
	}
};
std::string VDSessionFacade::getOSCMsg() {
	return (mOscReceiverConnected) ? mVDMediator->getOSCMsg() : "";
};

// Websockets begin
bool					VDSessionFacade::isWSClientConnected() {
	return mVDMediator->isWSConnected();
};
int						VDSessionFacade::getWSClientPort() {
	return mVDMediator->getWSClientPort();
};
void VDSessionFacade::wsPing() {
	mVDMediator->wsPing();
}
void VDSessionFacade::setWSClientPort(int aPort) {
	mVDMediator->setWSClientPort(aPort);
};
VDSessionFacadeRef VDSessionFacade::wsConnect() {
	mVDMediator->wsConnect();
	return shared_from_this();
}
void					VDSessionFacade::setWSMsg(const std::string& aMsg) {
	if (mVDMediator->isWSConnected()) {
		mVDMediator->setWSMsg(aMsg);
	}
};

std::string VDSessionFacade::getWSMsg() {
	return (mVDMediator->isWSConnected()) ? mVDMediator->getWSMsg() : "";
};
VDCodeViewRef VDSessionFacade::getCodeView() {
	return mVDMediator->getCodeView();
}
ci::gl::Texture2dRef VDSessionFacade::buildCodeViewTexture(const ci::ivec2& aSize) {
	return mVDMediator->getCodeView()->render(aSize);
}
// Websockets end

ci::gl::TextureRef VDSessionFacade::buildFboTexture(unsigned int aIndex) {
	return mVDSession->getFboTexture(aIndex);;
}
ci::gl::TextureRef VDSessionFacade::buildRenderedMixetteTexture(unsigned int aIndex) {
	return mVDSession->getRenderedMixetteTexture(aIndex);
}
ci::gl::TextureRef VDSessionFacade::getFboShaderTexture(unsigned int aIndex) {
	return mVDSession->getFboShaderTexture(aIndex);
}
std::string VDSessionFacade::getFboShaderName(unsigned int aIndex) {
	return mVDSession->getFboShaderName(aIndex);
}
unsigned int VDSessionFacade::getFboShaderListSize() {
	return mVDSession->getFboShaderListSize();
}
std::vector<ci::gl::GlslProg::Uniform> VDSessionFacade::getFboShaderUniforms(unsigned int aFboShaderIndex) {
	return mVDSession->getFboShaderUniforms(aFboShaderIndex);
}

float VDSessionFacade::getUniformValueByLocation(unsigned int aFboShaderIndex, unsigned int aLocationIndex) {
	return mVDSession->getUniformValueByLocation(aFboShaderIndex, aLocationIndex);
};
void VDSessionFacade::setUniformValueByLocation(unsigned int aFboShaderIndex, unsigned int aLocationIndex, float aValue) {
	mVDSession->setUniformValueByLocation(aFboShaderIndex, aLocationIndex, aValue);
};

ci::gl::TextureRef VDSessionFacade::buildFboRenderedTexture(unsigned int aFboIndex) {
	return mVDSession->getFboRenderedTexture(aFboIndex);
}
ci::gl::TextureRef VDSessionFacade::buildPostFboTexture() {
	return mVDSession->getPostFboTexture();
}
ci::gl::TextureRef VDSessionFacade::buildFxFboTexture() {
	return mVDSession->getFxFboTexture();
}
void VDSessionFacade::requestFxPreview() {
	mVDSession->requestFxPreview();
}
std::string VDSessionFacade::getGpuTimesText() {
	return mVDSession->getGpuTimesText();
}
ci::gl::TextureRef VDSessionFacade::buildWarpFboTexture() {
	return mVDSession->getWarpFboTexture();
}
ci::gl::TextureRef VDSessionFacade::buildRenderedWarpFboTexture() {
	return mVDSession->getRenderedWarpFboTexture();
}
unsigned int VDSessionFacade::getWarpAFboIndex(unsigned int aWarpIndex) {
	return mVDSession->getWarpAFboIndex(aWarpIndex);
}
unsigned int VDSessionFacade::getWarpBFboIndex(unsigned int aWarpIndex) {
	return mVDSession->getWarpBFboIndex(aWarpIndex);
}
float VDSessionFacade::getMinUniformValue(unsigned int aIndex) {
	return mVDSession->getMinUniformValue(aIndex);
}
float VDSessionFacade::getMaxUniformValue(unsigned int aIndex) {
	return mVDSession->getMinUniformValue(aIndex);
}
float VDSessionFacade::getDefaultUniformValue(unsigned int aIndex) {
	return mVDSession->getDefaultUniformValue(aIndex);
}
/* 20201229*/
int VDSessionFacade::getFboTextureWidth(unsigned int aFboIndex) {
	return mVDSession->getFboTextureWidth(aFboIndex);
};
int VDSessionFacade::getFboTextureHeight(unsigned int aFboIndex) {
	return mVDSession->getFboTextureHeight(aFboIndex);
}
std::string VDSessionFacade::getFboInputTextureName(unsigned int aFboIndex) {
	return mVDSession->getFboInputTextureName(aFboIndex);
}
ci::gl::Texture2dRef VDSessionFacade::getFboInputTexture(unsigned int aTexIndex) {
	return mVDSession->getFboInputTexture(aTexIndex);
}
void VDSessionFacade::setFboTextureAudioMode(unsigned int aFboIndex) {
	return mVDSession->setFboTextureAudioMode(aFboIndex);
}
void VDSessionFacade::saveThumbnail(unsigned int aFboIndex) {
	mVDSession->saveThumbnail(aFboIndex);
}
void VDSessionFacade::setSelectedFbo(unsigned int aFboIndex) {
	mVDSession->setSelectedFbo(aFboIndex);
}
unsigned int VDSessionFacade::getSelectedFbo() {
	return mVDSession->getSelectedFbo();
};
void VDSessionFacade::setCursorFollow(bool aOn) { mVDSession->setCursorFollow(aOn); }
bool VDSessionFacade::isCursorFollowing() { return mVDSession->isCursorFollowing(); }
bool VDSessionFacade::isCursorFollowWindowFound() { return mVDSession->isCursorFollowWindowFound(); }
std::string VDSessionFacade::getCursorFollowWindow() { return mVDSession->getCursorFollowWindow(); }
void VDSessionFacade::setWebAppUrl(const std::string& aUrl) {
	mVDSession->setWebAppUrl(aUrl);
}
std::string VDSessionFacade::getWebAppUrl() {
	return mVDSession->getWebAppUrl();
}
void VDSessionFacade::setProgramChain(bool aOn) {
	mVDSession->setProgramChain(aOn);
	save();
}
bool VDSessionFacade::getProgramChain() {
	return mVDSession->getProgramChain();
}
/*unsigned int VDSessionFacade::getFboInputTextureIndex(unsigned int aFboIndex) {
	return mVDSession->getFboInputTextureIndex(aFboIndex);
}*/
std::string VDSessionFacade::getFboName(unsigned int aFboIndex) {
	return mVDSession->getFboShaderName(aFboIndex);
}
std::vector<ci::gl::GlslProg::Uniform> VDSessionFacade::getUniforms(unsigned int aFboIndex) {
	return mVDSession->getUniforms(aFboIndex);
}
ci::gl::Texture2dRef VDSessionFacade::buildFboInputTexture(unsigned int aFboIndex) {
	return mVDSession->getFboInputTexture(aFboIndex);
}
ci::gl::Texture2dRef VDSessionFacade::getFboInputTextureListItem(unsigned int aFboIndex, unsigned int aTexIndex) {
	return mVDSession->getFboInputTextureListItem(aFboIndex, aTexIndex);
}
void VDSessionFacade::setFboInputTexture(unsigned int aFboIndex, ci::gl::Texture2dRef aTextureRef, const std::string& aName) {
	mVDSession->setFboInputTexture(aFboIndex, aTextureRef, aName);
}
/*ci::gl::Texture2dRef VDSessionFacade::getInputTexture(unsigned int aTexIndex) {
	return mVDSession->getInputTexture(aTexIndex);
}*/

void VDSessionFacade::createWarp() {
	mVDSession->createWarp();
}
unsigned int VDSessionFacade::getWarpCount() {
	return mVDSession->getWarpCount();
};
std::string VDSessionFacade::getWarpName(unsigned int aWarpIndex) {
	return mVDSession->getWarpName(aWarpIndex);
}// or trycatch
int VDSessionFacade::getWarpWidth(unsigned int aWarpIndex) {
	return mVDSession->getWarpWidth(aWarpIndex);
}
int VDSessionFacade::getWarpHeight(unsigned int aWarpIndex) {
	return mVDSession->getWarpHeight(aWarpIndex);
}


int VDSessionFacade::getFFTWindowSize() {
	return mVDSession->getFFTWindowSize();
}
float* VDSessionFacade::getFreqs() {
	return mVDSession->getFreqs();
}


bool VDSessionFacade::showUI() {
	return mVDSession->showUI();
};
VDSessionFacadeRef VDSessionFacade::toggleUI() {
	mVDSession->toggleUI();
	return shared_from_this();
};
std::string VDSessionFacade::getModeName(unsigned int aMode) {
	return mVDSession->getModeName(aMode);
}
unsigned int VDSessionFacade::getModesCount() {
	return mVDSession->getModesCount();
};
int VDSessionFacade::getUniformIndexForName(const std::string& aName) {
	return mVDSession->getUniformIndexForName(aName);
};
float VDSessionFacade::getUniformValue(unsigned int aCtrl) {
	return mVDMediator->getUniformValue(aCtrl);
};

std::string VDSessionFacade::getUniformName(unsigned int aIndex) {
	return mVDMediator->getUniformName(aIndex);
}
/*void VDSessionFacade::setIntUniformValueByIndex(unsigned int aCtrl, int aValue) {
	mVDMediator->setUniformValue(aCtrl, aValue);
}
void VDSessionFacade::setBoolUniformValueByIndex(unsigned int aCtrl, float aValue) {
	mVDMediator->setUniformValue(aCtrl, aValue);
}*/
// end terminal operations 
// begin events
bool VDSessionFacade::handleMouseMove(MouseEvent event)
{
	return mVDSession->handleMouseMove(event);
}
bool VDSessionFacade::handleMouseDown(MouseEvent event)
{
	return mVDSession->handleMouseDown(event);
}
bool VDSessionFacade::handleMouseDrag(MouseEvent event)
{
	return mVDSession->handleMouseDrag(event);
}
bool VDSessionFacade::handleMouseUp(MouseEvent event)
{
	return mVDSession->handleMouseUp(event);
}
void VDSessionFacade::fileDrop(FileDropEvent event)
{
	mVDSession->fileDrop(event);
}
VDSessionFacadeRef VDSessionFacade::loadFromJsonFile(const fs::path& jsonFile) {
	mVDSession->loadFromJsonFile(jsonFile);
	return shared_from_this();
}
bool VDSessionFacade::handleKeyDown(KeyEvent& event) {
	bool handled = true;
	if (!mVDSession->handleKeyDown(event)) {
		if (!mVDMediator->handleKeyDown(event)) {
			handled = false;
		}
	}
	event.setHandled(handled);
	return event.isHandled();
}
bool VDSessionFacade::handleKeyUp(KeyEvent& event) {
	bool handled = true;
	if (!mVDSession->handleKeyUp(event)) {
		if (!mVDMediator->handleKeyUp(event)) {
			handled = false;
		}
	}
	event.setHandled(handled);
	return event.isHandled();
}

// end events
VDSessionRef VDSessionFacade::getInstance() const {
	return mVDSession;
}
void VDSessionFacade::save()
{
	saveWarps();
	// save in sessionPath - settings must be an object (not an array, as an earlier draft of this
	// had it), since restore() reads it back with hasChild()/getValueForKey() on named keys.
	JsonTree doc;
	JsonTree settings = JsonTree::makeObject("settings");
	settings.addChild(ci::JsonTree("apiUrl", mVDSession->getApiUrl()));
	settings.addChild(ci::JsonTree("webAppUrl", mVDSession->getWebAppUrl()));
	settings.addChild(ci::JsonTree("programChain", mVDSession->getProgramChain()));
	settings.addChild(ci::JsonTree("preferredAudioInput", mVDSession->getPreferredAudioInputDevice()));
	settings.addChild(ci::JsonTree("preferredAudioOutput", mVDSession->getPreferredAudioOutputDevice()));
	settings.addChild(ci::JsonTree("preferredMidiInput", mVDMediator->getPreferredMidiInputDevice()));
	doc.pushBack(settings);
	doc.write(writeFile(sessionPath), JsonTree::WriteOptions());
}
void VDSessionFacade::selectAudioInputDevice(const std::string& aName)
{
	mVDSession->setPreferredAudioInputDevice(aName);
	save();
}
void VDSessionFacade::selectAudioOutputDevice(const std::string& aName)
{
	mVDSession->setPreferredAudioOutputDevice(aName);
	save();
}

void VDSessionFacade::restore()
{
	// save load settings
	if (!fs::exists(sessionPath)) {
		// check to see if json file exists
		return;
	}

	try {
		JsonTree doc(loadFile(sessionPath));
		if (doc.hasChild("settings")) {
			JsonTree settings(doc.getChild("settings"));
			if (settings.hasChild("apiUrl")) mVDSession->setApiUrl(settings.getValueForKey<std::string>("apiUrl"));
			if (settings.hasChild("webAppUrl")) mVDSession->setWebAppUrl(settings.getValueForKey<std::string>("webAppUrl"));
			if (settings.hasChild("programChain")) mVDSession->setProgramChain(settings.getValueForKey<bool>("programChain"));
			if (settings.hasChild("preferredAudioInput")) mVDSession->setPreferredAudioInputDevice(settings.getValueForKey<string>("preferredAudioInput"));
			if (settings.hasChild("preferredAudioOutput")) mVDSession->setPreferredAudioOutputDevice(settings.getValueForKey<string>("preferredAudioOutput"));
			if (settings.hasChild("preferredMidiInput")) mVDMediator->setPreferredMidiInputDevice(settings.getValueForKey<string>("preferredMidiInput"));

		}
	}
	catch (const JsonTree::ExcJsonParserError& exc) {
		CI_LOG_W(exc.what());
	}
}