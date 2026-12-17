
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "Application/Components/GamePlay/Character/Judge/IJudge.h"
#include "Application/Components/GamePlay/Character/Judge/IComboPolicy.h"
#include "Application/Definitions/Character/Common/BehaviorTree/IBTNode.h"
#include "Application/Definitions/Character/Common/BehaviorTree/Blackboard.h"
#include "Application/Definitions/Character/Enemy/EnemyJudgeData.h"
#include "Application/Definitions/Character/Enemy/EnemyBlackboardKeys.h"

// 敵の判断層。索敵・技選択・クールダウン・巡回・BTの根を持つ。BTノードのTはこのクラス。
class EnemyJudge : public IJudge, public IComboPolicy
{
public:
	using TreeFactory = std::function<std::unique_ptr<IBTNode<EnemyJudge>>(EnemyJudge*)>;

	// dataは呼び出し側が寿命を保証する(読み取り専用)。
	EnemyJudge(const EnemyJudgeData& data, TreeFactory factory);

	void Tick(IActionHost& host, const IJudgeSensors& sensors, float deltaTime) override;
	std::string ResolveComboNext(const std::string& currentAttackId) override;

	// BTを作り直す(中断したノードの状態を引きずらないため)。
	void BuildTree();

	// --- BTノード向け ---
	IActionHost& Host() { return *host_; }
	const EnemyJudgeData& GetData() const { return data_; }
	Blackboard& GetBlackboard() { return blackboard_; }
	const Blackboard& GetBlackboard() const { return blackboard_; }
	const ReactionRequest* PendingReaction() const;

	Math::Vector3 GetPosition() const { return selfPosition_; }
	bool HasTarget() const;
	float DistanceToTarget() const;
	bool IsTargetInAttackRange() const;
	bool IsTargetInGapCloserRange() const;
	bool IsAttackOnCooldown() const;
	Math::Vector3 GetTargetPositionOrSelf() const;

	const EnemyAttackSelection* ChooseAttack() const;
	const EnemyAttackSelection* ChooseGapCloserAttack() const;

	// 攻撃要求の通知(コンボ連鎖の末尾を覚える)と、完了通知(クールダウン開始)。
	void NotifyAttackRequested(const std::string& attackId) { chainTailId_ = attackId; }
	void NotifyAttackCompleted();

	Math::Vector3 GetCurrentPatrolPoint() const;
	void AdvanceToNextPatrolPoint();

private:
	void Sense(const IJudgeSensors& sensors);
	float Random01() const;

	const EnemyJudgeData& data_;
	TreeFactory factory_;
	std::unique_ptr<IBTNode<EnemyJudge>> root_;
	Blackboard blackboard_;

	IActionHost* host_ = nullptr;
	const IJudgeSensors* sensors_ = nullptr;

	Math::Vector3 selfPosition_;
	Math::Vector3 targetPosition_;
	bool hasTargetPosition_ = false;

	float attackCooldownTimer_ = 0.0f;
	size_t patrolIndex_ = 0;
	std::string chainTailId_;

	// 直前に選んだ技(連続選択の回避用)。
	mutable const EnemyAttackSelection* lastAttack_ = nullptr;
};


