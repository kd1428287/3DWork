#include "EnemyReactionPlayer.h"
#include "EnemyAIController.h"
#include "EnemyTrace.h"

void EnemyReactionPlayer::Request(const std::string& oneShotAnimationKey, ReactionPriority priority)
{
	// 演出が定義されていない敵種は要求自体を捨てる
	if (owner_.GetData().oneShotAnimations.count(oneShotAnimationKey) == 0) return;

	// 攻撃のWindup/Active中は通常被弾で怯まない(大スタン・パリィされは通す)
	if (priority == ReactionPriority::HitReaction && owner_.IsAttackCommitted()) return;

	const int value = static_cast<int>(priority);
	if (!hasPending_ || value < pending_.priority) {
		pending_ = { oneShotAnimationKey, value };
		hasPending_ = true;
	}
}

bool EnemyReactionPlayer::Start(const ReactionRequest& request, float deltaTime, uint32_t ticketId)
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

	Advance(deltaTime);
	return true;
}

void EnemyReactionPlayer::Tick(float deltaTime)
{
	if (!playing_) return;
	// 別の反応へ差し替わった。判断層が要求し直すまで進めない
	if (hasPending_ && pending_.key != playingKey_) return;
	Advance(deltaTime);
}

void EnemyReactionPlayer::Advance(float deltaTime)
{
	elapsed_ += deltaTime;
	if (elapsed_ < duration_) return;

	playing_ = false;
	if (hasPending_ && pending_.key == playingKey_) hasPending_ = false;
	slot_.Finish(ActionResult::Completed);
	EnemyTrace::Write(&owner_, "RESULT reaction ticket=%u Completed", slot_.id);
}

void EnemyReactionPlayer::Abort()
{
	if (!playing_) return;
	playing_ = false;
	elapsed_ = 0.0f;
	slot_.Finish(ActionResult::Interrupted);
	EnemyTrace::Write(&owner_, "RESULT reaction ticket=%u Interrupted", slot_.id);
}
