#include "EnemyStateReaction.h"
#include "EnemyReactionQueue.h"
#include "EnemyTrace.h"

void EnemyStateReaction::Enter(EnemyStateContext* c)
{
	elapsed_ = 0.0f;
	duration_ = clip_->duration;

	c->StopMovement();
	c->PlayAnimation(*clip_);
}

void EnemyStateReaction::Update(EnemyStateContext* c, float deltaTime)
{
	// 別の反応へ差し替わった。判断層が要求し直すまで進めない
	if (c->reactionQueue->IsSupersededFor(key_)) return;
	Step(c, deltaTime);
}

void EnemyStateReaction::Step(EnemyStateContext* c, float deltaTime)
{
	elapsed_ += deltaTime;
	if (elapsed_ < duration_) return;

	c->reactionQueue->Consume(key_);
	c->requester->ChangeStateToNone();	// 後始末はExit()で行う
}

void EnemyStateReaction::Exit(EnemyStateContext* c)
{
	elapsed_ = 0.0f;

	// チケットの結果(自然終了=Completed、それ以外=Interrupted)
	const ActionResult result = c->requester->LeaveResult();
	slot_.Finish(result);
	if (c->requester->ShouldTraceLeave()) {
		EnemyTrace::Write(c->traceKey, "RESULT reaction ticket=%u %s", slot_.id,
			result == ActionResult::Completed ? "Completed" : "Interrupted");
	}
}
