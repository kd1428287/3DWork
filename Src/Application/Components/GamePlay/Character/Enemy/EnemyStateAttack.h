#pragma once
#include <cstdint>
#include "IEnemyState.h"
#include "Application/Components/GamePlay/Character/Common/AttackTimeline.h"
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"
#include "Application/Components/GamePlay/Character/Judge/IComboPolicy.h"
#include "Application/Definitions/Character/Enemy/EnemyCombatBehaviorDefinition.h"

// 攻撃。進行はAttackTimeline(Player共通)に任せ、局面ごとの処理(予告・生成・向き・コンボ)をここで行う。
// コンボは判断層(IComboPolicy)へ問い合わせ、次の段はこのステートの中で続ける。
class EnemyStateAttack : public IEnemyState
{
public:
	void SetComboPolicy(IComboPolicy* policy) { comboPolicy_ = policy; }

	// 次のEnter()で始める技。遷移の前に呼ぶ。
	void Setup(const EnemyAttackExecution& def) { next_ = &def; }
	// 遷移の後に呼ぶ。
	void BeginTicket(uint32_t ticketId) { slot_.Begin(ticketId); }

	void Enter(EnemyStateContext* c) override;
	void Update(EnemyStateContext* c, float deltaTime) override;
	void Exit(EnemyStateContext* c) override;

	CombatState GetDetailedState() const override { return ToCombatState(timeline_.GetPhase()); }
	int PhaseIndex() const override { return static_cast<int>(timeline_.GetPhase()); }
	float GetElapsed() const override { return timeline_.GetElapsed(); }
	// 敵の溜めも判断層からはAttackとして扱う(Chargeはプレイヤーの入力種別)。
	ActionKind Kind() const override { return ActionKind::Attack; }
	const ActionTicketSlot& Slot() const { return slot_; }

private:
	void UpdateFacing(EnemyStateContext& c) const;
	void FireSpawns(EnemyStateContext& c, float previous, float current);
	void StartAttack(EnemyStateContext& c, const EnemyAttackExecution* def);
	void BeginWindup(EnemyStateContext& c);
	bool TryChainCombo(EnemyStateContext& c, float elapsed);
	void TracePhase(EnemyStateContext& c, AttackPhase phase) const;

	IComboPolicy* comboPolicy_ = nullptr;
	ActionTicketSlot slot_;
	const EnemyAttackExecution* next_ = nullptr;

	AttackTimeline timeline_;
	bool telegraphFired_ = false;
	bool comboChecked_ = false;
	const EnemyAttackExecution* current_ = nullptr;
};
