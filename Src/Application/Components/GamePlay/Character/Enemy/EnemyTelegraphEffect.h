
// EnemyTelegraphEffect.h
#pragma once
#include <string>
#include "Application/Definitions/Character/Enemy/EnemyAIData.h"
#include "../Common/WeaponSetComponent.h"
#include "../../../Core/TransformComponent.h"

// slotの武器位置(無ければ自身の位置)にoffsetを自身の向きで回して足した位置。予備動作と攻撃スポーンで共用。
Math::Vector3 ComputeEnemyAnchorPosition(const TransformComponent& self, const WeaponSetComponent* weaponSet,
	const std::string& slot, const Math::Vector3& offset);

// 攻撃の予備動作エフェクト(収束する追従エフェクト)の再生と追従。
class EnemyTelegraphEffect
{
public:
	// traceKeyはEnemyTraceのキー(EnemyStatusControllerのポインタ)。
	void Init(GameObject* owner, TransformComponent* transform, WeaponSetComponent* weaponSet, const void* traceKey);

	// convergeDuration秒後に収束しきる追従エフェクトを出す。判定発生までの通知(AttackImminent)も発行する。
	void Play(const EnemyAttackTelegraphData& data, float convergeDuration);
	// 毎フレーム呼んで目印を追従させる。
	void Update();
	// 正常終了。エフェクトは寿命まで残し、収束の演出だけ出して追従を終える。
	void Finish();
	// 中断。エフェクトを即座に消す。
	void Stop();
	// 目印オブジェクトを破棄する(OnDestroy用)。
	void Destroy();

private:
	Math::Vector3 CurrentPosition() const;

	GameObject* owner_ = nullptr;
	TransformComponent* transform_ = nullptr;
	WeaponSetComponent* weaponSet_ = nullptr;
	const void* traceKey_ = nullptr;

	Handle<GameObject> anchor_;	// エフェクトが追従する目印(敵ごとに1個)
	bool active_ = false;
	EnemyAttackTelegraphData data_;
};


