#include "VDWebsocket.h"
#include "VDAccessToken.h"
#include <cmath>

using namespace videodromm;

VDWebsocket::VDWebsocket() {

	/*shaderReceived = false;
	receivedFragString = "";*/
	shaderUniforms = false;
	receivedUniformsString = "";
	streamReceived = false;
	mWebSocketsMsg = "";
	// WebSockets
	clientConnected = false;
	mConnecting = false;
	mWSHost = "127.0.0.1";
	mWSPort = 8088;
	
	// Auto-reconnect functionality
	mAutoReconnect = true;
	mLastReconnectAttempt = 0.0;
	// 5 s: TSWebsocketServer started (or restarted) after Cinder must be reached quickly, or the
	// folder/transport sync with the WebApp stays off (it used to wait a whole minute)
	mReconnectInterval = 5.0;

	//wsConnect();
	mPingTime = getElapsedSeconds();

}
void VDWebsocket::setupWSClient(VDMediatorObservableRef aVDMediator, const std::string& aWSHost, int aWSPort) {
	mVDMediator = aVDMediator;
	mWSHost = aWSHost;
	mWSPort = aWSPort;
	//wsConnect();
}

void VDWebsocket::updateParams(int iarg0, float farg1) {

	if (iarg0 > 0 && iarg0 < 9) {
		// sliders 
		//mVDAnimation->setFloatUniformValueByIndex(iarg0, farg1);
	}
	if (iarg0 > 10 && iarg0 < 19) {
		// rotary 
		//mVDAnimation->setFloatUniformValueByIndex(iarg0, farg1);
		//		wsWrite("{\"params\" :[{\"name\":" + toString(iarg0) + ",\"value\":" + toString(mVDAnimation->getFloatUniformValueByIndex(iarg0)) + "}]}");

	}

	if (iarg0 > 40 && iarg0 < 49) {
		// low row 
		//mVDAnimation->setFloatUniformValueByIndex(iarg0, farg1);
	}
}

void VDWebsocket::wsPing() {
#if defined( CINDER_MSW )
	if (clientConnected) {

		mClient.ping();

	}
#endif
}
std::string * VDWebsocket::getBase64Image() {
	streamReceived = false;
	return &mBase64String;
}
//dreads(1, 0, 0.8).out(o0)
void VDWebsocket::parseMessage(std::string msg) {

	if (!msg.empty()) {
		// the live code view streams the whole editor text while typing: keep it out of the status line
		// at most 200 characters: it's drawn every frame, and a frag/canvas message can be megabytes
		if (msg.compare(0, 19, "{\"event\":\"codeview\"") != 0 && msg.compare(0, 8, "{\"midi\":") != 0) mWebSocketsMsg = msg.size() > 200 ? msg.substr(0, 200) + "..." : msg;
		std::string first = msg.substr(0, 1);
		if (first == "{") {
			// json
			JsonTree json;
			try {
				json = JsonTree(msg);
				// web controller
				if (json.hasChild("params")) {
					JsonTree jsonParams = json.getChild("params");
					for (JsonTree::ConstIter jsonElement = jsonParams.begin(); jsonElement != jsonParams.end(); ++jsonElement) {
						int name = jsonElement->getChild("name").getValue<int>();
						float value = jsonElement->getChild("value").getValue<float>();
						// basic name value 
						/* debug only 
						if (value == 0.0) {
							mVDMediator->setUniformValue(name, value);
						}
						else {*/

						mVDMediator->setUniformValue(name, value);
						//}
					}
				}
				// a MIDI message TSWebsocketServer received and handled ({"midi":{id, channel, ...}}):
				// only used here for MIDI learn
				if (json.hasChild("midi")) {
					JsonTree midiEvent = json.getChild("midi");
					if (midiEvent.hasChild("id")) {
						mVDMediator->onRemoteMidi(midiEvent.getValueForKey<std::string>("id"),
							midiEvent.hasChild("channel") ? midiEvent.getValueForKey<int>("channel") : 0);
					}
				}
				if (json.hasChild("anim")) {
					JsonTree jsonParams = json.getChild("anim");
					for (JsonTree::ConstIter jsonElement = jsonParams.begin(); jsonElement != jsonParams.end(); ++jsonElement) {
						int name = jsonElement->getChild("name").getValue<int>();
						float value = jsonElement->getChild("value").getValue<float>();
						// basic name value 
						mVDMediator->setAnim(name, value);
						
					}
				}
				// kinect 2
				if (json.hasChild("k2")) {
					JsonTree jsonParams = json.getChild("k2");
					for (JsonTree::ConstIter jsonElement = jsonParams.begin(); jsonElement != jsonParams.end(); ++jsonElement) {
						int name = jsonElement->getChild("name").getValue<int>();
						std::string value = jsonElement->getChild("value").getValue();
						std::vector<std::string> vs = split(value, ",");
						if (vs.size() < 4) continue;
						vec4 v = vec4(strtof((vs[0]).c_str(), 0), strtof((vs[1]).c_str(), 0), strtof((vs[2]).c_str(), 0), strtof((vs[3]).c_str(), 0));
						// basic name value 
						//mVDAnimation->setVec4UniformValueByIndex(name, v);
					}
				}

				if (json.hasChild("event")) {
					JsonTree jsonEvent = json.getChild("event");
					std::string val = jsonEvent.getValue();
					// check if message exists
					if (json.hasChild("message")) {
						if (val == "canvas") {
							// we received a jpeg base64
							mBase64String = json.getChild("message").getValue<std::string>();
							streamReceived = true;
						}
						else if (val == "params") {
							//{"event":"params","message":"{\"params\" :[{\"name\" : 12,\"value\" :0.132}]}"}
							JsonTree jsonParams = json.getChild("message");
							for (JsonTree::ConstIter jsonElement = jsonParams.begin(); jsonElement != jsonParams.end(); ++jsonElement) {
								int name = jsonElement->hasChild("name") ? jsonElement->getChild("name").getValue<int>() : 0;
								float value = jsonElement->hasChild("value") ? jsonElement->getChild("value").getValue<float>() : 1.0;
								// basic name value 
								mVDMediator->setUniformValue(name, value);
							}
						}
						else if (val == "hydra") {
							receivedUniformsString = json.getChild("message").getValue<std::string>();
							shaderUniforms = true;
							// force to display
							//mVDAnimation->setIntUniformValueByIndex(mVDUniforms->IFBOA, 0);
							//mVDAnimation->setIntUniformValueByIndex(mVDUniforms->IFBOB, 1);
						}
						/*else if (val == "editortext") {
							// we received a fragment shader string from hydra
							receivedFragString = json.getChild("message").getValue<string>();
							shaderReceived = true;
							// force to display
							mVDAnimation->setIntUniformValueByIndex(mVDUniforms->IFBOA, 0);
							mVDAnimation->setIntUniformValueByIndex(mVDUniforms->IFBOB, 1);
						}*/
						else if (val == "frag") {
							// we received a fragment shader string
							unsigned int fbo = json.hasChild("fbo") ? json.getChild("fbo").getValue<unsigned int>() : 0;
							std::string name = json.hasChild("name") ? json.getChild("name").getValue<std::string>() : "hydra";
							mVDMediator->setFragmentShaderString(json.getChild("message").getValue<std::string>(), name, fbo);
							// force to display
							//mVDAnimation->setIntUniformValueByIndex(mVDUniforms->IFBOA, 0);
							//mVDAnimation->setIntUniformValueByIndex(mVDUniforms->IFBOB, 1);
						}
						else if (val == "folder") {
							// the WebApp picked a folder: {"event":"folder","message":"ambivalence","from":"webapp"}
							// a bare name only (no path), loaded by VDSessionFacade::update()
							std::string folder = json.getChild("message").getValue<std::string>();
							// no leading or trailing dot/space ("." reloaded the assets root; Windows drops a
							// trailing dot or space); the folder must exist (VDSessionFacade::update)
							bool safe = !folder.empty() && folder.size() <= 64 && folder.find("..") == std::string::npos
								&& folder.front() != '.' && folder.front() != ' ' && folder.back() != '.' && folder.back() != ' ';
							for (char c : folder) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '_' || c == '-' || c == '.')) safe = false;
							if (safe) mVDMediator->requestFolder(folder);
						}
						else if (val == "transport") {
							// the WebApp's Play/Pause/seek: {"event":"transport","message":"play"|"pause"|"seek","position":12.5}
							// (Cinder plays the folder's song when it runs, see VDMix::transport); its own
							// {"from":"cinder"} state messages come back here too only from other Cinders: ignored
							const std::string cmd = json.getChild("message").getValue<std::string>();
							const bool fromCinder = json.hasChild("from") && json.getChild("from").getValue<std::string>() == "cinder";
							if (!fromCinder && (cmd == "play" || cmd == "pause" || cmd == "seek")) {
								double position = json.hasChild("position") ? json.getChild("position").getValue<double>() : -1.0;
								// finite and within a day; a huge value became inf in the video seek
								if (!std::isfinite(position) || position > 86400.0) position = -1.0;
								mVDMediator->requestTransport(cmd, position);
							}
						}
						else if (val == "clock") {
							// Ableton Live's clock from TSWebsocketServer (2026-12-11, studies/time-sync.md):
							// {"event":"clock","from":"live","playing":true,"bpm":120,"beat":38.5,...}, beat from Live's bar 1 = 0
							const bool fromLive = json.hasChild("from") && json.getChild("from").getValue<std::string>() == "live";
							if (fromLive && json.hasChild("bpm") && json.hasChild("beat")) {
								const double bpm = json.getChild("bpm").getValue<double>();
								const double beat = json.getChild("beat").getValue<double>();
								const bool playing = json.hasChild("playing") && json.getChild("playing").getValue<bool>();
								if (std::isfinite(bpm) && bpm > 0.0 && bpm < 1000.0 && std::isfinite(beat) && beat > -1000.0 && beat < 1.0e7)
									mVDMediator->setLiveClock(playing, beat, bpm);
							}
						}
						else if (val == "slide") {
							// a slide deck (abletonmeeting): {"event":"slide","message":12,"folder":"ableton","fbo":0}
							// = image 12 of fbo 0's sequence, held; ignored unless that folder is loaded
							const int index = json.getChild("message").getValue<int>();
							const unsigned int fbo = json.hasChild("fbo") ? json.getChild("fbo").getValue<unsigned int>() : 0;
							const std::string folder = json.hasChild("folder") ? json.getChild("folder").getValue<std::string>() : "";
							if (!folder.empty() && index >= 0 && index < 100000 && fbo < 64) mVDMediator->requestSlide(folder, fbo, index);
						}
						else if (val == "folderquery") {
							// the WebApp asks which folder is loaded (answered with a "folder" event);
							// another Cinder's startup query is for the WebApp, not for us
							const bool fromCinder = json.hasChild("from") && json.getChild("from").getValue<std::string>() == "cinder";
							if (!fromCinder) mVDMediator->requestFolderAnnounce();
						}
						else if (val == "codeview") {
							// live code view: {"event":"codeview","message":<editor text>,"line":1,"col":0,"errors":[3],"active":true,"lang":"glsl"}
							// "lang": "glsl" (default) or "strudel", each shown in its own part of VDCode
							int line = json.hasChild("line") ? json.getChild("line").getValue<int>() : 1;
							int col = json.hasChild("col") ? json.getChild("col").getValue<int>() : 0;
							bool active = json.hasChild("active") ? json.getChild("active").getValue<bool>() : true;
							std::vector<int> errorLines;
							if (json.hasChild("errors")) {
								for (const JsonTree& e : json.getChild("errors")) errorLines.push_back(e.getValue<int>());
							}
							std::string lang = json.hasChild("lang") ? json.getChild("lang").getValue<std::string>() : "glsl";
							mVDMediator->setCodeViewState(json.getChild("message").getValue<std::string>(), line, col, errorLines, active, lang);
						}
						else {
							// unknown event
							//CI_LOG_V("VDWebsocket unknown event: " + val);
						}
					}
				}
			}
			catch (cinder::JsonTree::Exception exception) {
				/*mVDSettings->mWebSocketsMsg += " error jsonparser exception: ";
				mVDSettings->mWebSocketsMsg += exception.what();
				mVDSettings->mWebSocketsMsg += "  ";*/
				mWebSocketsMsg = exception.what();
			}
			// anything else (filesystem, bad_alloc...) used to escape through websocketpp: crash
			catch (const std::exception& e) {
				mWebSocketsMsg = e.what();
			}
			catch (...) {
				mWebSocketsMsg = "websocket message not handled";
			}
		}
		else if (msg.substr(0, 2) == "/*") {
			// shader with json info				
			unsigned closingCommentPosition = msg.find("*/");
			if (closingCommentPosition > 0) {
				JsonTree json;
				try {
					// create folders if they don't exist
					fs::path pathsToCheck = getAssetPath("") / "glsl";
					if (!fs::exists(pathsToCheck)) fs::create_directory(pathsToCheck);
					pathsToCheck = getAssetPath("") / "glsl" / "received";
					if (!fs::exists(pathsToCheck)) fs::create_directory(pathsToCheck);
					pathsToCheck = getAssetPath("") / "glsl" / "processed";
					if (!fs::exists(pathsToCheck)) fs::create_directory(pathsToCheck);
					// find commented header
					std::string jsonHeader = msg.substr(2, closingCommentPosition - 2);
					ci::JsonTree::ParseOptions parseOptions;
					parseOptions.ignoreErrors(false);
					json = JsonTree(jsonHeader, parseOptions);
					std::string title = json.getChild("title").getValue<std::string>();
					std::string fragFileName = title + ".frag"; // with uniforms
					std::string glslFileName = title + ".glsl"; // without uniforms, need to include shadertoy.inc
					std::string shader = msg.substr(closingCommentPosition + 2);

					std::string processedContent = "/*" + jsonHeader + "*/";
					// check uniforms presence
					std::size_t foundUniform = msg.find("uniform");

					if (foundUniform != std::string::npos) {
						// found uniforms
					}
					else {
						// save glsl file without uniforms as it was received
						fs::path currentFile = getAssetPath("") / "glsl" / "received" / glslFileName;
						/*ofstream mFrag(currentFile.string(), std::ofstream::binary);
						mFrag << msg;
						mFrag.close();*/


						// uniforms not found, add include
						processedContent += "#include shadertoy.inc";
					}
					processedContent += shader;

					// save processed file
					/*fs::path processedFile = getAssetPath("") / "glsl" / "processed" / fragFileName;
					ofstream mFragProcessed(processedFile.string(), std::ofstream::binary);
					mFragProcessed << processedContent;
					mFragProcessed.close();
					CI_LOG_V("processed file saved:" + processedFile.string());*/

				}
				catch (cinder::JsonTree::Exception exception) {
					/*mVDSettings->mWebSocketsMsg += " error jsonparser exception: ";
					mVDSettings->mWebSocketsMsg += exception.what();
					mVDSettings->mWebSocketsMsg += "  ";*/
					mWebSocketsMsg = exception.what();
				}
				catch (const std::exception& e) {
					mWebSocketsMsg = e.what();
				}
				catch (...) {
					mWebSocketsMsg = "websocket message not handled";
				}
			}
		}

		else if (msg.substr(0, 7) == "#version") {
			// fragment shader from live coding
			// route it to websockets clients
			//if (mVDSettings->mIsRouter) {
			wsWrite(msg);
			//}
		}
		else if (first == "/")
		{
			// osc from videodromm-nodejs-router
			/*int f = msg.size();
			const char c = msg[9];
			int s = msg[12];
			int t = msg[13];
			int u = msg[14];*/

		}
		else if (first == "I") {

			if (msg == "ImInit") {
				// send ImInit OK
				/*if (!remoteClientActive) { remoteClientActive = true; ForceKeyFrame = true;
				// Send confirmation mServer.write("ImInit"); // Send font texture unsigned char* pixels; int width, height;
				ImGui::GetIO().Fonts->GetTexDataAsAlpha8(&pixels, &width, &height); PreparePacketTexFont(pixels, width, height);SendPacket();
				}*/
			}
			else if (msg.substr(0, 11) == "ImMouseMove") {
				/*string trail = msg.substr(12);
				unsigned commaPosition = trail.find(",");
				if (commaPosition > 0) { mouseX = atoi(trail.substr(0, commaPosition).c_str());
				mouseY = atoi(trail.substr(commaPosition + 1).c_str()); ImGuiIO& io = ImGui::GetIO();
				io.MousePos = toPixels(vec2(mouseX, mouseY)); }*/
			}
			else if (msg.substr(0, 12) == "ImMousePress") {
				/*ImGuiIO& io = ImGui::GetIO(); // 1,0 left click 1,1 right click
				io.MouseDown[0] = false; io.MouseDown[1] = false; int rightClick = atoi(msg.substr(15).c_str());
				if (rightClick == 1) { io.MouseDown[0] = false; io.MouseDown[1] = true; }
				else { io.MouseDown[0] = true; io.MouseDown[1] = false;
				}*/
			}
		}
	}
}
/*std::string VDWebsocket::getReceivedShader() {
	shaderReceived = false;
	return receivedFragString;
}*/
std::string VDWebsocket::getReceivedUniforms() {
	shaderUniforms = false;
	return receivedUniformsString;
}
void VDWebsocket::setWSMsg(const std::string& aMsg) {
	mWebSocketsMsg = aMsg;
};
std::string VDWebsocket::getWSMsg() {
	return mWebSocketsMsg;
}
void VDWebsocket::wsConnect() {
	mWebSocketsMsg = "Connecting...";
	mLastReconnectAttempt = getElapsedSeconds(); // Reset reconnect timer
	mClient.connectOpenEventHandler([&]() {
		clientConnected = true;
		mFailureLogged = false;
		mConnecting = false;
		mWebSocketsMsg = "Connected";
		CI_LOG_I("websocket open");
		//mVDSettings->mWebSocketsNewMsg = true;
	});
	mClient.connectCloseEventHandler([&]() {
		clientConnected = false;
		mConnecting = false;
		mWebSocketsMsg = "Disconnected";
		CI_LOG_W("websocket closed");
		//mVDSettings->mWebSocketsNewMsg = true;
	});
	mClient.connectFailEventHandler([&](std::string err) {
		// the wrapper also reports a failed write here: an open connection stays open (its close or
		// interrupt event says when it really drops); only a connection being made has failed
		if (!clientConnected) mConnecting = false;
		mWebSocketsMsg = "WS Error";
		//mVDSettings->mWebSocketsNewMsg = true;
		if (!err.empty()) {
			mWebSocketsMsg += ": " + err;
		}
		// once per outage: the reconnect below retries every few seconds while the server is down
		if (!mFailureLogged) {
			CI_LOG_W("websocket failed: " << err << " (retrying quietly until it connects)");
			mFailureLogged = true;
		}
	});
	mClient.connectInterruptEventHandler([&]() {
		clientConnected = false;
		mConnecting = false;
		mWebSocketsMsg = "WS Interrupted";
		CI_LOG_W("websocket interrupted");
		//mVDSettings->mWebSocketsNewMsg = true;
	});
	mClient.connectPingEventHandler([&](std::string msg) {
		mWebSocketsMsg = "WS Ponged";
		//mVDSettings->mWebSocketsNewMsg = true;
		if (!msg.empty())
		{
			//mVDSettings->mWebSocketsMsg += ": " + msg;
		}
	});
	mClient.connectMessageEventHandler([&](std::string msg) {
		parseMessage(msg);
	});
	// connected only once the handshake is done (open handler): a send before that fails with
	// "invalid state", whose fail handler stopped the polling, so the handshake never went out
	// (seen on the Mac, where the folder/transport sync sends on the first frame).
	// Set before connecting: a synchronous failure in connect() clears it.
	mConnecting = true;
	mConnectStarted = getElapsedSeconds();
	wsClientConnect();
}

void VDWebsocket::wsClientConnect()
{
	std::stringstream s;
	if (mWSPort == 443) {
		s << mWSHost; 
	}
	else {
		if (mWSPort == 80) {
			s << "ws://" << mWSHost; 
		}
		else {
			s << "ws://" << mWSHost << ":" << mWSPort << "/?app=vdc";
		}
	}
	// BL TEMP s << "ws://127.0.0.1:8088";
	mWebSocketsMsg = s.str(); // shown in the UI: without the token
	// TSWebsocketServer's ACCESS_TOKEN, when set (VDAccessToken.h)
	mClient.connect(access::withToken(s.str()));
	//mClient.ping();
}
void VDWebsocket::wsClientDisconnect()
{

	if (clientConnected || mConnecting)
	{
		clientConnected = false;
		mConnecting = false;
		mClient.disconnect();
		mAutoReconnect = false; // Disable auto-reconnect when manually disconnecting
	}

}
void VDWebsocket::wsWrite(const std::string& msg)
{
	// 20240128 don't send to avoid loop if (clientConnected) mClient.write(msg);
}

void VDWebsocket::sendJSON(const std::string& params) {

	wsWrite(params);

}
void VDWebsocket::toggleAuto(unsigned int aIndex) {
	// toggle
	//mVDAnimation->toggleAuto(aIndex);
	// TODO send json	
}
void VDWebsocket::toggleTempo(unsigned int aIndex) {
	// toggle
	//mVDAnimation->toggleTempo(aIndex);
	// TODO send json	
}
void VDWebsocket::toggleValue(unsigned int aIndex) {
	// toggle
	//mVDAnimation->toggleValue(aIndex);
	/*stringstream sParams;
	// TODO check boolean value:
	sParams << "{\"params\" :[{\"name\" : " << aIndex << ",\"value\" : " << (int)mVDAnimation->getBoolUniformValueByIndex(aIndex) << "}]}";
	string strParams = sParams.str();
	sendJSON(strParams);*/
}
void VDWebsocket::resetAutoAnimation(unsigned int aIndex) {
	// reset
	//mVDAnimation->resetAutoAnimation(aIndex);
	// TODO: send json	
}

void VDWebsocket::changeBoolValue(unsigned int aControl, bool aValue) {
	// check if changed
	//mVDAnimation->setBoolUniformValueByIndex(aControl, aValue);
	//stringstream sParams;
	//// TODO: check boolean value:
	//sParams << "{\"params\" :[{\"name\" : " << aControl << ",\"value\" : " << (int)aValue << "}]}";
	//string strParams = sParams.str();
	//sendJSON(strParams);
}
void VDWebsocket::changeIntValue(unsigned int aControl, int aValue) {
	//mVDAnimation->setIntUniformValueByIndex(aControl, aValue);
}
void VDWebsocket::changeFloatValue(unsigned int aControl, float aValue, bool forceSend, bool toggle, bool increase, bool decrease) {
	/* std::stringstream sParams;
	if (aControl == 31) {
		CI_LOG_V("old value " + toString(mVDAnimation->getFloatUniformValueByIndex(aControl)) + " newvalue " + toString(aValue));
	}*/
	/*float newValue;
	if (increase) {
		// increase
		newValue = mVDAnimation->getFloatUniformValueByIndex(aControl) + 0.1f;
		if (newValue > 1.0f) newValue = 1.0f;
		aValue = newValue;
	}
	else {
		// decrease
		if (decrease) {
			newValue = mVDAnimation->getFloatUniformValueByIndex(aControl) - 0.1f;
			if (newValue < 0.0f) newValue = 0.0f;
			aValue = newValue;
		}
		else {
			// toggle
			if (toggle) {
				newValue = mVDAnimation->getFloatUniformValueByIndex(aControl);
				if (newValue > 0.0f) { newValue = 0.0f; }
				else { newValue = 1.0f; } // Check for max instead?
				aValue = newValue;
			}
		}
	}
	// check if changed
	if ((mVDAnimation->setFloatUniformValueByIndex(aControl, aValue) && aControl != mVDUniforms->IFPS) || forceSend) {
		stringstream sParams;
		// update color vec3
		if (aControl > 0 && aControl < 4) {
			mVDAnimation->setVec3UniformValueByIndex(61, vec3(mVDAnimation->getFloatUniformValueByIndex(1), mVDAnimation->getFloatUniformValueByIndex(2), mVDAnimation->getFloatUniformValueByIndex(3)));
			colorWrite(); //lights4events
		}
		if (aControl == 29 || aControl == 30) {
			mVDAnimation->setVec3UniformValueByIndex(60, vec3(mVDAnimation->getFloatUniformValueByIndex(29), mVDAnimation->getFloatUniformValueByIndex(30), 1.0));
		}
		sParams << "{\"params\" :[{\"name\" : " << aControl << ",\"value\" : " << mVDAnimation->getFloatUniformValueByIndex(aControl) << "}]}";
		string strParams = sParams.str();

		sendJSON(strParams);
	}*/
	/* TMP 20230226 begin
	stringstream sParams;
	// update color vec3
	if (aControl > 10 && aControl < 19) {
		sParams << "{\"params\" :[{\"name\" : " << aControl << ",\"value\" : " << aValue << "}]}";
		string strParams = sParams.str();
		sendJSON(strParams);
	}
	// TMP 20230226 end */
}
void VDWebsocket::changeShaderIndex(unsigned int aWarpIndex, unsigned int aWarpShaderIndex, unsigned int aSlot) {
	//aSlot 0 = A, 1 = B,...
	std::stringstream sParams;
	sParams << "{\"cmd\" :[{\"type\" : 1,\"warp\" : " << aWarpIndex << ",\"shader\" : " << aWarpShaderIndex << ",\"slot\" : " << aSlot << "}]}";
	std::string strParams = sParams.str();
	sendJSON(strParams);
}
void VDWebsocket::changeWarpFboIndex(unsigned int aWarpIndex, unsigned int aWarpFboIndex, unsigned int aSlot) {
	//aSlot 0 = A, 1 = B,...
	std::stringstream sParams;
	sParams << "{\"cmd\" :[{\"type\" : 0,\"warp\" : " << aWarpIndex << ",\"fbo\" : " << aWarpFboIndex << ",\"slot\" : " << aSlot << "}]}";
	std::string strParams = sParams.str();
	sendJSON(strParams);
}
void VDWebsocket::changeFragmentShader(const std::string& aFragmentShaderText) {

	std::stringstream sParams;
	sParams << "{\"event\" : \"frag\",\"message\" : \"" << aFragmentShaderText << "\"}";
	std::string strParams = sParams.str();
	sendJSON(strParams);
}
void VDWebsocket::colorWrite()
{
	/* remove apache untick proxy mode in nginx
	location /ws {
	proxy_pass http://domain;
	proxy_http_version 1.1;
	proxy_set_header Upgrade $http_upgrade;
	proxy_set_header Connection "Upgrade";
	}
	*/
	// lights4events
	/*char col[97];
	int r = (int)(mVDAnimation->getFloatUniformValueByIndex(1) * 255);
	int g = (int)(mVDAnimation->getFloatUniformValueByIndex(2) * 255);
	int b = (int)(mVDAnimation->getFloatUniformValueByIndex(3) * 255);
	int a = (int)(mVDAnimation->getFloatUniformValueByIndex(4) * 255);
	//sprintf(col, "#%02X%02X%02X", r, g, b);
	sprintf(col, "{\"type\":\"action\", \"parameters\":{\"name\":\"FC\",\"parameters\":{\"color\":\"#%02X%02X%02X%02X\",\"fading\":\"NONE\"}}}", a, r, g, b);
	wsWrite(col);*/
	//mL4EClient.write(col);
}

void VDWebsocket::update() {
	if (clientConnected || mConnecting)
	{
		mClient.poll();
		// a connection attempt that never answers: give up, the reconnect below tries again
		if (mConnecting && !clientConnected && getElapsedSeconds() - mConnectStarted > 10.0) mConnecting = false;
	}
	if (!clientConnected && !mConnecting && mAutoReconnect)
	{
		// Auto-reconnect logic when disconnected
		double currentTime = getElapsedSeconds();
		if (currentTime - mLastReconnectAttempt >= mReconnectInterval)
		{
			mLastReconnectAttempt = currentTime;
			mWebSocketsMsg = "Auto-reconnecting...";
			wsConnect();
		}
	}

}
