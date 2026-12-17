#pragma once
#include <string>
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"

class EnemyAIController;

// 割り込み演出(被弾/大スタン/パリィされ/起き上がり/登場)の保留管理と再生。
// 旧StandardEnemyBehaviorのpending_と旧BTPendingReactionActionの実行部。
class EnemyReactionPlayer
{
public:
	explicit EnemyReactionPlayer(EnemyAIController& owner) : owner_(owner) {}

	// 要求を保留へ登録する。保留中でそちらの優先度が高ければ上書きしない。
	void Request(const std::string& oneShotAnimationKey, ReactionPriority priority);
	void ClearPending() { hasPending_ = false; }
	const ReactionRequest* Pending() const { return hasPending_ ? &pending_ : nullptr; }

	// 再生を始める(再生中なら最初からやり直す)。クリップが無ければfalse。
	bool Start(const ReactionRequest& request, float deltaTime, uint32_t ticketId);
	void Tick(float deltaTime);
	// 再生を止める。保留は消費しない。
	void Abort();

	bool IsPlaying() const { return playing_; }
	const ActionTicketSlot& Slot() const { return slot_; }
	float Elapsed() const { return elapsed_; }

private:
	void Advance(float deltaTime);

	EnemyAIController& owner_;
	ActionTicketSlot slot_;

	ReactionRequest pending_;
	bool hasPending_ = false;

	bool playing_ = false;
	std::string playingKey_;
	float elapsed_ = 0.0f;
	float duration_ = 0.0f;
};
