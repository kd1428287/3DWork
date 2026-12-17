#include "EnemyStateContext.h"
#include <cmath>
#include "EnemyTelegraphEffect.h"
#include "EnemyTrace.h"
#include "Application/Definitions/Character/Enemy/EnemyAIData.h"
#include "../Common/WeaponSetComponent.h"
#include "../../../Core/TransformComponent.h"
#include "../../../Physics/Movement/MovementComponent.h"
#include "../../../Graphics/Animation/FacingDirectionComponent.h"
#include "../../../Graphics/Animation/ModelAnimatorComponent.h"
#include "../../../Graphics/Effect/WindShellComponent.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "Application/Core/EventBus/Events/EffectEvents.h"
#include "Application/Core/EventBus/Events/AttackSpawnEvents.h"
#include "Application/Core/EventBus/Events/AudioEvents.h"

Math::Vector3 EnemyStateContext::GetPosition() const
{
	return transform != nullptr ? transform->GetPosition() : Math::Vector3::Zero;
}

Math::Vector3 EnemyStateContext::GetTargetPositionOrSelf() const
{
	if (hasTarget && targetTransform != nullptr) return targetTransform->GetPosition();
	return GetPosition();
}

// --- 移動 -----------------------------------------------------------------
void EnemyStateContext::SetDesiredVelocity(const Math::Vector3& velocity)
{
	if (EnemyTrace::IsEnabled() &&
		(std::abs(velocity.x - desiredVelocity.x) > 1e-3f || std::abs(velocity.z - desiredVelocity.z) > 1e-3f)) {
		EnemyTrace::Write(traceKey, "VEL %.2f %.2f", velocity.x, velocity.z);
	}
	desiredVelocity = velocity;
}

void EnemyStateContext::StopMovement()
{
	SetDesiredVelocity(Math::Vector3::Zero);
}

void EnemyStateContext::SetMovementSpeed(float speed)
{
	if (movement != nullptr) movement->SetSpeed(speed);
}

// --- 向き -----------------------------------------------------------------
void EnemyStateContext::FaceHorizontalTarget(const Math::Vector3& targetPosition)
{
	if (transform == nullptr) return;

	Math::Vector3 dir = targetPosition - transform->GetPosition();
	dir.y = 0.0f;
	if (dir.LengthSquared() < 1e-6f) return;
	dir.Normalize();

	const float yaw = std::atan2(-dir.x, -dir.z);
	transform->SetRotation(Math::Quaternion::CreateFromAxisAngle(Math::Vector3::Up, yaw));
}

void EnemyStateContext::FaceTargetSmoothly(const Math::Vector3& targetPosition, float turnSpeed)
{
	if (transform == nullptr) return;
	if (facing == nullptr) {
		FaceHorizontalTarget(targetPosition);
		return;
	}

	Math::Vector3 dir = targetPosition - transform->GetPosition();
	dir.y = 0.0f;
	if (dir.LengthSquared() < 1e-6f) return;
	dir.Normalize();

	// 移動アニメで自動追従が止まったままの場合があるため、明示的に有効へ戻す
	facing->SetUpdateEnabled(true);
	facing->SetTargetOverrideDirection(dir, turnSpeed);
}

void EnemyStateContext::StopFacingTarget()
{
	if (facing != nullptr) facing->ClearTargetOverrideDirection();
}

// --- アニメーション -------------------------------------------------------
void EnemyStateContext::PlayAnimation(const MotionClipData& clip)
{
	if (clip.animationName != currentAnimationName) EnemyTrace::Write(traceKey, "ANIM %s", clip.animationName.c_str());
	currentAnimationName = clip.animationName;
	if (animator != nullptr) animator->Play(clip);
	// ルートモーション中は向きの自動追従を止める
	if (facing != nullptr) facing->SetUpdateEnabled(!clip.useRootMotion);
}

// --- 武器 -----------------------------------------------------------------
void EnemyStateContext::SetWeaponHitBoxEnabled(const std::vector<std::string>& slots, bool enabled)
{
	EnemyTrace::Write(traceKey, "HITBOX %d", enabled ? 1 : 0);
	if (weaponSet != nullptr) weaponSet->SetHitBoxEnabled(slots, enabled);
}

void EnemyStateContext::SetWeaponTrailEmitting(const std::vector<std::string>& slots, bool emitting)
{
	EnemyTrace::Write(traceKey, "TRAIL %d", emitting ? 1 : 0);
	if (weaponSet != nullptr) weaponSet->SetTrailEmitting(slots, emitting);
}

void EnemyStateContext::SetWeaponWindEmitting(const std::vector<std::string>& slots, bool emitting, const std::string& preset)
{
	if (weaponSet == nullptr) return;
	if (emitting && preset.empty()) return;
	EnemyTrace::Write(traceKey, "WIND %d", emitting ? 1 : 0);

	for (const std::string& slot : slots) {
		WeaponComponent* weapon = weaponSet->GetWeapon(slot);
		if (weapon == nullptr) continue;

		WindShellComponent* wind = weapon->GetOwner()->GetComponent<WindShellComponent>();
		if (wind == nullptr) continue;

		if (emitting) {
			wind->SetPreset(preset);
			wind->Play();
		}
		else {
			wind->Stop();
		}
	}

	if (emitting) windSlots = slots;
	else windSlots.clear();
}

void EnemyStateContext::StopWeaponWind()
{
	SetWeaponWindEmitting(std::vector<std::string>(windSlots), false);
}

void EnemyStateContext::ApplyAttackData(const AttackData& attack)
{
	if (weaponSet != nullptr) weaponSet->ApplyAttackData(attack);
}

void EnemyStateContext::SpawnAttackObject(const AttackSpawnData& spawn, const AttackData& attack)
{
	Events::SpawnAttack e;
	e.prefab = spawn.prefab;
	e.position = ComputeEnemyAnchorPosition(*transform, weaponSet, spawn.anchorSlot, spawn.offset);
	e.rotation = transform->GetRotation();
	e.owner = Handle<GameObject>(owner);
	e.damageData = attack.damageData;
	e.visualData = attack.visualData;
	owner->GetSceneEventBus().Publish(e);

	if (!spawn.effectName.empty()) {
		Events::PublishPlayEffect(owner->GetSceneEventBus(), spawn.effectName, e.position);
	}
}

// --- 共有フラグ -----------------------------------------------------------
void EnemyStateContext::SetVulnerable(bool value)
{
	if (isVulnerable != value) EnemyTrace::Write(traceKey, "VULNERABLE %d", value ? 1 : 0);
	isVulnerable = value;
}

void EnemyStateContext::SetAttackCommitted(bool value)
{
	if (isAttackCommitted != value) EnemyTrace::Write(traceKey, "COMMITTED %d", value ? 1 : 0);
	isAttackCommitted = value;
}

void EnemyStateContext::SetInterruptible(bool value)
{
	if (isInterruptible != value) EnemyTrace::Write(traceKey, "INTERRUPTIBLE %d", value ? 1 : 0);
	isInterruptible = value;
}

// --- 効果音 ---------------------------------------------------------------
void EnemyStateContext::PlaySE(const std::string& id) const
{
	if (id.empty()) return;
	Events::PublishSoundPlayEvent(*GlobalEventBus::Instance(), id);
}

void EnemyStateContext::PlayAttackSwingSE() const
{
	EnemyTrace::Write(traceKey, "SE_SWING");
	if (sound != nullptr) PlaySE(sound->attackSwing);
}
