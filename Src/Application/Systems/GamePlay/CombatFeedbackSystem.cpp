#include "CombatFeedbackSystem.h"
#include <algorithm>
#include <random>
#include "Application/main.h"	// KdShaderManager
#include "Application/Core/EventBus/Events/AudioEvents.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "Application/Core/EventBus/Events/CameraEvents.h"
#include "Application/Core/EventBus/Events/EffectEvents.h"
#include "Application/Core/EventBus/Events/TimeScaleEvents.h"

namespace
{
	// SEのピッチ揺らぎ。-range〜+rangeの一様乱数を返す(range<=0なら0)。
	float RandomPitchOffset(float range)
	{
		if (range <= 0.0f) return 0.0f;

		static thread_local std::mt19937 s_rng{ std::random_device{}() };
		return std::uniform_real_distribution<float>(-range, range)(s_rng);
	}

	// 反射ベクトル r = d - 2(d·n)n を法線と合成する。
	Math::Vector3 BlendReflectDirection(const Math::Vector3& normal, const Math::Vector3& incoming, float normalBlendRatio)
	{
		const Math::Vector3 reflect = incoming - normal * (2.0f * incoming.Dot(normal));
		const float t = std::clamp(normalBlendRatio, 0.0f, 1.0f);

		Math::Vector3 dir = normal * t + reflect * (1.0f - t);
		if (dir.LengthSquared() < 1e-6f) return normal;
		dir.Normalize();
		return dir;
	}
}

void CombatFeedbackSystem::Init(EventBus& sceneBus)
{
	bus_ = &sceneBus;

	// 出す順はSE→シェイク→ヒットストップ→エフェクト→歪み(従来の順を維持)
	const std::vector<Channel> hitChannels = {
		&CombatFeedbackSystem::PlaySE,
		&CombatFeedbackSystem::ShakeCamera,
		&CombatFeedbackSystem::HitStop,
		&CombatFeedbackSystem::SpawnEffect,
		&CombatFeedbackSystem::Distort,
	};
	table_[static_cast<size_t>(FeedbackKind::Hit)] = hitChannels;
	table_[static_cast<size_t>(FeedbackKind::Block)] = hitChannels;
	table_[static_cast<size_t>(FeedbackKind::Parry)] = hitChannels;

	hitSub_ = sceneBus.SubscribeScoped<Events::HitOccurred>(
		[this](const Events::HitOccurred& e) { OnHit(e); });
}

void CombatFeedbackSystem::OnHit(const Events::HitOccurred& e)
{
	Play(BuildRequest(e));
}

CombatFeedbackSystem::FeedbackRequest CombatFeedbackSystem::BuildRequest(const Events::HitOccurred& e) const
{
	const HitResolved& r = e.resolved;
	FeedbackRequest q;

	// 被弾/ブロック/パリィの設定は攻撃側データから選ぶ
	switch (r.type) {
	case HitType::Parry: q.kind = FeedbackKind::Parry; q.config = r.visual.parry; break;
	case HitType::Block: q.kind = FeedbackKind::Block; q.config = r.visual.block; break;
	default:             q.kind = FeedbackKind::Hit;   q.config = r.visual.hit;   break;
	}

	// パリィ時のみ、受け側の共通値でシェイク/ヒットストップ/歪みを上書きする
	if (q.kind == FeedbackKind::Parry) {
		const ParryFeedbackConfig& parry = e.feedback.parry;
		q.config.enableCameraShake = parry.enableCameraShake;
		q.config.cameraShakeIntensity = parry.cameraShakeIntensity;
		q.config.enableHitStop = parry.enableHitStop;
		q.config.hitStopDurationSeconds = parry.hitStopDurationSeconds;
		q.config.enableDistortion = parry.enableDistortion;
	}
	q.shake = (q.kind == FeedbackKind::Parry) ? e.feedback.parryShake : e.feedback.hitShake;

	q.pos = r.hitPos;
	q.normal = r.bodyNormal;
	q.incomingDir = r.incomingDir;
	q.reflectPos = r.clashPos;
	q.reflectNormal = r.clashNormal;
	q.hitStopDelay = r.visual.hitStopDelaySeconds;
	return q;
}

void CombatFeedbackSystem::Play(const FeedbackRequest& q)
{
	for (const Channel channel : table_[static_cast<size_t>(q.kind)]) {
		(this->*channel)(q);
	}
}

void CombatFeedbackSystem::PlaySE(const FeedbackRequest& q)
{
	if (q.config.SEName.empty()) return;

	Events::PublishSoundPlayEvent(*GlobalEventBus::Instance(), q.config.SEName,
		false, 1.0f, RandomPitchOffset(q.config.sePitchRandom));
}

void CombatFeedbackSystem::ShakeCamera(const FeedbackRequest& q)
{
	if (!q.config.enableCameraShake) return;

	// 設定はカメラ側に残るため、シェイクの度に種別ごとの設定を送り直す
	const CameraShakeProfile& s = q.shake;
	Events::PublishCameraShakeSettings(*bus_, s.perSecond, s.frequency, s.posAmplitude, s.rotAmplitude);
	Events::PublishCameraShake(*bus_, q.config.cameraShakeIntensity);
}

void CombatFeedbackSystem::HitStop(const FeedbackRequest& q)
{
	if (!q.config.enableHitStop) return;

	Events::PublishHitStop(*bus_, q.hitStopDelay, q.config.hitStopDurationSeconds);
}

void CombatFeedbackSystem::SpawnEffect(const FeedbackRequest& q)
{
	if (!q.config.enableEffect || q.config.effectName.empty()) return;

	// 反射を使う設定なら自武器上の衝突点から、そうでなければ被弾点から出す。
	if (q.config.useReflectDirection) {
		const Math::Vector3 dir = BlendReflectDirection(q.reflectNormal, q.incomingDir, q.config.normalBlendRatio);
		Events::PublishGenericEffect(*bus_, q.config.effectName, q.reflectPos, dir);
	}
	else {
		Events::PublishGenericEffect(*bus_, q.config.effectName, q.pos, q.normal);
	}
}

void CombatFeedbackSystem::Distort(const FeedbackRequest& q)
{
	if (!q.config.enableDistortion) return;

	KdShaderManager::Instance().m_postProcessShader.AddShockwaveWorld(q.pos, 0.45f, 0.7f, 0.03f);
}
