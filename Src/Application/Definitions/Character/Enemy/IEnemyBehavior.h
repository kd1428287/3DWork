


#pragma once
#include <memory>
#include "../Common/BehaviorTree/IBTNode.h"
#include "Application/Components/GamePlay/Character/Common/AttackSourceComponent.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"

class EnemyStatusController;
class EnemyJudge;

struct EnemyBehaviorConfig {

};

// 敵種ごとの判断(BTの構築)と固有の反応(被弾/死亡/登場時)をまとめたインターフェース。
// BuildTree()は判断層(EnemyJudge)のBTを返す。反応のOnXxxは実行側(EnemyStatusController)から呼ばれる。
// 現状はWarrockBehaviorの要件を基準に形を決めており、BruteBehaviorは追従できていない部分がある。
class IEnemyBehavior
{
public:
	virtual ~IEnemyBehavior() = default;

	// BTを組み立てる。EnemyJudge::BuildTree()から呼ばれる(Awake時と崩れ復帰時)。
	virtual std::unique_ptr<IBTNode<EnemyJudge>> BuildTree(EnemyJudge* owner) = 0;

	// 生成直後(BTの構築後)に1回だけ呼ばれる。例: Warrockの登場時Roar。
	virtual void OnSpawned(EnemyStatusController* owner) {}

	// 通常被弾の処理後に、EnemyStatusController::EnterStagger()経由で呼ばれる。
	// ダメージ・体幹処理はHitReactionComponentが済ませており、isLargeは体幹が壊れたかを表す。
	// durationは多くの実装で無視してよい(演出尺はEnemyAIData::oneShotAnimationsが唯一の実体)。
	virtual void OnStaggered(EnemyStatusController* owner, bool isLarge, float duration) {}
	//virtual void OnRestore(EnemyStatusController* owner);

	// 自分の攻撃がパリィされた時に呼ばれる。
	virtual void OnAttackDeflected(EnemyStatusController* owner, const Events::AttackDeflected& event) {}

	// 溜め中の攻撃が、中断できる攻撃(プレイヤーのチャージ攻撃等)を受けて中断される時に呼ばれる。
	virtual void OnAttackInterrupted(EnemyStatusController* owner) {}

	// 共通の死亡処理(移動停止・当たり判定無効化等)の直後に呼ばれる。Dyingアニメ再生などをここで行う。
	virtual void OnDied(EnemyStatusController* owner) {}

	// 崩れ(体幹崩壊/HP0)に入った時に呼ばれる。byHealthはHP0が原因か。崩れ中の姿勢の再生などをここで行う。
	virtual void OnBroken(EnemyStatusController* owner, bool byHealth) {}

	virtual void OnFatalized(EnemyStatusController* owner) {}

	// 致命完了で残機を消費して復活した時に呼ばれる(EnterNormal()の後)。起き上がり演出の要求などをここで行う。
	virtual void OnResurrected(EnemyStatusController* owner) {}

	// 死亡から消滅までの猶予秒数。Dying尺+余白をowner->GetData()から算出するためownerを受け取る。
	virtual float GetDespawnDelay(const EnemyStatusController* owner) const { return 1.5f; }
};


