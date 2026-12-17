#pragma once
#include <string>
#include "IEnemyState.h"
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"
#include "Application/Definitions/Character/Common/CharacterDefinitionCommon.h"	// MotionClipData

// 割り込み演出(被弾/大スタン/パリィされ/起き上がり/登場)のワンショット再生。
// 保留と優先度はEnemyReactionQueue(ホスト側)が持つ。
class EnemyStateReaction : public IEnemyState
{
public:
	// 次のEnter()で再生する反応。遷移の前に呼ぶ(clipは敵データ内の参照で、寿命は敵と同じ)。
	void Setup(const std::string& key, const MotionClipData& clip) { key_ = key; clip_ = &clip; }
	// 遷移の後に呼ぶ。
	void BeginTicket(uint32_t ticketId) { slot_.Begin(ticketId); }

	void Enter(EnemyStateContext* c) override;
	void Update(EnemyStateContext* c, float deltaTime) override;
	void Exit(EnemyStateContext* c) override;

	// 時間を進める。完了したら保留を消費してNoneへ戻る。
	void Step(EnemyStateContext* c, float deltaTime);

	CombatState GetDetailedState() const override { return CombatState::Reaction; }
	float GetElapsed() const override { return elapsed_; }
	const ActionTicketSlot& Slot() const { return slot_; }

private:
	ActionTicketSlot slot_;
	std::string key_;
	const MotionClipData* clip_ = nullptr;
	float elapsed_ = 0.0f;
	float duration_ = 0.0f;
};
