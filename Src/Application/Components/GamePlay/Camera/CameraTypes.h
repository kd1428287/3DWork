#pragma once
#include "CameraSmoothing.h"

// ============================================================
// カメラ姿勢まわりの値型。
//
// 【座標規約(既存コードの規約をそのまま踏襲)】
//   ・AimState::yaw/pitch は「カメラが見ている向き」の角度。
//       yaw   = atan2(view.x, view.z)
//       pitch = 正でカメラが高い位置から見下ろす(視線が下を向く)
//   ・カメラのTransform回転 = CreateFromYawPitchRoll(yaw, pitch, 0)
//   ・アンカー→カメラ位置(アーム)の向き = Transform(Vector3::Forward, 回転)
//   ・視線方向 = アームの逆 = Transform(Vector3::Backward, 回転)
//   ※ TransformComponent::GetForward()が返すのは「アーム方向(=視線の逆)」。
//     視線方向が欲しいときはViewDirectionFromRotation()を使うこと。
// ============================================================

// 視線の唯一の保持形式。
struct AimState {
	float yaw = 0.0f;
	float pitch = 0.0f;
};

// アンカーからカメラまでの「腕」を決めるパラメータ。
// ズーム/ロック/ボス引きなどは、すべてこの値の目標値を変えるだけで表現する。
struct ArmParams {
	float distance = 5.0f;      // アンカー→カメラの距離
	float anchorOffsetY = 0.0f; // アンカーの上下ずらし(負で下げる)
	float yawBias = 0.0f;       // 腕のyawの加算(視線ごと回る。被写体は画面の反対側へずれる)
	float shoulder = 0.0f;      // 肩越しの横ずらし(メートル)。正でカメラが右へ寄り、アンカーは画面の左に見える
	float lookAtBlend = 0.0f;   // 0=視線は腕と平行(アンカーが画面中心) / 1=注視点の方を向く(CameraFollowComponentが使う)
	float fov = 60.0f;          // 度
};

struct CameraPose {
	Math::Vector3    position = Math::Vector3::Zero;
	Math::Quaternion rotation = Math::Quaternion::Identity;
	float            fov = 60.0f; // 度

	static CameraPose Lerp(const CameraPose& a, const CameraPose& b, float t) {
		CameraPose r;
		r.position = Math::Vector3::Lerp(a.position, b.position, t);
		r.rotation = Math::Quaternion::Slerp(a.rotation, b.rotation, t);
		r.fov = CameraMath::Lerp(a.fov, b.fov, t);
		return r;
	}
};

// 回転から視線方向(カメラが実際に見ている向き)を得る。正規化はしない。
inline Math::Vector3 ViewDirectionFromRotation(const Math::Quaternion& rotation) {
	return Math::Vector3::Transform(Math::Vector3::Backward, rotation);
}

// 視線方向からAimStateを逆算する。
inline AimState AimFromViewDirection(const Math::Vector3& viewDirection) {
	const float len = viewDirection.Length();
	if (len <= 1e-6f) return AimState{};
	AimState aim;
	aim.yaw = std::atan2(viewDirection.x, viewDirection.z);
	aim.pitch = std::asin(std::clamp(-viewDirection.y / len, -1.0f, 1.0f));
	return aim;
}

// アンカーとAimStateとArmParamsから、カメラ姿勢を求める純粋関数(回転は腕と平行)。
// 注視点を向く補正(lookAtBlend)は、注視点を知っているCameraFollowComponent側で掛ける。
// 通常時もロック時も同じ式を使う(モードで変わるのはaimとparamsの値だけ)。
inline CameraPose EvaluateArm(const Math::Vector3& anchor, const AimState& aim, const ArmParams& params) {
	const Math::Quaternion rotation =
		Math::Quaternion::CreateFromYawPitchRoll(aim.yaw + params.yawBias, aim.pitch, 0.0f);
	const Math::Vector3 armDirection = Math::Vector3::Transform(Math::Vector3::Forward, rotation);
	const Math::Vector3 right = Math::Vector3::Transform(Math::Vector3::Right, rotation);
	const Math::Vector3 origin = anchor + Math::Vector3(0.0f, params.anchorOffsetY, 0.0f);

	CameraPose pose;
	pose.position = origin + armDirection * params.distance + right * params.shoulder;
	pose.rotation = rotation;
	pose.fov = params.fov;
	return pose;
}
