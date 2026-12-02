#pragma once
#include <array>
#include <vector>
#include "Framework/Utility/KdUtility.h"
#include "Application/Components/GamePlay/Character/Common/HitResolution.h"	// パスは配置に合わせて調整する

class EventBus;

// 発生した事実(Events::HitOccurred)から、SE/カメラシェイク/ヒットストップ/エフェクト/歪みを生成する。
// kind→チャンネル表で「何を出すか」を決める。パラメータは攻撃側データ(ReactionEventConfig)から取る。
class CombatFeedbackSystem
{
public:
	// シーンのバスを購読する。最初の被弾より前に呼ぶ
	void Init(EventBus& sceneBus);

private:
	enum class FeedbackKind { Hit, Block, Parry, Count };

	// チャンネル共通の入力。全て値
	struct FeedbackRequest
	{
		FeedbackKind kind = FeedbackKind::Hit;
		ReactionEventConfig config;
		CameraShakeProfile shake;
		Math::Vector3 pos, normal, incomingDir;		// 通常エフェクト/歪み用
		Math::Vector3 reflectPos, reflectNormal;	// 反射エフェクト用
		float hitStopDelay = 0.0f;
	};

	using Channel = void (CombatFeedbackSystem::*)(const FeedbackRequest&);

	void OnHit(const Events::HitOccurred& e);
	FeedbackRequest BuildRequest(const Events::HitOccurred& e) const;	// 設定の選択・パリィ上書きもここ
	void Play(const FeedbackRequest& q);

	void PlaySE(const FeedbackRequest& q);
	void ShakeCamera(const FeedbackRequest& q);
	void HitStop(const FeedbackRequest& q);
	void SpawnEffect(const FeedbackRequest& q);	// 反射/通常の分岐はここ
	void Distort(const FeedbackRequest& q);

	// kind → 実行するチャンネル(実行順は配列順)
	std::array<std::vector<Channel>, static_cast<size_t>(FeedbackKind::Count)> table_;

	EventBus* bus_ = nullptr;
	ScopedSubscriber hitSub_;
};
