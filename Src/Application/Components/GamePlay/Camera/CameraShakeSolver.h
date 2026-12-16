#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include "CameraTypes.h"
#include "Application/Definitions/Camera/CameraShakePresetFile.h"
#include "Application/Core/Math/PerlinNoise.h"

// ============================================================
// カメラシェイクの計算。コンポーネントではなく、CameraComponentが所有する部品。
//
// 揺れ方(プリセットID)ごとにインスタンス(trauma+時間)を持つ。
//   ・同じIDへの加算は新規登録せず、traumaへ足す(上限1)。
//   ・traumaが0以下になったインスタンスは削除する。
//   ・全インスタンスの揺れを合算し(軸ごとに上限あり)、最終姿勢にだけ載せる。
//     揺れはカメラのローカル軸で与える。Transformへは掛け戻さない。
// ノイズはPerlinNoise::Shared()のfbm(軸・インスタンスごとにY座標をずらして無相関化)。
// ============================================================
class CameraShakeSolver {
public:
	void SetPresets(CameraShakePresetFile presets) { presets_ = std::move(presets); }

	// 目安: 0.3(小さい被弾) 〜1.0(大技のヒット/大爆発)
	void AddTrauma(uint32_t presetId, float amount) {
		for (Instance& instance : instances_) {
			if (instance.presetId != presetId) continue;
			instance.trauma = std::clamp(instance.trauma + amount, 0.0f, 1.0f);
			return;
		}

		const float trauma = std::clamp(amount, 0.0f, 1.0f);
		if (trauma <= 0.0f) return;

		Instance instance;
		instance.presetId = presetId;
		instance.params = presets_.GetOrDefault(presetId);
		instance.trauma = trauma;
		instance.seed = nextSeed_;
		nextSeed_ = (nextSeed_ + 1) % kSeedCount;
		instances_.push_back(instance);
	}

	// 登録中のうち最大のtrauma(揺れていなければ0)
	float GetTrauma() const {
		float maxTrauma = 0.0f;
		for (const Instance& instance : instances_) maxTrauma = std::max(maxTrauma, instance.trauma);
		return maxTrauma;
	}

	// 揺れを計算してposeに載せる。
	// weight: 0..1。イベントカメラ中などで揺れを弱める/止めるときに使う。
	// weightが0でもtraumaの減衰は進める。
	void Apply(CameraPose& pose, float deltaTime, float weight = 1.0f) {
		Advance(deltaTime);
		if (weight <= 0.0f || instances_.empty()) return;

		pose.position += Math::Vector3::Transform(posOffset_, pose.rotation) * weight;

		const Math::Quaternion rotation = Math::Quaternion::CreateFromYawPitchRoll(rotEuler_.x, rotEuler_.y, rotEuler_.z);
		const Math::Quaternion offset = (weight >= 1.0f)
			? rotation
			: Math::Quaternion::Slerp(Math::Quaternion::Identity, rotation, weight);
		pose.rotation = offset * pose.rotation; // ローカル軸で回す
	}

private:
	struct Instance {
		uint32_t presetId = 0;
		CameraShakeParams params;
		float trauma = 0.0f;
		float time = 0.0f;
		int seed = 0; // ノイズの無相関化用
	};

	void Advance(float deltaTime) {
		posOffset_ = Math::Vector3::Zero;
		rotEuler_ = Math::Vector3::Zero;
		Math::Vector3 posLimit = Math::Vector3::Zero;
		Math::Vector3 rotLimit = Math::Vector3::Zero;

		// 末尾から回し、swap-eraseで削除する
		for (size_t i = instances_.size(); i-- > 0;) {
			Instance& instance = instances_[i];
			instance.time += deltaTime;
			instance.trauma -= instance.params.traumaDecayPerSecond * deltaTime;

			if (instance.trauma <= 0.0f) {
				instance = instances_.back();
				instances_.pop_back();
				continue;
			}

			const CameraShakeParams& p = instance.params;
			const float shakePower = instance.trauma * instance.trauma;

			posOffset_ += Math::Vector3(
				SampleNoise(0, instance) * p.posAmplitude.x,
				SampleNoise(1, instance) * p.posAmplitude.y,
				SampleNoise(2, instance) * p.posAmplitude.z) * shakePower;

			rotEuler_ += Math::Vector3(
				SampleNoise(3, instance) * p.rotAmplitude.x,
				SampleNoise(4, instance) * p.rotAmplitude.y,
				SampleNoise(5, instance) * p.rotAmplitude.z) * shakePower;

			posLimit = Math::Vector3::Max(posLimit, p.posAmplitude);
			rotLimit = Math::Vector3::Max(rotLimit, p.rotAmplitude);
		}

		// 重なっても、単体の最大振幅を超えないようにする
		posLimit *= kNoiseGain;
		rotLimit *= kNoiseGain;
		posOffset_.Clamp(-posLimit, posLimit);
		rotEuler_.Clamp(-rotLimit, rotLimit);
	}

	// X=時間、Y=軸+インスタンスごとのオフセットで2D fbmを引く。小数オフセットは格子点(値0)を避けるため。
	float SampleNoise(int axis, const Instance& instance) const {
		const Math::Vector2 pos(instance.time * instance.params.noiseFrequency,
			axis * 31.7f + instance.seed * kSeedStride);
		return PerlinNoise::Shared().fbm(pos, 2) * kNoiseGain;
	}

	static constexpr float kNoiseGain = 1.6f;    // Perlinは±1に届きにくいため振幅を補正
	static constexpr float kSeedStride = 53.618f;
	static constexpr int kSeedCount = 256;

	CameraShakePresetFile presets_;
	std::vector<Instance> instances_;
	int nextSeed_ = 0;

	Math::Vector3 posOffset_{};
	Math::Vector3 rotEuler_{}; // yaw/pitch/roll(ラジアン)。合算後に1回だけクォータニオンへ変換する
};
