#include "Framework/KdFramework.h"

#include "CombatFeedbackComponent.h"
#include <algorithm>
#include <iostream>
#include "FeedbackActionRegistry.h"

namespace
{
	FeedbackTrigger TriggerOf(HitType type)
	{
		switch (type) {
		case HitType::Parry: return FeedbackTrigger::Parry;
		case HitType::Block: return FeedbackTrigger::Block;
		default:             return FeedbackTrigger::Hit;
		}
	}
}

void CombatFeedbackComponent::Awake()
{
	hitSub_ = GetOwner()->GetLocalEventBus().SubscribeScoped<Events::HitOccurred>(
		[this](const Events::HitOccurred& e) { OnHit(e); });
}

void CombatFeedbackComponent::SetActions(const std::vector<nlohmann::json>& defs)
{
	for (auto& list : reactions_) list.clear();

	for (const auto& def : defs) {
		FeedbackTrigger trigger = FeedbackTrigger::Hit;
		if (!def.is_object() || !TryParseFeedbackTrigger(def.value("trigger", std::string()), trigger)) {
			std::cerr << "[Feedback] triggerが不正なアクションを無視しました" << std::endl;
			continue;
		}

		const std::string type = def.value("type", std::string());
		FeedbackActionPtr action = FeedbackActionRegistry::Instance().Create(type, def);
		if (!action) {
			std::cerr << "[Feedback] 不明な種類のアクションを無視しました: " << type << std::endl;
			continue;
		}
		reactions_[static_cast<size_t>(trigger)].push_back(std::move(action));
	}
}

void CombatFeedbackComponent::OnHit(const Events::HitOccurred& e)
{
	// ハイパーアーマーで受けた被弾は、ダメージ処理はBlockでも、演出上は通常被弾(Hit)として扱う
	const bool asHit = (e.resolved.type == HitType::Hit) || e.resolved.armored;
	const FeedbackTrigger trigger = asHit ? FeedbackTrigger::Hit : TriggerOf(e.resolved.type);
	const auto& own = reactions_[static_cast<size_t>(trigger)];

	std::vector<FeedbackActionPtr> actions;

	// 攻撃側の演出は、当たった時(Hit)だけ。ブロック/パリィは被弾側のアクションだけを使う
	if (asHit && e.resolved.visual.hitFeedback.is_array()) {
		AppendFromJson(e.resolved.visual.hitFeedback, actions);
	}
	actions.insert(actions.end(), own.begin(), own.end());
	Resolve(actions);

	const FeedbackContext ctx{ e.resolved, GetOwner()->GetSceneEventBus(), *GetOwner()->GetContext()->eventBus };
	for (const FeedbackActionPtr& action : actions) {
		action->Play(ctx);
	}
}

void CombatFeedbackComponent::AppendFromJson(const nlohmann::json& list, std::vector<FeedbackActionPtr>& out) const
{
	for (const auto& item : list) {
		const auto it = item.is_object() ? item.find("type") : item.end();
		if (!item.is_object() || it == item.end() || !it->is_string()) continue;

		const std::string type = it->get<std::string>();
		FeedbackActionPtr action = FeedbackActionRegistry::Instance().Create(type, item);
		if (action) {
			out.push_back(std::move(action));
			continue;
		}

		// 不明な種類は、1種類につき1回だけ知らせる
		if (std::find(warnedTypes_.begin(), warnedTypes_.end(), type) == warnedTypes_.end()) {
			warnedTypes_.push_back(type);
			std::cerr << "[Feedback] 攻撃側のhitFeedbackに不明な種類があります: " << type << std::endl;
		}
	}
}

void CombatFeedbackComponent::Resolve(std::vector<FeedbackActionPtr>& actions)
{
	std::vector<FeedbackActionPtr> merged;
	for (const FeedbackActionPtr& action : actions) {
		if (action->Policy() == FeedbackPolicy::Replace) {
			const int order = action->Order();
			merged.erase(std::remove_if(merged.begin(), merged.end(),
				[order](const FeedbackActionPtr& a) { return a->Order() == order; }), merged.end());
		}
		merged.push_back(action);
	}

	std::stable_sort(merged.begin(), merged.end(),
		[](const FeedbackActionPtr& a, const FeedbackActionPtr& b) { return a->Order() < b->Order(); });
	actions = std::move(merged);
}
