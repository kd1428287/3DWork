// EnemyStateReaction.cpp
#include "EnemyStateReaction.h"
#include "EnemyAIController.h"
#include "EnemyTrace.h"

void EnemyStateReaction::Enter(EnemyAIController* c)
{
	elapsed_ = 0.0f;
	duration_ = clip_->duration;

	c->StopMovement();
	c->PlayAnimation(*clip_);
}

void EnemyStateReaction::Update(EnemyAIController* c, float deltaTime)
{
	// 別の反応へ差し替わった。判断層が要求し直すまで進めない
	if (c->ReactionQueue().IsSupersededFor(key_)) return;
	Step(c, deltaTime);
}

void EnemyStateReaction::Step(EnemyAIController* c, float deltaTime)
{
	elapsed_ += deltaTime;
	if (elapsed_ < duration_) return;

	c->ReactionQueue().Consume(key_);
	c->ChangeStateToNone();	// 後始末はExit()で行う
}

void EnemyStateReaction::Exit(EnemyAIController* c)
{
	elapsed_ = 0.0f;

	// チケットの結果(自然終了=Completed、それ以外=Interrupted)
	const ActionResult result = c->LeaveResult();
	slot_.Finish(result);
	if (c->ShouldTraceLeave()) {
		EnemyTrace::Write(c, "RESULT reaction ticket=%u %s", slot_.id,
			result == ActionResult::Completed ? "Completed" : "Interrupted");
	}
}
