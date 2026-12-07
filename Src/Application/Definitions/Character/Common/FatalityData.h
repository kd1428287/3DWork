#pragma once
#include <string>
#include <vector>
#include "nlohmann/json.hpp"
#include "CharacterDefinitionCommon.h" // MotionClipData

// 致命開始時のプレイヤーの配置。敵のローカル空間で表す(前方は-Z)。
struct FatalityPlacement
{
	Math::Vector3 localOffset = Math::Vector3(0.0f, 0.0f, -1.5f);
	// 敵の向きに対するプレイヤーの向き(ラジアン)。向き合いはπ。
	float relativeYaw = static_cast<float>(M_PI);
};

// 演出の基準にするオブジェクト。
enum class FatalityCueAnchor { Victim, Player };

// 致命の再生中に出す演出1件。再生位置(phase)を通過した瞬間に発火する。
struct FatalityCue
{
	float phase = 0.0f;	// 再生位置(0〜1)。長さは敵の被致命クリップ基準
	FatalityCueAnchor anchor = FatalityCueAnchor::Victim;
	std::string bone;	// 空ならオブジェクト原点。指定するとアニメに追従する
	Math::Vector3 offset = Math::Vector3::Zero;				// 基準(ボーン)ローカル
	Math::Vector3 direction = Math::Vector3(0.0f, 1.0f, 0.0f);	// 基準(ボーン)ローカル
	nlohmann::json actions = nlohmann::json::array();	// FeedbackActionと同じ書式の配列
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

	// 致命の再生中に出す演出(エフェクト/SE/カメラシェイク等)
	std::vector<FatalityCue> cues;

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
