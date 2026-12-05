#pragma once
#include "CharacterDefinitionCommon.h" // MotionClipData

// 致命開始時のプレイヤーの配置。敵のローカル空間で表す(前方は-Z)。
struct FatalityPlacement
{
	Math::Vector3 localOffset = Math::Vector3(0.0f, 0.0f, -1.5f);
	// 敵の向きに対するプレイヤーの向き(ラジアン)。向き合いはπ。
	float relativeYaw = static_cast<float>(M_PI);
};

// 致命1組分のデータ。敵側のデータとして持つ(素材が敵ごとのペアのため)。
// 被致命クリップは敵のoneShotAnimations["Fatalized"]を使い、その長さを同期の基準にする。
struct FatalityData
{
	MotionClipData playerClip;
	FatalityPlacement placement;

	float maxDistance = 2.5f;	// 成立する最大距離(水平)
	float halfAngle = static_cast<float>(M_PI) / 3.0f;	// 敵の前方からの許容角
	float alignDuration = 0.2f;	// 位置合わせにかける秒数
	float turnToTargetSeconds = 0.15f;	// 崩れに入ってからプレイヤーへ正対し終えるまでの秒数(0なら正対しない)
	bool holdPoseOnDeath = true;	// 致命で倒した時、被致命クリップの最終ポーズを保持する(falseなら通常の死亡演出)

	// プレイヤーが敵の前方の範囲内にいるか。
	bool IsInRange(const Math::Vector3& enemyPos, const Math::Quaternion& enemyRot,
		const Math::Vector3& playerPos) const
	{
		Math::Vector3 toPlayer = playerPos - enemyPos;
		toPlayer.y = 0.0f;
		const float distSq = toPlayer.LengthSquared();
		if (distSq > maxDistance * maxDistance) return false;
		if (distSq < 1e-6f) return true;

		Math::Vector3 forward = Math::Vector3::Transform(Math::Vector3::Forward, enemyRot);
		forward.y = 0.0f;
		if (forward.LengthSquared() < 1e-6f) return true;

		forward.Normalize();
		toPlayer.Normalize();
		return forward.Dot(toPlayer) >= std::cos(halfAngle);
	}
};
