#pragma once
#include "CameraTypes.h"
#include "Application/Core/Math/PerlinNoise.h"

// シェイクの設定。既定値は、旧CameraComponent/旧CameraFactoryの値。
struct CameraShakeParams
{
	float traumaDecayPerSecond = 1.5f;                    // 外傷値の減衰(大きいほどすぐ収まる)
	float noiseFrequency = 12.0f;                         // 揺れの細かさ(大きいほど震える)
	Math::Vector3 posAmplitude{ 0.05f, 0.05f, 0.0f };     // trauma=1.0時の位置の最大振幅
	Math::Vector3 rotAmplitude{ 0.1f, 0.1f, 0.15f };      // trauma=1.0時の回転の最大振幅(ラジアン)
};

// ============================================================
// カメラシェイクの計算。コンポーネントではなく、CameraComponentが所有する部品。
// ノイズはPerlinNoise::Shared()のfbmを使う(軸ごとにY座標をずらして無相関化)。
//
// Apply()は最終姿勢(CameraPose)にだけ揺れを載せる。Transformの現在値へ
// 掛け戻さないので、回転が累積して戻らない問題は起きない。揺れはカメラのローカル軸で与える。
//
// 旧CameraShakeComponentからの変更点:
//   ・traumaが0の間は、ノイズ(fbm 6回)を計算しない。
//     旧コードは揺れていなくても毎フレーム計算して、結果を捨てていた。
// ============================================================
class CameraShakeSolver {
public:
	void SetParams(const CameraShakeParams& params) { params_ = params; }
	const CameraShakeParams& GetParams() const { return params_; }

	// 目安: 0.3(小さい被弾) 〜1.0(大技のヒット/大爆発)
	void AddTrauma(float amount) {
		trauma_ = std::clamp(trauma_ + amount, 0.0f, 1.0f);
	}

	float GetTrauma() const { return trauma_; }

	// 揺れを計算してposeに載せる。
	// weight: 0..1。イベントカメラ中などで揺れを弱める/止めるときに使う。
	// weightが0でもtraumaの減衰は進める。
	void Apply(CameraPose& pose, float deltaTime, float weight = 1.0f) {
		Advance(deltaTime);
		if (weight <= 0.0f || trauma_ <= 0.0f) return;

		pose.position += Math::Vector3::Transform(posOffset_, pose.rotation) * weight;

		const Math::Quaternion offset = (weight >= 1.0f)
			? rotOffset_
			: Math::Quaternion::Slerp(Math::Quaternion::Identity, rotOffset_, weight);
		pose.rotation = offset * pose.rotation; // ローカル軸で回す
	}

private:
	void Advance(float deltaTime) {
		time_ += deltaTime;
		trauma_ = std::max(0.0f, trauma_ - params_.traumaDecayPerSecond * deltaTime);

		if (trauma_ <= 0.0f) {
			posOffset_ = Math::Vector3::Zero;
			rotOffset_ = Math::Quaternion::Identity;
			return;
		}

		const float shakePower = trauma_ * trauma_;

		posOffset_ = Math::Vector3(
			SampleNoise(0, time_) * params_.posAmplitude.x,
			SampleNoise(1, time_) * params_.posAmplitude.y,
			SampleNoise(2, time_) * params_.posAmplitude.z) * shakePower;

		rotOffset_ = Math::Quaternion::CreateFromYawPitchRoll(
			SampleNoise(3, time_) * params_.rotAmplitude.x * shakePower,
			SampleNoise(4, time_) * params_.rotAmplitude.y * shakePower,
			SampleNoise(5, time_) * params_.rotAmplitude.z * shakePower);
	}

	// X=時間、Y=軸ごとのオフセットで2D fbmを引く。小数オフセットは格子点(値0)を避けるため。
	float SampleNoise(int axisSeed, float t) const {
		const Math::Vector2 pos(t * params_.noiseFrequency, axisSeed * 31.7f);
		return PerlinNoise::Shared().fbm(pos, 2) * kNoiseGain;
	}

	static constexpr float kNoiseGain = 1.6f; // Perlinは±1に届きにくいため振幅を補正

	CameraShakeParams params_;
	float time_ = 0.0f;
	float trauma_ = 0.0f;

	Math::Vector3 posOffset_{};
	Math::Quaternion rotOffset_ = Math::Quaternion::Identity;
};
