#pragma once
#include <string>
#include "IEnemyState.h"

// 死亡。入ったら抜けない終端ステート。猶予が尽きたら破棄を要求する。
class EnemyStateDead : public IEnemyState
{
public:
	// 遷移の前に呼ぶ。消滅までの猶予秒数、死亡SE、致命で倒したか。
	void Setup(float despawnDelaySeconds, const std::string& deathSE, bool byFatality)
	{
		despawnDelay_ = despawnDelaySeconds;
		deathSE_ = deathSE;
		byFatality_ = byFatality;
	}

	void Enter(EnemyStateContext* c) override;
	void Update(EnemyStateContext* c, float deltaTime) override;

	CombatState GetDetailedState() const override { return CombatState::Dead; }
	float GetElapsed() const override { return elapsed_; }

	bool ByFatality() const { return byFatality_; }

private:
	float despawnDelay_ = 1.5f;
	std::string deathSE_;
	bool byFatality_ = false;
	float timer_ = 0.0f;
	float elapsed_ = 0.0f;
};
