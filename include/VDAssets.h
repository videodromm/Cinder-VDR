#pragma once
// The app must start without the shared "assets" folder (2026-12-25): the shaders every session needs were loaded
// from it without a check (mixette.glsl first), and that exception closed the app at startup. ensure(), called by the
// first object the app creates (VDSettings), writes simple versions of the missing ones in
// <temp>/videodromm-no-assets/assets and adds that folder after the real one:
// - no assets folder at all: it becomes the assets folder (getAssetPath("")), so mix.json, session.json, the
//   thumbnails... go there, not in the folder the app was started from;
// - a file missing from the real folder (half synced): only that file comes from it. Load these files with loadAsset(),
//   not getAssetPath("") / name.
// Header only, so no project file needs a new .cpp.
#if defined( _WIN32 ) && ! defined( WIN32_LEAN_AND_MEAN )
// before the first Windows header (cinder/app/App.h), see VDLog.h
#define WIN32_LEAN_AND_MEAN
#endif
#include "cinder/app/App.h"
#include "cinder/Filesystem.h"
#include "cinder/Log.h"
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace videodromm
{
	namespace assets
	{
		//! what's missing, for the UI: empty when all is there
		inline std::string& message() {
			static std::string sMessage;
			return sMessage;
		}

		//! name, content: enough to mix and show the fbos, without the effects
		inline std::vector<std::pair<std::string, std::string>> builtIn() {
			std::string channels, weights, sum;
			for (int i = 0; i < 9; i++) {
				const std::string n = std::to_string(i);
				channels += "uniform sampler2D iChannel" + n + ";\n";
				weights += "uniform float iWeight" + n + ";\n";
				sum += "	c += texture(iChannel" + n + ", uv).xyz * iWeight" + n + ";\n";
			}
			const std::string mixette = "#version 150\nuniform vec3 iResolution;\n" + channels + weights +
				"out vec4 fragColor;\nvoid main() {\n	vec2 uv = gl_FragCoord.xy / iResolution.xy;\n	vec3 c = vec3(0.0);\n" + sum +
				"	fragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n}\n";
			// post.glsl and fx.glsl: the picture as it is
			const std::string copy = "#version 150\nuniform vec3 iResolution;\nuniform sampler2D iChannel0;\nuniform float iFlipV;\n"
				"out vec4 fragColor;\nvoid main() {\n	vec2 uv = gl_FragCoord.xy / iResolution.xy;\n"
				"	if (iFlipV == 0.0) uv.y = 1.0 - uv.y;\n	fragColor = vec4(texture(iChannel0, uv).xyz, 1.0);\n}\n";
			// shadertoy.vd: the header added to every fbo shader, its main uniforms
			std::string header = "#version 150\nuniform vec2 RENDERSIZE;\nuniform float TIME;\nuniform float iTime;\nuniform vec3 iResolution;\n"
				"uniform vec4 iMouse;\nuniform vec4 iDate;\nuniform vec3 iBackgroundColor;\nuniform vec3 iColor;\nuniform vec3 spectrum;\n"
				"uniform int iSteps;\nuniform int iInvert;\nuniform bool iFlipH;\nuniform bool iFlipV;\nuniform bool iToggle;\nuniform bool iDebug;\n"
				"uniform vec2 iRenderXY;\nuniform sampler2D inputImage;\n";
			for (int i = 0; i < 16; i++) {
				const std::string n = std::to_string(i);
				header += "uniform sampler2D iChannel" + n + ";\nuniform float iWeight" + n + ";\nuniform float iSpeed" + n + ";\n";
			}
			for (const char* name : { "iRatio", "iEffect", "iRenderXYX", "iRenderXYY", "iZoom", "iCrossfade", "iAlpha", "iFreq0", "iFreq1", "iFreq2",
				"iFreq3", "iFps", "iBarBeat", "iExposure", "iBeat", "iBpm", "iBar", "iTimeFactor", "iRotationSpeed", "iPixelX", "iPixelY", "iFactor",
				"iPar0", "iPar1", "iPar2", "iPar3", "iPar4", "iPar5" }) header += std::string("uniform float ") + name + ";\n";
			header += "out vec4 fragColor;\n#define IMG_NORM_PIXEL texture\n#define fragCoord gl_FragCoord\n";
			return {
				{ "mixette.glsl", mixette },
				{ "post.glsl", copy },
				{ "fx.glsl", copy },
				{ "shadertoy.vd", header },
				{ "video_texture.vs.glsl", "#version 330 core\nuniform mat4 ciModelViewProjection;\nin vec4 ciPosition;\nin vec2 ciTexCoord0;\n"
					"out VertexData { vec2 texcoord0; } vVertex;\n"
					"void main() { vVertex.texcoord0 = ciTexCoord0; gl_Position = ciModelViewProjection * ciPosition; }\n" },
				{ "video_texture.fs.glsl", "#version 330 core\nuniform sampler2DRect uSampler;\nuniform vec2 uVideoSize;\n"
					"in VertexData { vec2 texcoord0; } vVertex;\nout vec4 oFragColor;\n"
					"void main() { oFragColor = texture( uSampler, vVertex.texcoord0 * uVideoSize ); }\n" },
			};
		}

		//! before anything reads the assets folder; does nothing when it's complete, or the second time
		inline void ensure() {
			static bool sDone = false;
			if (sDone) return;
			sDone = true;
			try {
				const bool found = !ci::app::getAssetPath("").empty();
				std::string missing;
				ci::fs::path dir;
				for (const auto& file : builtIn()) {
					if (!ci::app::getAssetPath(file.first).empty()) continue;
					if (dir.empty()) {
						dir = ci::fs::temp_directory_path() / "videodromm-no-assets" / "assets";
						ci::fs::create_directories(dir);
					}
					std::ofstream((dir / file.first).string(), std::ios::binary) << file.second;
					missing += (missing.empty() ? "" : ", ") + file.first;
				}
				if (dir.empty()) return;
				// after the loop: added earlier, it would hide what the real folder misses
				ci::app::addAssetDirectory(dir);
				message() = found ? "Missing in the assets folder: " + missing + " (simple built-in versions used)"
					: "No assets folder: no tracks, built-in shaders only (looked in the folders above " + ci::app::getAppPath().string() + ")";
				CI_LOG_W(message());
			}
			catch (const std::exception& ex) {
				message() = "assets folder missing, no replacement could be written";
				CI_LOG_E(message() << ": " << ex.what());
			}
		}
	}
}
