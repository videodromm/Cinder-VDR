#pragma once

#include "cinder/Cinder.h"
#include <algorithm>
#include <cmath>
#if defined( _WIN32 ) && ! defined( WIN32_LEAN_AND_MEAN )
// must be defined before the first Windows header (pulled in by cinder/app/App.h) is seen,
// otherwise asio/websocketpp later in the translation unit hits "WinSock.h has already been included"
#define WIN32_LEAN_AND_MEAN
#endif
#include "cinder/app/App.h"
#include "cinder/gl/gl.h"
//!  json
#include "cinder/JsonTree.h"


using namespace ci;
using namespace ci::app;

namespace videodromm
{
	// NDI appended at the end, not inserted - these values are persisted as raw ints in fbo*.json's
	// "texturemode" field, so existing saved configs must keep resolving to the same mode
	enum VDTextureMode { UNKNOWN, IMAGE, SEQUENCE, MOVIE, CAMERA, SHARED, AUDIO, STREAM, PARTS, TEXT, NDI };
	// FBO0, FBO1, FBO2, FBO3, FBO4, FBO5,
	enum VDDisplayMode {
		FX,
		POST,
		WARP
	};
	//enum class UniformTypes { FLOAT, SAMPLER2D, VEC2, VEC3, VEC4, INT, BOOL };
	// cinder::gl::GlslProg::Uniform
	struct VDUniformStruct
	{
		std::string						name;
		int								uniformType;
		int								index;
		float							defaultValue;
		float							targetValue;
		float							floatValue;
		float							minValue;
		float							maxValue;
		bool							overrideValue;
		int								anim;
		/*bool							autotime;
		bool							automatic;
		bool							autobass;
		bool							automid;
		bool							autotreble;*/
		int								textureIndex;
		//bool							isValid;
		// vec4 uniforms below 300 (the Kinect joints, 200..231) keep their value here: the ones from 300 up (iMouse,
		// iDate...) store their components as float uniforms at index - 300 + k instead (2026-11-17)
		ci::vec4						vec4Value = ci::vec4(0.0f);
	};

	// stores the pointer to the VDUniforms instance
	typedef std::shared_ptr<class VDUniforms> VDUniformsRef;

	class VDUniforms {
	public:
		VDUniforms();
		static VDUniformsRef				UNIFORMS;
		static VDUniformsRef				create();
		/*{
			return std::shared_ptr<VDUniforms>(new VDUniforms());
		}*/
		enum VDParameters {
			//! maximum number of fbos, shaders, textures
			MAX = 14,
			// uniform indexes
			// float
			ITIME = 0,
			ICOLORX = 1,
			ICOLORY = 2,
			ICOLORZ = 3,
			IALPHA = 4,
			IFRX = 5,
			IFGX = 6,
			IFBX = 7,
			// ISOBEL = now 87,
			IZOOM = 8,
			IFACTOR = 9,
			IVIGNETTE = 10,		// was 82 A#4
			IROTATIONSPEED = 11,
			IEFFECT = 12, // was 28

			ISMOOTH = 13,
			IRATIO = 14, // was 27
			IPIXELATE = 15,
			ITRIXELS = 16,
			ICHROMATIC = 17,
			IXFADE = 18,

			IMOUSEX = 19,
			IMOUSEY = 20,
			IMOUSEZ = 21,
			IMOUSEW = 22,

			IRENDERXYX = 23,
			IRENDERXYY = 24,
			// param to modify (vsn1)
			ISELECTED = 25,
			ISTEPS = 26,
			IEXPOSURE = 27, // was 14
			ITIMEFACTOR = 28,

			//27 28 avail
			ISPEED = 29,
			ICONTOUR = 30,

			IWEIGHT0 = 31,
			IWEIGHT1 = 32,
			IWEIGHT2 = 33,
			IWEIGHT3 = 34,
			IWEIGHT4 = 35,
			IWEIGHT5 = 36,
			IWEIGHT6 = 37,
			IWEIGHT7 = 38,
			IWEIGHT8 = 39,
			
			ISTART = 41,
			IDELTATIME = 42,
			ITEMPOTIME = 43,
			IFPS = 44,
			IBPM = 45,
			IVFALLOFF = 46,
			TIME = 47,
			IBADTV = 48,
			IAUDIOX = 49,
			IDISPLAYMODE = 51,
			IMAXVOLUME = 52,
			IMULT = 53,
			IPAR0 = 54,
			IPAR1 = 55,
			IPAR2 = 56,
			IPAR3 = 57,
			IPAR4 = 58,
			IPAR5 = 59,

			// int
			IBLENDMODE = 60,
			IBEAT = 61,
			IBAR = 62,
			IBARBEAT = 63,
			IFBOA = 64,
			IFBOB = 65,
			IOUTW = 66,
			IOUTH = 67,
			IBEATSPERBAR = 69,
			IPHASE = 70,
			ITRACK = 71,
			IVAMOUNT = 72,
			IDATEX = 73,
			IDATEY = 74,
			IDATEZ = 75,
			IDATEW = 76,
			IBARSTART = 77,
			// booleans 80 to 110
			ICLEAR = 82,	// 
			ITOGGLE = 83,	// B4 for sos
			IEDGE = 84,		// mixette wrap: 1 repeats the border pixels (iRenderXYX/Y lines), 0 black
			IINVERT = 86,	// D5
			ISOBEL = 87,
			IGREYSCALE = 88,
			IGLITCH = 89,	// was A4 now what?

			IBACKGROUNDCOLORX = 101,
			IBACKGROUNDCOLORY = 102,
			IBACKGROUNDCOLORZ = 103,

			IRESOLUTIONX = 121,
			IRESOLUTIONY = 122,
			IPIXELX = 124,
			IPIXELY = 125,

			IDEBUG = 129,
			IXORY = 130,
			IFLIPH = 131,
			IFLIPV = 132,
			IFLIPPOSTH = 133,
			IFLIPPOSTV = 134,

			/*
				IRHANDX = 110,
				IRHANDY = 111,
				IRHANDZ = 112,
				ILHANDX = 113,
				ILHANDY = 114,
				ILHANDZ = 115,*/

			IFREQ0 = 140,
			IFREQ1 = 141,
			IFREQ2 = 142,
			IFREQ3 = 143,
			// vec2
			RESOLUTION = 150, // vec2 for hydra
			RENDERSIZE = 151, // vec2 for ISF
			// srcarea
			SRCXLEFT = 160,
			SRCXRIGHT = 161,
			SRCYLEFT = 162,
			SRCYRIGHT = 163,

			ISPEED0 = 170,
			ISPEED1 = 171,
			ISPEED2 = 172,
			ISPEED3 = 173,
			ISPEED4 = 174,
			ISPEED5 = 175,
			ISPEED6 = 176,
			ISPEED7 = 177,
			ISPEED8 = 178,
			ISPEED9 = 179,
			ISPEED10 = 180,
			ISPEED11 = 181,
			ISPEED12 = 182,
			ISPEED13 = 183,
			ISPEED14 = 184,
			ISPEED15 = 185,

			// audience (Reymenta, studies/reymenta-audience.md): room-level values sent by the audience
			// server over the websocket, 0..1; iAud0..iAud31 = 260..291 (IAUD0 + n). Not 200..231: the Kinect joints
			// (createVec4Uniform("Pelvis", 200...) in VDUniforms.cpp) use those numbers.
			IAUD0 = 260,
			IAUDCOUNT = 32,
			// Kinect summary (VDKinectOsc, 2026-11-17), sent as OSC /cc <index> <value> and over the websocket:
			// iKin0 people count, iKin1 room energy 0..1, iKin2 main person present 0/1, iKin3 main person energy 0..1,
			// iKin4 main x 0..1 (left to right as seen by the camera), iKin5 main distance (m), iKin6 hands height
			// (-1 below the hips .. 1 above the head), iKin7 hands spread 0..1
			IKIN0 = 292,
			IKINCOUNT = 8,
			// cursor follow (VDSession, mix.json "cursorfollow", 2026-11-28): a vec4 stored whole, separate from iMouse
			ICURSOR = 240,

			ICOLUMN1 = 251, // Resolume
			ICOLUMN2 = 252,
			ICOLUMN3 = 253,
			ICOLUMN4 = 254,
			ICOLUMN5 = 255,
			ICOLUMN6 = 256,
			ICOLUMN7 = 257,
			ICOLUMN8 = 258,

			ICOLOR = 301,
			IMOUSE = 319,
			IDATE = 373,
			IBACKGROUNDCOLOR = 401,
			IRESOLUTION = 421,
			IRENDERXY = 424,
			IUISCALE = 425

		};
		bool							isExistingUniform(const std::string& aName);
		int								getUniformType(unsigned int aIndex) {
			return shaderUniforms[aIndex].uniformType;
		}
		int								getUniformTypeByName(const std::string& aName) {
			return shaderUniforms[stringToIndex(aName)].uniformType;
		}
		std::string						getUniformName(unsigned int aIndex) {
			return shaderUniforms[aIndex].name;
		}
		float							getDefaultUniformValue(unsigned int aIndex) {
			return shaderUniforms[aIndex].defaultValue;
		}
		float							getTargetUniformValue(unsigned int aIndex) {
			return shaderUniforms[aIndex].targetValue;
		}
		void							setTargetUniformValue(unsigned int aIndex, float aValue) {
			shaderUniforms[aIndex].targetValue = aValue;
		}
		int								getUniformTextureIndex(unsigned int aIndex) {
			return shaderUniforms[aIndex].textureIndex;
		}
		void							setAnim(unsigned int aCtrl, unsigned int aAnim) {
			// an index from the network that isn't a uniform: ignored (operator[] created it)
			auto it = shaderUniforms.find(aCtrl);
			if (it != shaderUniforms.end()) it->second.anim = aAnim;
		}
		unsigned int					getAnim(unsigned int aCtrl) {
			return shaderUniforms[aCtrl].anim;
		}
		bool setUniformValue(unsigned int aIndex, float aValue);
		//void setUniformValueByName(const std::string& aName, float aValue);
		int								getUniformIndexForName(const std::string& aName) {
			return shaderUniforms[stringToIndex(aName)].index;
		};

		void setVec2UniformValueByName(const std::string& aName, vec2 aValue) {
			if (aName == "") {
				//CI_LOG_E("empty error");
			}
			else {
				shaderUniforms[stringToIndex(aName + "X")].floatValue = aValue.x;
				shaderUniforms[stringToIndex(aName + "Y")].floatValue = aValue.y;
			}
		}
		void setVec2UniformValueByIndex(unsigned int aIndex, vec2 aValue) {
			//IRES 120 IRESX 121 IRESY 122 TODO COLOR RENDERSIZE
			shaderUniforms[aIndex - 300].floatValue = aValue.x;
			shaderUniforms[aIndex - 299].floatValue = aValue.y;
		}
		void setVec3UniformValueByName(const std::string& aName, vec3 aValue) {
			if (aName != "") {
				shaderUniforms[stringToIndex(aName + "X")].floatValue = aValue.x;
				shaderUniforms[stringToIndex(aName + "Y")].floatValue = aValue.y;
				shaderUniforms[stringToIndex(aName + "Z")].floatValue = aValue.z;
			}
		}
		void setVec3UniformValueByIndex(unsigned int aIndex, vec3 aValue) {
			shaderUniforms[aIndex - 300].floatValue = aValue.x;
			shaderUniforms[aIndex - 299].floatValue = aValue.y;
			shaderUniforms[aIndex - 298].floatValue = aValue.z;
		}
		void setVec4UniformValueByName(const std::string& aName, vec4 aValue) {
			if (aName != "") {
				shaderUniforms[stringToIndex(aName + "X")].floatValue = aValue.x;
				shaderUniforms[stringToIndex(aName + "Y")].floatValue = aValue.y;
				shaderUniforms[stringToIndex(aName + "Z")].floatValue = aValue.z;
				shaderUniforms[stringToIndex(aName + "W")].floatValue = aValue.w;
			}
		}
		void setVec4UniformValueByIndex(unsigned int aIndex, vec4 aValue) {
			// OSC can send any index: only existing uniforms are written (and no unsigned wrap below 300)
			if (aIndex < 300) {
				// the Kinect joints (200..231): a real vec4 (they used to be dropped here, 2026-11-17)
				auto v = shaderUniforms.find(aIndex);
				if (v != shaderUniforms.end() && v->second.uniformType == GL_FLOAT_VEC4) v->second.vec4Value = aValue;
				return;
			}
			const float values[4] = { aValue.x, aValue.y, aValue.z, aValue.w };
			for (unsigned int k = 0; k < 4; k++) {
				auto it = shaderUniforms.find(aIndex - 300 + k);
				if (it != shaderUniforms.end()) it->second.floatValue = values[k];
			}
		}
		vec2							getVec2UniformValueByName(const std::string& aName) {
			return vec2(shaderUniforms[stringToIndex(aName + "X")].floatValue,
				shaderUniforms[stringToIndex(aName + "Y")].floatValue);
		}
		vec3							getVec3UniformValueByName(const std::string& aName) {
			return vec3(shaderUniforms[stringToIndex(aName + "X")].floatValue,
				shaderUniforms[stringToIndex(aName + "Y")].floatValue,
				shaderUniforms[stringToIndex(aName + "Z")].floatValue);
		}
		vec4							getVec4UniformValueByName(const std::string& aName) {
			auto d = mVec4Direct.find(aName);
			if (d != mVec4Direct.end()) return shaderUniforms[d->second].vec4Value;
			return vec4(shaderUniforms[stringToIndex(aName + "X")].floatValue,
				shaderUniforms[stringToIndex(aName + "Y")].floatValue,
				shaderUniforms[stringToIndex(aName + "Z")].floatValue,
				shaderUniforms[stringToIndex(aName + "W")].floatValue);
		}

		float							getMinUniformValue(unsigned int aIndex) {
			return shaderUniforms[aIndex].minValue;
		}
		float							getMaxUniformValue(unsigned int aIndex) {
			return shaderUniforms[aIndex].maxValue;
		}
		float							getMinUniformValueByName(const std::string& aName) {
			if (aName == "") {
			}
			return shaderUniforms[stringToIndex(aName)].minValue;
		}
		float							getMaxUniformValueByName(const std::string& aName) {
			if (aName == "") {
			}
			return shaderUniforms[stringToIndex(aName)].maxValue;
		}
		float							getUniformValue(unsigned int aIndex) {
			return shaderUniforms[aIndex].floatValue;
		}
		// ITIME back to 0 (VDAnimation computes it every frame as (elapsed - ISTART) x speed x factor):
		// ISTART written directly, its 1..4200 range would reject an uptime over 70 minutes
		void							resetTime() {
			shaderUniforms[ISTART].floatValue = (float)ci::app::getElapsedSeconds();
			shaderUniforms[ITIME].floatValue = 0.0f;
		}
		// ITIME set from an external clock (the audio file's position, see VDAnimation::update()),
		// written directly like resetTime(); ISTART follows so a later resetTime()-free run continues from it
		void							setTime(float aSeconds) {
			shaderUniforms[ITIME].floatValue = aSeconds;
			shaderUniforms[ISTART].floatValue = (float)ci::app::getElapsedSeconds() - aSeconds;
		}
		// song position from the audio file clock (see VDAnimation::update()), in beats from bar 1:
		// iBar = bar number from 1 and iBeat = beat in the bar from 0, like Ableton/Transthor's OSC
		// /bar and /beat (minus 1); iBarBeat = whole beats since bar 1. Written directly like
		// setTime(): iBarBeat's 1..3600 range would reject beat 0
		void							setSongPosition(float aBeats) {
			const float beatsPerBar = shaderUniforms[IBEATSPERBAR].floatValue > 0.0f ? shaderUniforms[IBEATSPERBAR].floatValue : 4.0f;
			const float beats = std::floor(std::max(aBeats, 0.0f));
			shaderUniforms[IBAR].floatValue = std::floor(beats / beatsPerBar) + 1.0f;
			shaderUniforms[IBEAT].floatValue = std::fmod(beats, beatsPerBar);
			shaderUniforms[IBARBEAT].floatValue = beats;
		}
		int								getUniformAnim(unsigned int aIndex) {
			return shaderUniforms[aIndex].anim;
		}

		int								getSampler2DUniformValueByName(const std::string& aName) {
			return shaderUniforms[stringToIndex(aName)].textureIndex;
		}
		float							getUniformValueByName(const std::string& aName) {
			if (aName == "") {
				return 1.0f;
			}
			else {
				return shaderUniforms[stringToIndex(aName)].floatValue;
			}
		}
		// public for hydra
		void createFloatUniform(const std::string& aName, int aCtrlIndex, float aValue = 1.0f, float aMin = 0.0f, float aMax = 1.0f, bool overrideValue = false) {
			if (aName != "") {
				shaderUniforms[aCtrlIndex].name = aName;
				shaderUniforms[aCtrlIndex].minValue = aMin;
				shaderUniforms[aCtrlIndex].maxValue = aMax;
				shaderUniforms[aCtrlIndex].defaultValue = aValue;
				shaderUniforms[aCtrlIndex].targetValue = aValue;
				shaderUniforms[aCtrlIndex].overrideValue = overrideValue;
				shaderUniforms[aCtrlIndex].anim = 0;
				shaderUniforms[aCtrlIndex].index = aCtrlIndex;
				shaderUniforms[aCtrlIndex].floatValue = aValue;
				shaderUniforms[aCtrlIndex].uniformType = GL_FLOAT;
				//shaderUniforms[aCtrlIndex].isValid = true;
			}
		}
		void createSampler2DUniform(const std::string& aName, int aCtrlIndex, int aTextureIndex = 0) {
			shaderUniforms[aCtrlIndex].name = aName;
			shaderUniforms[aCtrlIndex].textureIndex = aTextureIndex;
			shaderUniforms[aCtrlIndex].index = aCtrlIndex;
			shaderUniforms[aCtrlIndex].uniformType = GL_SAMPLER_2D;
			//shaderUniforms[aCtrlIndex].isValid = true;
		}
		int getErrorCode() {
			return mErrorCode;
		}

	private:

		std::map<int, VDUniformStruct>		shaderUniforms;
		// vec4 uniforms stored whole (index < 300: the Kinect joints), by name, for getVec4UniformValueByName
		std::map<std::string, int>			mVec4Direct;
		//fs::path							mUniformsJson;
		//! read a uniforms json file 
		void								loadUniforms(const ci::DataSourceRef& source);
		int									mLastBeat = 0;

		void								floatFromJson(const ci::JsonTree& json);
		void								sampler2dFromJson(const ci::JsonTree& json);
		void								vec2FromJson(const ci::JsonTree& json);
		void								vec3FromJson(const ci::JsonTree& json);
		void								vec4FromJson(const ci::JsonTree& json);
		//void								intFromJson(const ci::JsonTree& json);
		//void								boolFromJson(const ci::JsonTree& json);
		// render windows
		int									mRenderWidth;
		int									mRenderHeight;

		void createVec2Uniform(const std::string& aName, int aCtrlIndex, vec2 aValue = vec2(0.0)) {
			shaderUniforms[aCtrlIndex].name = aName;
			shaderUniforms[aCtrlIndex].index = aCtrlIndex;
			shaderUniforms[aCtrlIndex].uniformType = GL_FLOAT_VEC2;
			//shaderUniforms[aCtrlIndex].isValid = true;
			shaderUniforms[aCtrlIndex].floatValue = aValue.x;
			//shaderUniforms[aCtrlIndex].vec2Value = aValue;
		}
		void createVec3Uniform(const std::string& aName, int aCtrlIndex, vec3 aValue = vec3(0.0)) {
			shaderUniforms[aCtrlIndex].name = aName;
			shaderUniforms[aCtrlIndex].index = aCtrlIndex;
			shaderUniforms[aCtrlIndex].uniformType = GL_FLOAT_VEC3;
			//shaderUniforms[aCtrlIndex].isValid = true;
			shaderUniforms[aCtrlIndex].floatValue = aValue.x;
			//shaderUniforms[aCtrlIndex].vec3Value = aValue;
		}
		void createVec4Uniform(const std::string& aName, int aCtrlIndex, vec4 aValue = vec4(0.0)) {
			shaderUniforms[aCtrlIndex].name = aName;
			shaderUniforms[aCtrlIndex].index = aCtrlIndex;
			shaderUniforms[aCtrlIndex].uniformType = GL_FLOAT_VEC4;
			//shaderUniforms[aCtrlIndex].isValid = true;
			shaderUniforms[aCtrlIndex].floatValue = aValue.x;
			shaderUniforms[aCtrlIndex].vec4Value = aValue;
			if (aCtrlIndex < 300) mVec4Direct[aName] = aCtrlIndex;
		}
		void setIBarBeat() {
			shaderUniforms[IBARBEAT].floatValue = (shaderUniforms[IBAR].floatValue - shaderUniforms[IBARSTART].floatValue) * 4 + shaderUniforms[IBEAT].floatValue;
		}
		int									stringToIndex(const std::string& key);
		int									mErrorCode = 0;
		//float								mSavedBar = 0.0f;
		//float								mSavedBeat = 0.0f;
	};
};
