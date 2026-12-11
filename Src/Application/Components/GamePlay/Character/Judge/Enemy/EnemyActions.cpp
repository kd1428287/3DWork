#include "EnemyActions.h"

namespace
{
	const MoveIntent kStop{ Math::Vector3::Zero, 0.0f, Gait::Idle };
}

// --- EnemyActionIdle ---
BTNodeStatus EnemyActionIdle::Tick(EnemyJudge* judge, float deltaTime)
{
	judge->Host().SetMoveIntent(kStop);

	if (judge->GetData().patrolPoints.empty()) {
		return BTNodeStatus::Running;
	}

	elapsed_ += deltaTime;
	if (elapsed_ >= judge->GetData().idleDuration) {
		elapsed_ = 0.0f;
		return BTNodeStatus::Success;
	}
	return BTNodeStatus::Running;
}

// --- EnemyActionPatrol ---
BTNodeStatus EnemyActionPatrol::Tick(EnemyJudge* judge, float /*deltaTime*/)
{
	if (judge->GetData().patrolPoints.empty()) return BTNodeStatus::Failure;

	Math::Vector3 toTarget = judge->GetCurrentPatrolPoint() - judge->GetPosition();
	toTarget.y = 0.0f;

	if (toTarget.LengthSquared() <= kArriveThreshold * kArriveThreshold) {
		judge->Host().SetMoveIntent(kStop);
		judge->AdvanceToNextPatrolPoint();
		return BTNodeStatus::Success;
	}

	toTarget.Normalize();
	judge->Host().SetMoveIntent({ toTarget, judge->GetData().patrolSpeed, Gait::Walk });
	return BTNodeStatus::Running;
}

// --- EnemyActionChase ---
BTNodeStatus EnemyActionChase::Tick(EnemyJudge* judge, float /*deltaTime*/)
{
	if (!judge->HasTarget()) return BTNodeStatus::Failure;

	Math::Vector3 toTarget = judge->GetTargetPositionOrSelf() - judge->GetPosition();
	toTarget.y = 0.0f;

	if (toTarget.LengthSquared() < 1e-6f) {
		judge->Host().SetMoveIntent(kStop);
		return BTNodeStatus::Running;
	}

	toTarget.Normalize();
	judge->Host().SetMoveIntent({ toTarget, judge->GetData().chaseSpeed, Gait::Run });
	return BTNodeStatus::Running;
}

// --- EnemyActionMaintainDistance ---
BTNodeStatus EnemyActionMaintainDistance::Tick(EnemyJudge* judge, float /*deltaTime*/)
{
	if (!judge->HasTarget()) return BTNodeStatus::Failure;

	Math::Vector3 toTarget = judge->GetTargetPositionOrSelf() - judge->GetPosition();
	toTarget.y = 0.0f;

	const float maintainDistance = judge->GetData().maintainDistance;
	if (toTarget.LengthSquared() <= maintainDistance * maintainDistance) {
		judge->Host().SetMoveIntent(kStop);
		return BTNodeStatus::Running;
	}

	toTarget.Normalize();
	judge->Host().SetMoveIntent({ toTarget, judge->GetData().chaseSpeed, Gait::Run });
	return BTNodeStatus::Running;
}
