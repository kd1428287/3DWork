#pragma once
#include "CameraTypes.h"

// ============================================================
// マウス移動量を視線(AimState)へ積分する。
// AimStateの保持者はこのコンポーネント(Orbitが無い構成ではFollow側が代行)。
//
// ロック中はCameraFollowComponentがSetInputSuppressed(true)を立て、
// 入力による視点操作を無効にする(視点はロック対象へ自動で向く)。
// 既存API(GetYaw/GetPitch/SetYawPitch/GetOrbitRotation等)は互換のまま残している。
// ============================================================
class CameraOrbitComponent : public ComponentBase {
public:
	explicit CameraOrbitComponent(GameObject* owner) : ComponentBase(owner) {}

	// 外部からマウス移動量を注入する。
	void SetLookDelta(const Math::Vector2& delta) { lookDelta_ = delta; }

	void Update(float /*deltaTime*/) override {
		if (inputSuppressed_) {
			lookDelta_ = Math::Vector2::Zero;
			return;
		}

		aim_.yaw += lookDelta_.x * sensitivity_;
		aim_.pitch += lookDelta_.y * sensitivity_ * (invertPitch_ ? -1.0f : 1.0f);

		// 真上/真下を通り越して反転しないようクランプする
		aim_.pitch = std::clamp(aim_.pitch, minPitch_, maxPitch_);

		lookDelta_ = Math::Vector2::Zero;
	}

	// 現在の軌道角度を、回転のQuaternionとして返す。
	Math::Quaternion GetOrbitRotation() const {
		return Math::Quaternion::CreateFromYawPitchRoll(aim_.yaw, aim_.pitch, 0.0f);
	}

	// ピクセル移動量→ラジアンへの変換係数。値が大きいほど感度が高い。
	void SetSensitivity(float sensitivity) { sensitivity_ = sensitivity; }

	// 見上げ/見下ろしの限界(ラジアン)
	void SetPitchLimits(float minPitch, float maxPitch) {
		minPitch_ = minPitch;
		maxPitch_ = maxPitch;
	}

	// マウスを上に動かした時に見上げる/見下ろすの向きを反転したい場合
	void SetInvertPitch(bool invert) { invertPitch_ = invert; }

	float GetYaw() const { return aim_.yaw; }
	float GetPitch() const { return aim_.pitch; }
	const AimState& GetAim() const { return aim_; }

	// カットシーン/ロック追従等でカメラの向きを強制的に合わせたい場合に使う。
	// yawは-PI..PIへ正規化する(角度が積み上がって精度が落ちるのを防ぐ)。
	void SetYawPitch(float yaw, float pitch) {
		aim_.yaw = std::remainder(yaw, CameraMath::kTwoPi);
		aim_.pitch = std::clamp(pitch, minPitch_, maxPitch_);
	}
	void SetAim(const AimState& aim) { SetYawPitch(aim.yaw, aim.pitch); }

	// trueの間は入力による視点操作を受け付けない(ロック中など)。
	void SetInputSuppressed(bool suppressed) { inputSuppressed_ = suppressed; }
	bool IsInputSuppressed() const { return inputSuppressed_; }

private:
	Math::Vector2 lookDelta_ = Math::Vector2::Zero;

	AimState aim_;
	float sensitivity_ = 0.0025f;

	float minPitch_ = -1.2f; // 約-69度
	float maxPitch_ = 1.2f;  // 約+69度
	bool invertPitch_ = true;
	bool inputSuppressed_ = false;
};
