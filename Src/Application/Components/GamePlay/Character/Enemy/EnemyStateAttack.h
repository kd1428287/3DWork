// EnemyStateAttack.h
#pragma once
#include <cstdint>
#include "IEnemyState.h"
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"
#include "Application/Components/GamePlay/Character/Judge/IComboPolicy.h"
#include "Application/Definitions/Character/Enemy/EnemyAIData.h"

// 攻撃(旧EnemyAttackExecutor)。Charge→Windup→Active→Recoveryの順に進め、
// コンボは判断層(IComboPolicy)へ問い合わせる。コンボの次の段はこのステートの中で続ける。
class EnemyStateAttack : public IEnemyState
{
public:
	void SetComboPolicy(IComboPolicy* policy) { comboPolicy_ = policy; }

	// 次のEnter()で始める技。遷移の前に呼ぶ。
	void Setup(const EnemyAttackDefinition& def) { next_ = &def; }
	// 遷移の後に呼ぶ。
	void BeginTicket(uint32_t ticketId) { slot_.Begin(ticketId); }

	void Enter(EnemyAIController* c) override;
	void Update(EnemyAIController* c, float deltaTime) override;
	void Exit(EnemyAIController* c) override;

	ActionKind Kind() const override { return ActionKind::Attack; }
	int PhaseIndex() const override { return static_cast<int>(phase_); }
	float Elapsed() const override { return elapsed_; }
	const ActionTicketSlot& Slot() const { return slot_; }

private:
	enum class Phase { NotStarted, Charge, Windup, Active, Recovery };

	void UpdateFacing(EnemyAIController& c) const;
	void FireSpawns(EnemyAIController& c, float previous, float current);
	void StartAttack(EnemyAIController& c, const EnemyAttackDefinition* def);
	void BeginWindup(EnemyAIController& c);
	bool TryChainCombo(EnemyAIController& c);
	void SetPhase(EnemyAIController& c, Phase phase);

	IComboPolicy* comboPolicy_ = nullptr;
	ActionTicketSlot slot_;
	const EnemyAttackDefinition* next_ = nullptr;

	Phase phase_ = Phase::NotStarted;
	float elapsed_ = 0.0f;
	float windupDuration_ = 0.0f;
	bool telegraphFired_ = false;
	bool comboChecked_ = false;
	const EnemyAttackDefinition* current_ = nullptr;
};
