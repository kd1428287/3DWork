
// EnemyTelegraphEffect.cpp
#include "EnemyTelegraphEffect.h"
#include "EnemyStatusController.h"
#include "EnemyTrace.h"
#include "../Common/CharacterEvents.h"
#include "Application/Core/EventBus/Events/EffectEvents.h"

Math::Vector3 ComputeEnemyAnchorPosition(const TransformComponent& self, const WeaponSetComponent* weaponSet,
	const std::string& slot, const Math::Vector3& offset)
{
	// 基準はslotの武器位置。見つからなければルート位置
	Math::Vector3 basePos = self.GetPosition();
	if (!slot.empty() && weaponSet != nullptr) {
		if (WeaponComponent* weapon = weaponSet->GetWeapon(slot)) {
			if (TransformComponent* weaponTf = weapon->GetTransform()) {
				basePos = weaponTf->GetPosition();
			}
		}
	}
	// offsetは敵の向きに合わせて回す
	return basePos + Math::Vector3::Transform(offset, self.GetRotation());
}

void EnemyTelegraphEffect::Init(GameObject* owner, TransformComponent* transform, WeaponSetComponent* weaponSet, const void* traceKey)
{
	owner_ = owner;
	transform_ = transform;
	weaponSet_ = weaponSet;
	traceKey_ = traceKey;
}

void EnemyTelegraphEffect::Play(const EnemyAttackTelegraphData& data, float convergeDuration)
{
	EnemyTrace::Write(traceKey_, "TELEGRAPH_PLAY %.3f", convergeDuration);

	// 判定発生までの残り時間を通知する(エフェクトの有無によらず発行する)
	Events::AttackImminent imminent;
	imminent.timeUntilActive = convergeDuration;
	owner_->GetLocalEventBus().Publish(imminent);

	if (data.effectName.empty() || transform_ == nullptr) return;

	Stop();	// 二重再生防止
	data_ = data;

	// エフェクトが追従する目印。更新中の生成になるため遅延追加で作る
	GameObject* anchor = anchor_.Resolve();
	if (anchor == nullptr) {
		anchor = owner_->GetContext()->objectManager->InstantiateDeferred("TelegraphAnchor");
		anchor->AddComponent<TransformComponent>();
		anchor_ = Handle<GameObject>(anchor);
	}

	const Math::Vector3 position = CurrentPosition();
	anchor->GetComponent<TransformComponent>()->SetPosition(position);
	active_ = true;

	// 粒子の発生を収束時間の何割へばらけさせるか(収束時刻は全粒子で共通)
	constexpr float kTelegraphSpawnSpread = 0.7f;
	Events::PlayEffect e;
	e.name = data.effectName;
	e.position = position;
	e.follow = anchor_;
	e.convergeDuration = convergeDuration;
	e.spawnSpread = kTelegraphSpawnSpread;
	owner_->GetSceneEventBus().Publish(e);
}

void EnemyTelegraphEffect::Update()
{
	if (!active_ || transform_ == nullptr) return;
	if (GameObject* anchor = anchor_.Resolve()) {
		anchor->GetComponent<TransformComponent>()->SetPosition(CurrentPosition());
	}
}

void EnemyTelegraphEffect::Finish()
{
	if (!active_) return;
	EnemyTrace::Write(traceKey_, "TELEGRAPH_FINISH");
	// 追従エフェクトは寿命で自動終了するためStopしない(目印の更新だけ止める)
	Events::PublishPlayEffect(owner_->GetSceneEventBus(), "Star", CurrentPosition());
	active_ = false;
}

void EnemyTelegraphEffect::Stop()
{
	if (!active_) return;
	EnemyTrace::Write(traceKey_, "TELEGRAPH_STOP");
	Events::PublishStopEffect(owner_->GetSceneEventBus(), anchor_, data_.effectName, true);
	active_ = false;
}

void EnemyTelegraphEffect::Destroy()
{
	if (GameObject* anchor = anchor_.Resolve()) {
		owner_->GetContext()->objectManager->Destroy(anchor);
	}
}

Math::Vector3 EnemyTelegraphEffect::CurrentPosition() const
{
	return ComputeEnemyAnchorPosition(*transform_, weaponSet_, data_.anchorSlot, data_.offset);
}


