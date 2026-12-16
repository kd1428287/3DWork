#pragma once
#include <fstream>
#include <string>
#include <unordered_map>
#include <nlohmann/json.hpp>
#include "CameraShakeId.h"

// 揺れ方の設定。JSONの1プリセット分。
struct CameraShakeParams
{
	float traumaDecayPerSecond = 1.5f;                    // 外傷値の減衰(大きいほどすぐ収まる)
	float noiseFrequency = 12.0f;                         // 揺れの細かさ(大きいほど震える)
	Math::Vector3 posAmplitude{ 0.05f, 0.05f, 0.0f };     // trauma=1.0時の位置の最大振幅
	Math::Vector3 rotAmplitude{ 0.1f, 0.1f, 0.15f };      // trauma=1.0時の回転の最大振幅(ラジアン)
};

// ============================================================
// camera_shake_presets.jsonの内容。名前のハッシュ(CameraShakeId)をキーに持つ。
//
// {
//   "presets": {
//     "default":   { "decayPerSecond": 1.5, "frequency": 12, "posAmplitude": [0.05, 0.05, 0], "rotAmplitude": [0.1, 0.1, 0.15] },
//     "heavy_hit": { ... }
//   }
// }
// 省略した項目はCameraShakeParamsの既定値になる。
// ============================================================
class CameraShakePresets {
public:
	// 失敗時はfalseを返し、outは変更しない。
	static bool Load(const std::string& path, CameraShakePresets& out) {
		std::ifstream ifs(path);
		if (!ifs) return false;

		const nlohmann::json root = nlohmann::json::parse(ifs, nullptr, false);
		if (root.is_discarded() || !root.contains("presets") || !root["presets"].is_object()) return false;

		CameraShakePresets loaded;
		for (const auto& [name, json] : root["presets"].items()) {
			CameraShakeParams params;
			params.traumaDecayPerSecond = ReadFloat(json, "decayPerSecond", params.traumaDecayPerSecond);
			params.noiseFrequency = ReadFloat(json, "frequency", params.noiseFrequency);
			params.posAmplitude = ReadVec3(json, "posAmplitude", params.posAmplitude);
			params.rotAmplitude = ReadVec3(json, "rotAmplitude", params.rotAmplitude);
			loaded.presets_[CameraShakeId(name.c_str())] = params;
		}
		out = std::move(loaded);
		return true;
	}

	// 未登録のIDは"default"、それも無ければ組み込みの既定値を返す。
	const CameraShakeParams& Get(uint32_t id) const {
		auto it = presets_.find(id);
		if (it == presets_.end()) it = presets_.find(kDefaultShakePresetId);
		return (it != presets_.end()) ? it->second : fallback_;
	}

private:
	static float ReadFloat(const nlohmann::json& json, const char* key, float fallback) {
		const auto it = json.find(key);
		return (it != json.end() && it->is_number()) ? it->get<float>() : fallback;
	}

	static Math::Vector3 ReadVec3(const nlohmann::json& json, const char* key, const Math::Vector3& fallback) {
		const auto it = json.find(key);
		if (it == json.end() || !it->is_array() || it->size() < 3) return fallback;
		return Math::Vector3((*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>());
	}

	std::unordered_map<uint32_t, CameraShakeParams> presets_;
	CameraShakeParams fallback_;
};
