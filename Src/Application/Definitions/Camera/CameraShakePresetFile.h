#pragma once
#include <cstdint>
#include <unordered_map>

// 揺れ方の設定。JSONの1プリセット分(JSONのキー名はメンバー名と同じ)。
struct CameraShakeParams
{
	float traumaDecayPerSecond = 1.5f;                    // 外傷値の減衰(大きいほどすぐ収まる)
	float noiseFrequency = 12.0f;                         // 揺れの細かさ(大きいほど震える)
	Math::Vector3 posAmplitude{ 0.05f, 0.05f, 0.0f };     // trauma=1.0時の位置の最大振幅
	Math::Vector3 rotAmplitude{ 0.1f, 0.1f, 0.15f };      // trauma=1.0時の回転の最大振幅(ラジアン)
};

// camera_shake_presets.json全体のデータ。キーはプリセット名のハッシュ(CameraShakeId)。
struct CameraShakePresetFile
{
	std::unordered_map<uint32_t, CameraShakeParams> Presets;

	// 未登録のIDは"default"、それも無ければ組み込みの既定値を返す。
	const CameraShakeParams& GetOrDefault(uint32_t id) const;
};
