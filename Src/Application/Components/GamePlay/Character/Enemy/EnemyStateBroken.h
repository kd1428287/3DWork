#pragma once
#include "IEnemyState.h"

// 崩れ(体幹崩壊/HP0)。致命待ちで、時間切れで通常へ復帰する。
class EnemyStateBroken : public IEnemyState
{
public:
	// 遷移の前に呼ぶ。byHealthはHP0が原因か。
	void Setup(bool byHealth) { byHealth_ = byHealth; resume_ = false; }
	// 致命の中断から戻る時に呼ぶ。崩れの残り時間を引き継ぎ、正対はやり直さない。
	void SetupResume(float remainingSeconds) { byHealth_ = false; resume_ = true; resumeRemaining_ = remainingSeconds; }

	void Enter(EnemyStateContext* c) override;
	void Update(EnemyStateContext* c, float deltaTime) override;

	CombatState GetDetailedState() const override { return CombatState::Broken; }
	float GetElapsed() const override { return elapsed_; }

	bool ByHealth() const { return byHealth_; }
	float Remaining() const { return timer_; }
	// 正対中は向きが変わるため、固定されるまで致命を受け付けない。
	bool IsTurnFinished() const { return turnTimer_ <= 0.0f; }

private:
	bool byHealth_ = false;
	bool resume_ = false;
	float resumeRemaining_ = 0.0f;
	float timer_ = 0.0f;
	float turnTimer_ = 0.0f;
	float elapsed_ = 0.0f;
};
