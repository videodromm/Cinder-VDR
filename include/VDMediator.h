/*
	VDMediator
	Mediator observable
*/
// TODO 

#pragma once
#include "cinder/Cinder.h"
#if defined( _WIN32 ) && ! defined( WIN32_LEAN_AND_MEAN )
// must be defined before the first Windows header (pulled in by cinder/app/App.h) is seen,
// otherwise asio/websocketpp later in the translation unit hits "WinSock.h has already been included"
#define WIN32_LEAN_AND_MEAN
#endif
#include "cinder/app/App.h"

// Uniforms
#include "VDUniforms.h"
// FboShader
#include "VDFboShader.h"
// Keyboard
#include "VDKeyboard.h"
// Osc
#include "VDOscReceiver.h"
// Midi
// MIDI bindings (also used by VDMidi.h, which includes this header back)
#include "VDMidiActions.h"
#include "VDMidi.h"
// Mix
#include "VDMix.h"
// Websocket client
#include "VDWebsocket.h"
// live code view (Spout overlay of the WebApp editor)
#include "VDCodeView.h"
#include <memory>
#include <vector>

#define OSC_DEFAULT_PORT 2346
#define WS_DEFAULT_HOST "127.0.0.1"
#define WS_DEFAULT_PORT 8088

using namespace ci;
using namespace ci::app;

namespace videodromm {
	
	class VDOscReceiver;
	typedef std::shared_ptr<VDOscReceiver> VDOscReceiverRef;
	
	class VDMidi;
	typedef std::shared_ptr<VDMidi> VDMidiRef;

	class VDWebsocket;
	typedef std::shared_ptr<VDWebsocket> VDWebsocketRef;

	class VDKeyboard;
	typedef std::shared_ptr<VDKeyboard> VDKeyboardRef;


	class VDUniformObserver;
	typedef std::shared_ptr<class VDUniformObserver> VDUniformObserverRef;

	class VDUniformObserver : public std::enable_shared_from_this<VDUniformObserver> {
	public:
		virtual VDUniformObserverRef setUniformValue(int aIndex, float aValue) = 0;
		/*VDUniformObserverRef getInstance() const {return std::shared_from_this();}*/			
	private:
	};
	class VDMediatorObservable;
	typedef std::shared_ptr<class VDMediatorObservable> VDMediatorObservableRef;
	class VDMediatorObservable : public std::enable_shared_from_this<VDMediatorObservable> {
	public:
		static VDMediatorObservableRef		createVDMediatorObservable(VDSettingsRef aVDSettings, VDAnimationRef aVDAnimation, VDUniformsRef aVDUniforms, VDMixRef aVDMix);
		VDMediatorObservableRef				addObserver(VDUniformObserverRef o);
		// osc
		VDMediatorObservableRef				setupOSCReceiver();
		int									getOSCReceiverPort();
		void								setOSCReceiverPort(int aReceiverPort);
		void								setOSCMsg(const std::string& aMsg);
		std::string							getOSCMsg();
		// midi
		VDMediatorObservableRef				setupMidi();
		void								midiOutSendNoteOn(int i, int channel, int pitch, int velocity);
		int									getMidiInPortsCount();
		string								getMidiInPortName(int i);
		bool								isMidiInConnected(int i);
		std::string							getMidiMsg();
		void								openMidiInPort(int i);
		void								closeMidiInPort(int i);
		int									getMidiOutPortsCount();
		string								getMidiOutPortName(int i);
		bool								isMidiOutConnected(int i);
		void								openMidiOutPort(int i);
		void								closeMidiOutPort(int i);
		void								setPreferredMidiInputDevice(const std::string& aDevice);
		std::string							getPreferredMidiInputDevice();
		// midi learn
		void								setMidiLearnMode(bool aEnabled);
		bool								isMidiLearnMode();
		void								armMidiLearn(int aUniformIndex);
		int									getMidiLearnTarget();
		int									getMidiLearnMappingsCount();
		bool								getMidiLearnMappingAt(int aIndex, int& aCc, int& aUniform);
		void								removeMidiLearnMapping(int aCc);
		void								clearMidiLearnMap();
		void								onRemoteMidi(const std::string& aId, int aChannel);
		std::string							getMidiBindingLabel(int aUniform);
		std::vector<VDMidiActions::Binding>	getMidiUniformBindings();
		void								removeMidiBinding(const std::string& aId);
		void								reloadMidiBindings();
		std::string							getMidiLearnStatus();
		// websocket "folder" / "folderquery" events from the WebApp, handled in VDSessionFacade::update()
		void								requestFolder(const std::string& aFolder) { mRequestedFolder = aFolder; }
		std::string							takeRequestedFolder() { std::string f; f.swap(mRequestedFolder); return f; }
		void								requestFolderAnnounce() { mFolderQuery = true; }
		// websocket "transport" from the WebApp: "play", "pause", "seek" (position in seconds, < 0: none)
		void								requestTransport(const std::string& aCommand, double aPosition) { mTransportRequests.push_back({ aCommand, aPosition }); }
		std::vector<std::pair<std::string, double>>	takeTransportRequests() { std::vector<std::pair<std::string, double>> r; r.swap(mTransportRequests); return r; }
		bool								takeFolderQuery() { bool q = mFolderQuery; mFolderQuery = false; return q; }
		// websocket "clock" from TSWebsocketServer (Ableton Live's, 2026-12-11): the latest one, applied in VDSessionFacade::update()
		struct LiveClock { bool playing; double beat; double bpm; };
		void								setLiveClock(bool aPlaying, double aBeat, double aBpm) { mLiveClock = { aPlaying, aBeat, aBpm }; mLiveClockNew = true; }
		bool								takeLiveClock(LiveClock& aOut) { if (!mLiveClockNew) return false; mLiveClockNew = false; aOut = mLiveClock; return true; }
		// websocket "slide" from a slide deck (abletonmeeting): image aIndex of fbo aFbo's sequence, only
		// while aFolder is the loaded folder (handled in VDSessionFacade::update())
		struct SlideRequest { std::string folder; unsigned int fbo; int index; };
		void								requestSlide(const std::string& aFolder, unsigned int aFbo, int aIndex) { mSlideRequests.push_back({ aFolder, aFbo, aIndex }); }
		std::vector<SlideRequest>			takeSlideRequests() { std::vector<SlideRequest> r; r.swap(mSlideRequests); return r; }
		// raw message to TSWebsocketServer (nothing if not connected)
		void								wsSend(const std::string& aMsg);
		// ws
		VDMediatorObservableRef				setupWSClient();
		int									getWSClientPort();
		void								setWSClientPort(int aPort);
		void								setWSMsg(const std::string& aMsg);
		std::string							getWSMsg();
		void								wsConnect();
		void								wsPing();
		void								update();
		bool								isWSConnected();
		// live code view, fed by the websocket "codeview" event
		// aLang: "glsl" or "strudel"
		void								setCodeViewState(const std::string& aText, int aLine, int aCol, const std::vector<int>& aErrorLines, bool aActive, const std::string& aLang = "glsl");
		VDCodeViewRef						getCodeView() { return mVDCodeView; }

		VDMediatorObservableRef				setupKeyboard();
		float								getUniformValue(unsigned int aIndex);
		std::string							getUniformName(unsigned int aIndex);
		VDMediatorObservableRef				setUniformValue(int aIndex, float aValue);
		//VDMediatorObservableRef				setUniformValueByName(std::string aName, float aValue);
		//VDMediatorObservableRef				updateShaderText(int aIndex, float aValue);
		void								setAnim(int aIndex, float aValue);
		bool								handleKeyDown(KeyEvent& event);
		bool								handleKeyUp(KeyEvent& event);

		int									getErrorCode() { return mVDUniforms->getErrorCode(); }
		bool								setFragmentShaderString(const std::string& aFragmentShaderString, const std::string& aName = "", unsigned int aFboShaderIndex = 0);
	private:
		std::string							mRequestedFolder;
		bool								mFolderQuery = false;
		LiveClock							mLiveClock = { false, 0.0, 0.0 };
		bool								mLiveClockNew = false;
		std::vector<std::pair<std::string, double>>	mTransportRequests;
		std::vector<SlideRequest>			mSlideRequests;
		std::vector<VDUniformObserverRef>	mObservers;
		// Settings
		VDSettingsRef						mVDSettings;
		// Animation
		VDAnimationRef						mVDAnimation;
		// Uniforms
		VDUniformsRef						mVDUniforms;
		// OSC
		VDOscReceiverRef					mVDOscReceiver;
		// Midi
		VDMidiRef							mVDMidi;
		// created on first use (MIDI learn/bindings work before MIDI is enabled), mediator set
		VDMidiRef							midi();
		std::string							mPreferredMidiInputDevice = "none";
		// Websockets
		VDWebsocketRef						mVDWebsocket;
		VDCodeViewRef						mVDCodeView;
		// Mix
		VDMixRef							mVDMix;
		//! OSC
		bool								validateJson(const JsonTree& tree);
		int									mOSCReceiverPort;
		const std::string					mOSCJsonFileName = "oscreceiver.json";
		void								loadOSCReceiverFromJsonFile(const fs::path& jsonFile);
		JsonTree							saveOSCReceiverToJson() const;
		//! WS
		std::string							mWSHost;
		int									mWSPort;
		const std::string					mWSJsonFileName = "wsclient.json";
		void								loadWSFromJsonFile(const fs::path& jsonFile);
		JsonTree							saveWSToJson() const;
		bool								mWSInstanced = false;
		//std::string							mShaderLeft;
		//std::string							mShaderRight;
		//void								setFragmentShaderString(unsigned int aFboShaderIndex, const std::string& aFragmentShaderString, const std::string& aName);
		// Keyboard
		VDKeyboardRef						mVDKeyboard;
		//VDMediatorObservable() {}
		VDMediatorObservable(VDSettingsRef aVDSettings, VDAnimationRef aVDAnimation, VDUniformsRef aVDUniforms, VDMixRef aVDMix);
		

	};

}
		/*void update(void (*callback) (VDUniformObserverRef, map<string, any::type>)) {
			for (VDUniformObserverRef observer : mObservers) {
				callback(observer, params);
			}
		};*/
/*VDMediatorObservableRef mVDMediator = VDMediatorObservable::create()->addObserver(VDSocketIOObserverBuilder->connect(ip, port))->addObserver(new UIDisplay());

mVDMediator->setUniformValue(a, b);
mVDMediator->update([](observer, { "a": 1, "b" : 2 }) -> {
	observer->setUniformValue(a, b);
});

VDProxy::connect(ip, port)

*/
