#pragma once
#include <cstdint>
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"
#include "Application/Components/GamePlay/Character/Judge/IComboPolicy.h"
#include "Application/Definitions/Character/Enemy/EnemyAIData.h"

class EnemyAIController;

// 攻撃の実行部(旧BTWeightedAttackAction)。過渡的な実装で、挙動は旧実装のまま。
// Charge→Windup→Active→Recoveryの順に進め、コンボは判断層(IComboPolicy)へ問い合わせる。
class EnemyAttackExecutor
{
public:
	explicit EnemyAttackExecutor(EnemyAIController& owner) : owner_(owner) {}

	void SetComboPolicy(IComboPolicy* policy) { comboPolicy_ = policy; }

	// 開始し、同フレーム分を1回進める(旧実装が開始Tickで経過を進めていたのと同じ)。
	void Start(const EnemyAttackDefinition& def, float deltaTime, uint32_t ticketId);
	void Tick(float deltaTime);
	// 実行中なら後始末をして中断する。
	void Abort();

	bool IsRunning() const { return phase_ != Phase::NotStarted; }
	const ActionTicketSlot& Slot() const { return slot_; }
	int PhaseIndex() const { return static_cast<int>(phase_); }
	float Elapsed() const { return elapsed_; }

private:
	enum class Phase { NotStarted, Charge, Windup, Active, Recovery };

	void Advance(float deltaTime);
	void UpdateFacing() const;
	void FireSpawns(float previous, float current);
	void StartAttack(const EnemyAttackDefinition* def);
	void BeginWindup();
	bool TryChainCombo();
	void SetPhase(Phase phase);
	// 完了・中断どちらでも通る後始末(旧Reset())。
	void Finish(ActionResult result);

	EnemyAIController& owner_;
	IComboPolicy* comboPolicy_ = nullptr;
	ActionTicketSlot slot_;

	Phase phase_ = Phase::NotStarted;
	float elapsed_ = 0.0f;
	float windupDuration_ = 0.0f;
	bool telegraphFired_ = false;
	bool comboChecked_ = false;
	const EnemyAttackDefinition* current_ = nullptr;
};
