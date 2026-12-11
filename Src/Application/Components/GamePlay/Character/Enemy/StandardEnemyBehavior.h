

#pragma once
#include <memory>
#include <string>
#include "Application/Definitions/Character/Enemy/IEnemyBehavior.h"
#include "Application/Components/GamePlay/Character/Judge/ActionContract.h"

struct MotionClipData;

// 敵種共通の実行側の反応(被弾/大スタン/パリィされ/死亡/崩れ/致命/起き上がり)。
// 反応の保留と再生はEnemyAIControllerのEnemyReactionPlayerが行い、ここは要求を出すだけ。
// 派生はBuildTree()(EnemyTrees)と、固有の反応(登場時の咆哮など)だけを実装する。
class StandardEnemyBehavior : public IEnemyBehavior
{
public:
	void OnStaggered(EnemyAIController* owner, bool isLarge, float duration) override;
	void OnAttackDeflected(EnemyAIController* owner, const Events::AttackDeflected& event) override;
	void OnAttackInterrupted(EnemyAIController* owner) override;
	void OnDied(EnemyAIController* owner) override;
	void OnBroken(EnemyAIController* owner, bool byHealth) override;
	void OnFatalized(EnemyAIController* owner) override;
	void OnResurrected(EnemyAIController* owner) override;

	float GetDespawnDelay(const EnemyAIController* owner) const override;

protected:
	// 反応を要求する(保留の優先度解決はEnemyReactionPlayer)。
	void RequestReaction(EnemyAIController* owner, const std::string& oneShotAnimationKey, ReactionPriority priority);

	// oneShotAnimationsのkeyのクリップを再生する。キーが無ければ何もせずfalseを返す
	bool PlayOneShotAnimation(EnemyAIController* owner, const std::string& key, bool loop);
};
