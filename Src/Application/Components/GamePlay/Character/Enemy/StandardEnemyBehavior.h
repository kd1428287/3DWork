


#pragma once
#include <memory>
#include <string>
#include "Application/Definitions/Character/Enemy/IEnemyBehavior.h"
#include "Application/Components/GamePlay/Character/Judge/ActionContract.h"

struct MotionClipData;

// 敵種共通の実行側の反応(被弾/大スタン/パリィされ/死亡/崩れ/致命/起き上がり)。
// 反応の保留はEnemyReactionQueue、再生はEnemyStateReactionが行い、ここは要求を出すだけ。
// 派生はBuildTree()(EnemyTrees)と、固有の反応(登場時の咆哮など)だけを実装する。
class StandardEnemyBehavior : public IEnemyBehavior
{
public:
	void OnStaggered(EnemyStatusController* owner, bool isLarge, float duration) override;
	void OnAttackDeflected(EnemyStatusController* owner, const Events::AttackDeflected& event) override;
	void OnAttackInterrupted(EnemyStatusController* owner) override;
	void OnDied(EnemyStatusController* owner) override;
	void OnBroken(EnemyStatusController* owner, bool byHealth) override;
	void OnFatalized(EnemyStatusController* owner) override;
	void OnResurrected(EnemyStatusController* owner) override;

	float GetDespawnDelay(const EnemyStatusController* owner) const override;

protected:
	// 反応を要求する(保留の優先度解決はEnemyReactionPlayer)。
	void RequestReaction(EnemyStatusController* owner, const std::string& oneShotAnimationKey, ReactionPriority priority);

	// oneShotAnimationsのkeyのクリップを再生する。キーが無ければ何もせずfalseを返す
	bool PlayOneShotAnimation(EnemyStatusController* owner, const std::string& key, bool loop);
};


