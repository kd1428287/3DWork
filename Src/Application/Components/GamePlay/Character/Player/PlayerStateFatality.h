#pragma once
#include "PlayerState.h"

class PlayerFatalityComponent;

// 致命中の状態。操作のロックと無敵、演出コンポーネントの完了待ちだけを担当する。
// 進行(位置合わせ・再生)はPlayerFatalityComponentが持つ。
class StateFatality : public IPlayerState {
public:
	void Setup(PlayerFatalityComponent* fatality) { fatality_ = fatality; }

	void Update(PlayerStateContext* ctx, float deltaTime) override;
	void Exit(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override { return CombatState::Fatality; }
	float GetElapsed() const override { return 0.0f; }

	// 致命中は被弾しない。
	bool IsInvincible(const PlayerStateContext* ctx) const override { return true; }

private:
	PlayerFatalityComponent* fatality_ = nullptr;
};
