// EnemyReactionState.h
#pragma once
#include <string>
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"

class EnemyAIController;

// 割り込み演出(被弾/大スタン/パリィされ/起き上がり/登場)のワンショット再生。
// 保留と優先度はEnemyReactionQueue(ホスト側)が持ち、このクラスは知らない。
class EnemyReactionState
{
public:
	explicit EnemyReactionState(EnemyAIController& owner) : owner_(owner) {}

	// 再生を始める(再生中なら最初からやり直す)。クリップが無ければfalse。時間は進めない。
	bool Enter(const ReactionRequest& request, uint32_t ticketId);
	// 時間を進める。この呼び出しで完了したらtrue。
	bool Tick(float deltaTime);
	// 再生を止める(Interrupted)。
	void Exit();

	bool IsPlaying() const { return playing_; }
	// 直近に再生した反応のkey(完了後も保持する)。
	const std::string& Key() const { return playingKey_; }
	const ActionTicketSlot& Slot() const { return slot_; }
	float Elapsed() const { return elapsed_; }

private:
	EnemyAIController& owner_;
	ActionTicketSlot slot_;

	bool playing_ = false;
	std::string playingKey_;
	float elapsed_ = 0.0f;
	float duration_ = 0.0f;
};
