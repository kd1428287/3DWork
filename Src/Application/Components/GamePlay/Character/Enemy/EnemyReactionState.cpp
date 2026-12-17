// EnemyReactionState.cpp
#include "EnemyReactionState.h"
#include "EnemyAIController.h"
#include "EnemyTrace.h"

bool EnemyReactionState::Enter(const ReactionRequest& request, uint32_t ticketId)
{
	const auto& table = owner_.GetData().oneShotAnimations;
	const auto it = table.find(request.key);
	if (it == table.end()) return false;

	if (slot_.IsRunning()) slot_.Finish(ActionResult::Interrupted);
	slot_.Begin(ticketId);

	const MotionClipData& clip = it->second;
	playing_ = true;
	playingKey_ = request.key;
	elapsed_ = 0.0f;
	duration_ = clip.duration;

	owner_.StopMovement();
	owner_.PlayAnimation(clip);
	return true;
}

bool EnemyReactionState::Tick(float deltaTime)
{
	if (!playing_) return false;

	elapsed_ += deltaTime;
	if (elapsed_ < duration_) return false;

	playing_ = false;
	slot_.Finish(ActionResult::Completed);
	EnemyTrace::Write(&owner_, "RESULT reaction ticket=%u Completed", slot_.id);
	return true;
}

void EnemyReactionState::Exit()
{
	if (!playing_) return;
	playing_ = false;
	elapsed_ = 0.0f;
	slot_.Finish(ActionResult::Interrupted);
	EnemyTrace::Write(&owner_, "RESULT reaction ticket=%u Interrupted", slot_.id);
}
