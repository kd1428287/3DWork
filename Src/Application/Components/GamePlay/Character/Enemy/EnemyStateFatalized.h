#pragma once
#include "IEnemyState.h"

// 被致命中。完了通知(FatalityFinished)が来ない場合は、保険タイムアウトで自分で発行する。
class EnemyStateFatalized : public IEnemyState
{
public:
	// 遷移の前に呼ぶ。致命が中断された時に崩れへ引き継ぐ、崩れの残り時間。
	void Setup(float brokenRemainingSeconds) { brokenRemaining_ = brokenRemainingSeconds; }

	void Enter(EnemyStateContext* c) override;
	void Update(EnemyStateContext* c, float deltaTime) override;

	CombatState GetDetailedState() const override { return CombatState::Fatalized; }
	float GetElapsed() const override { return elapsed_; }

	float BrokenRemaining() const { return brokenRemaining_; }

private:
	float brokenRemaining_ = 0.0f;
	float timer_ = 0.0f;
	float elapsed_ = 0.0f;
};
