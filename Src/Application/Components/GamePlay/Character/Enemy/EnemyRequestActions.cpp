
#include "EnemyRequestActions.h"

// --- EnemyAttackRequestAction ---
BTNodeStatus EnemyAttackRequestAction::Tick(EnemyJudge* judge, float /*deltaTime*/)
{
	lastJudge_ = judge;

	if (!ticket_.IsValid()) {
		const EnemyAttackSelection* picked = choose_(judge);
		if (picked == nullptr) return BTNodeStatus::Failure;

		ticket_ = judge->Host().Request(AttackRequest{ picked->id });
		if (!ticket_.IsValid()) return BTNodeStatus::Failure;
		judge->NotifyAttackRequested(picked->id);
	}

	const ActionResult result = judge->Host().Query(ticket_);
	if (result == ActionResult::Running) return BTNodeStatus::Running;

	ticket_ = ActionTicket();
	if (result != ActionResult::Completed) return BTNodeStatus::Failure;

	// やり切った時だけインターバルを開始する
	judge->NotifyAttackCompleted();
	return BTNodeStatus::Success;
}

void EnemyAttackRequestAction::Reset()
{
	if (ticket_.IsValid() && lastJudge_ != nullptr) lastJudge_->Host().Cancel(ticket_);
	ticket_ = ActionTicket();
}

// --- EnemyReactionRequestAction ---
BTNodeStatus EnemyReactionRequestAction::Tick(EnemyJudge* judge, float /*deltaTime*/)
{
	lastJudge_ = judge;
	const ReactionRequest* pending = judge->PendingReaction();

	// 別の反応へ差し替わっていたら、最初から要求し直す
	if (ticket_.IsValid() && pending != nullptr && pending->key != requestedKey_) {
		ticket_ = ActionTicket();
	}

	if (!ticket_.IsValid()) {
		if (pending == nullptr) return BTNodeStatus::Failure;

		requestedKey_ = pending->key;
		ticket_ = judge->Host().Request(*pending);
		if (!ticket_.IsValid()) return BTNodeStatus::Failure;
	}

	const ActionResult result = judge->Host().Query(ticket_);
	if (result == ActionResult::Running) return BTNodeStatus::Running;

	ticket_ = ActionTicket();
	return (result == ActionResult::Completed) ? BTNodeStatus::Success : BTNodeStatus::Failure;
}

// 中断時は要求を消費しない(保留はホストに残り、次回最初から再生し直す)。
void EnemyReactionRequestAction::Reset()
{
	if (ticket_.IsValid() && lastJudge_ != nullptr) lastJudge_->Host().Cancel(ticket_);
	ticket_ = ActionTicket();
}


