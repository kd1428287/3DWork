#include "EnemyJudge.h"
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace
{
	// poolからpredを満たす技を重み付き抽選する。該当なしならnullptr。
	template <typename Predicate, typename Rand>
	const EnemyAttackDefinition* WeightedPick(const std::vector<EnemyAttackDefinition>& pool, Predicate pred, Rand rand01)
	{
		float totalWeight = 0.0f;
		for (const auto& atk : pool) {
			if (pred(atk)) totalWeight += atk.weight;
		}
		if (totalWeight <= 0.0f) return nullptr;

		float roll = rand01() * totalWeight;
		for (const auto& atk : pool) {
			if (!pred(atk)) continue;
			roll -= atk.weight;
			if (roll <= 0.0f) return &atk;
		}

		// 浮動小数の誤差で抜けた場合は最初の候補を返す
		for (const auto& atk : pool) {
			if (pred(atk)) return &atk;
		}
		return nullptr;
	}

	// 直前の技(exclude)を除いて抽選する。除くと候補が無くなる場合は除外しない。
	template <typename Rand>
	const EnemyAttackDefinition* ChooseFrom(const std::vector<EnemyAttackDefinition>& pool, float dist,
		const EnemyAttackDefinition* exclude, Rand rand01)
	{
		auto inRange = [dist](const EnemyAttackDefinition& atk) {
			return atk.isEntry && dist >= atk.minRange && dist <= atk.maxRange;
			};

		const EnemyAttackDefinition* picked = WeightedPick(pool,
			[&](const EnemyAttackDefinition& atk) { return inRange(atk) && &atk != exclude; }, rand01);
		return picked != nullptr ? picked : WeightedPick(pool, inRange, rand01);
	}

	// 間合い内に入っている技が1つでもあるか
	bool IsInAnyRange(const std::vector<EnemyAttackDefinition>& pool, float dist)
	{
		for (const auto& atk : pool) {
			if (dist >= atk.minRange && dist <= atk.maxRange) return true;
		}
		return false;
	}
}

EnemyJudge::EnemyJudge(const EnemyAIData& data, TreeFactory factory)
	: data_(data), factory_(std::move(factory))
{}

void EnemyJudge::BuildTree()
{
	root_ = factory_ ? factory_(this) : nullptr;
}

void EnemyJudge::Tick(IActionHost& host, const IJudgeSensors& sensors, float deltaTime)
{
	host_ = &host;

	if (attackCooldownTimer_ > 0.0f) {
		attackCooldownTimer_ = std::max(attackCooldownTimer_ - deltaTime, 0.0f);
	}
	blackboard_.SetBool(EnemyBlackboardKeys::IsAttackOnCooldown, attackCooldownTimer_ > 0.0f);

	Sense(sensors);
	blackboard_.SetBool(EnemyBlackboardKeys::IsAttackAllowed, sensors.IsActionPermitted(ActionKind::Attack));
	blackboard_.SetBool(EnemyBlackboardKeys::HasPendingReaction, sensors.PendingReaction() != nullptr);

	if (root_ != nullptr) root_->Tick(this, deltaTime);
}

void EnemyJudge::Sense(const IJudgeSensors& sensors)
{
	sensors_ = &sensors;
	selfPosition_ = sensors.SelfPosition();
	hasTargetPosition_ = sensors.TryGetTargetPosition(targetPosition_);

	if (!hasTargetPosition_) {
		blackboard_.SetBool(EnemyBlackboardKeys::HasTarget, false);
		blackboard_.SetFloat(EnemyBlackboardKeys::DistanceToTarget, FLT_MAX);
	}
	else {
		const float distSq = (targetPosition_ - selfPosition_).LengthSquared();

		// ヒステリシス: 捕捉はdetectionRange、解除はloseTargetRangeで判定する
		const bool wasTracking = blackboard_.GetBoolOr(EnemyBlackboardKeys::HasTarget, false);
		const float range = wasTracking ? data_.loseTargetRange : data_.detectionRange;

		blackboard_.SetBool(EnemyBlackboardKeys::HasTarget, distSq <= range * range);
		blackboard_.SetFloat(EnemyBlackboardKeys::DistanceToTarget, std::sqrt(distSq));
	}

	blackboard_.SetBool(EnemyBlackboardKeys::IsTargetInAttackRange, IsTargetInAttackRange());
	blackboard_.SetBool(EnemyBlackboardKeys::IsTargetInGapCloserRange, IsTargetInGapCloserRange());
}

float EnemyJudge::Random01() const
{
	return sensors_ != nullptr ? sensors_->Random01() : 0.0f;
}

const ReactionRequest* EnemyJudge::PendingReaction() const
{
	return sensors_ != nullptr ? sensors_->PendingReaction() : nullptr;
}

// --- 索敵 -----------------------------------------------------------------
bool EnemyJudge::HasTarget() const
{
	return blackboard_.GetBoolOr(EnemyBlackboardKeys::HasTarget, false);
}

float EnemyJudge::DistanceToTarget() const
{
	return blackboard_.GetFloatOr(EnemyBlackboardKeys::DistanceToTarget, FLT_MAX);
}

bool EnemyJudge::IsTargetInAttackRange() const
{
	return HasTarget() && IsInAnyRange(data_.attacks, DistanceToTarget());
}

bool EnemyJudge::IsTargetInGapCloserRange() const
{
	return HasTarget() && IsInAnyRange(data_.gapCloserAttacks, DistanceToTarget());
}

bool EnemyJudge::IsAttackOnCooldown() const
{
	return blackboard_.GetBoolOr(EnemyBlackboardKeys::IsAttackOnCooldown, false);
}

Math::Vector3 EnemyJudge::GetTargetPositionOrSelf() const
{
	if (HasTarget() && hasTargetPosition_) return targetPosition_;
	return selfPosition_;
}

// --- 技選択 ---------------------------------------------------------------
const EnemyAttackDefinition* EnemyJudge::ChooseAttack() const
{
	if (!HasTarget()) return nullptr;
	lastAttack_ = ChooseFrom(data_.attacks, DistanceToTarget(), lastAttack_, [this] { return Random01(); });
	return lastAttack_;
}

const EnemyAttackDefinition* EnemyJudge::ChooseGapCloserAttack() const
{
	if (!HasTarget()) return nullptr;
	lastAttack_ = ChooseFrom(data_.gapCloserAttacks, DistanceToTarget(), lastAttack_, [this] { return Random01(); });
	return lastAttack_;
}

// 実行側がコンボ判定のタイミングで呼ぶ。距離は呼び出し時点の位置から求める。
std::string EnemyJudge::ResolveComboNext(const std::string& currentAttackId)
{
	const EnemyAttackDefinition* current = data_.FindAttack(currentAttackId);
	Math::Vector3 targetPos;
	if (current == nullptr || !HasTarget() || sensors_ == nullptr || !sensors_->TryGetTargetPosition(targetPos)) {
		return std::string();
	}
	const float dist = (targetPos - sensors_->SelfPosition()).Length();

	// priorityの小さい順に評価する
	std::vector<const EnemyComboLink*> links;
	links.reserve(current->comboLinks.size());
	for (const auto& link : current->comboLinks) links.push_back(&link);
	std::stable_sort(links.begin(), links.end(),
		[](const EnemyComboLink* a, const EnemyComboLink* b) { return a->priority < b->priority; });

	for (const EnemyComboLink* link : links) {
		if (dist < link->minRange || dist > link->maxRange) continue;
		if (link->chance < 1.0f && Random01() > link->chance) continue;
		if (data_.FindAttack(link->nextAttackId) != nullptr) {
			chainTailId_ = link->nextAttackId;
			return link->nextAttackId;
		}
	}
	return std::string();
}

// --- 攻撃クールダウン -----------------------------------------------------
// コンボ連鎖の最終段のintervalAfterを使う。負ならEnemyAIData::attackIntervalDuration。
void EnemyJudge::NotifyAttackCompleted()
{
	const EnemyAttackDefinition* last = data_.FindAttack(chainTailId_);
	const float interval = (last != nullptr) ? last->intervalAfter : -1.0f;
	attackCooldownTimer_ = (interval >= 0.0f) ? interval : data_.attackIntervalDuration;
}

// --- 巡回 -----------------------------------------------------------------
Math::Vector3 EnemyJudge::GetCurrentPatrolPoint() const
{
	if (data_.patrolPoints.empty()) return selfPosition_;
	return data_.patrolPoints[patrolIndex_ % data_.patrolPoints.size()];
}

void EnemyJudge::AdvanceToNextPatrolPoint()
{
	if (data_.patrolPoints.empty()) return;
	patrolIndex_ = (patrolIndex_ + 1) % data_.patrolPoints.size();
}
