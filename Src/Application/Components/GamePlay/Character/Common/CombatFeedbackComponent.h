#pragma once
#include <array>
#include <string>
#include <vector>
#include "nlohmann/json.hpp"
#include "FeedbackAction.h"
#include "HitResolution.h"

#include "Framework/Utility/KdUtility.h"

// 被弾側が持つ演出の再生役。自分のバスのEvents::HitOccurredを購読し、結果(Hit/Block/Parry)に応じた演出を再生する。
// 再生するもの: [Hitのみ]攻撃側のhitFeedback + 自分のトリガー別アクション。種類ごとの規則(重ねる/後勝ち)で合成し、固定順で実行する。
class CombatFeedbackComponent : public ComponentBase
{
public:
	explicit CombatFeedbackComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override;

	// Prefabのparams.actions(各要素は { trigger, type, 種類ごとの項目 })から組み立てる
	void SetActions(const std::vector<nlohmann::json>& defs);

private:
	void OnHit(const Events::HitOccurred& e);

	// 攻撃側のhitFeedback(JSON配列)から生成する。不明な種類は無視する
	void AppendFromJson(const nlohmann::json& list, std::vector<FeedbackActionPtr>& out) const;

	// 後勝ちの種類は先行分を捨て、固定順に並べる
	static void Resolve(std::vector<FeedbackActionPtr>& actions);

	std::array<std::vector<FeedbackActionPtr>, static_cast<size_t>(FeedbackTrigger::Count)> reactions_;
	ScopedSubscriber hitSub_;
	mutable std::vector<std::string> warnedTypes_;	// 不明な種類を知らせ済みか
};
