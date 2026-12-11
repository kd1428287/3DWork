#include "ParticleEffectComponent.h"
#include "EffectFollow.h"
#include "Application/Effect/Particle/EffectDispatcher.h"

namespace
{
	constexpr float kLifeMargin = 0.1f;	// 単発エフェクトの寿命見積もりに足す余白(秒)
}

// Dispatcherはここで解決する(OnDestroyでは触らない:破棄順でDispatcherが先に消えるため)
void ParticleEffectComponent::Awake()
{
	dispatcher_ = GetOwner()->GetContext()->effectDispatcher;
	transform_ = GetOwner()->GetComponent<TransformComponent>();

	if (!dispatcher_ || !transform_ || !dispatcher_->Acquire(config_.name, instances_, names_))
	{
		OutputDebugStringA(("ParticleEffectComponent: 初期化失敗 name=" + config_.name + "\n").c_str());
		Finish();
		return;
	}

	hasFollow_ = (config_.follow != Handle<GameObject>());
	lastPosition_ = transform_->GetPosition();

	if (config_.convergeDuration > 0.0f)
	{
		carryParticles_ = true;

		float maxLife = 0.0f;
		for (EffectInstance& instance : instances_)
		{
			maxLife = std::max(maxLife, instance.EmitOnce(lastPosition_, config_.direction, config_.convergeDuration, config_.spawnSpread));
		}
		lifeRemaining_ = maxLife + kLifeMargin;
		return;
	}

	// 単発のBurstはPlay直後に発生が終わるので、IsPlaying()のものがある間だけ継続発生とみなす
	for (EffectInstance& instance : instances_)
	{
		instance.Play(lastPosition_, config_.direction);
		emitting_ |= instance.IsPlaying();
	}

	// 呼び出し側の指定が無ければ、エフェクト定義のMaxDurationを使う
	float maxDuration = config_.maxDuration;
	if (maxDuration <= 0.0f)
	{
		for (const EffectInstance& instance : instances_) { maxDuration = std::max(maxDuration, instance.GetParams().MaxDuration); }
	}
	if (maxDuration > 0.0f) { maxDurationRemaining_ = maxDuration; }
}

void ParticleEffectComponent::Update(float /*deltaTime*/)
{
	if (finished_ || instances_.empty()) { return; }

	// タイムスケールを無視して、生の経過時間で進める
	const float dt = GetOwner()->GetContext()->unscaledDeltaTime;

	Math::Vector3 position = transform_->GetPosition();
	if (hasFollow_)
	{
		if (!ResolveFollowPosition(config_.follow, position)) { Finish(); return; }
		transform_->SetPosition(position);
	}

	if (carryParticles_)
	{
		const Math::Vector3 delta = position - lastPosition_;
		for (EffectInstance& instance : instances_) { instance.AddFollowDelta(delta); }
	}
	lastPosition_ = position;

	for (EffectInstance& instance : instances_) { instance.Update(dt, position, config_.direction); }

	if (lifeRemaining_ >= 0.0f)
	{
		lifeRemaining_ -= dt;
		if (lifeRemaining_ <= 0.0f) { Finish(); }
		return;
	}

	if (emitting_ && maxDurationRemaining_ >= 0.0f)
	{
		maxDurationRemaining_ -= dt;
		if (maxDurationRemaining_ <= 0.0f) { RequestStop(); }
	}

	// 発生を止めた後は、粒子が尽きたら終了する
	if (!emitting_)
	{
		bool alive = false;
		for (const EffectInstance& instance : instances_) { alive |= instance.IsActive(); }
		if (!alive) { Finish(); }
	}
}

void ParticleEffectComponent::RequestStop()
{
	if (!emitting_) { return; }

	emitting_ = false;
	for (EffectInstance& instance : instances_) { instance.StopEmission(); }
}

void ParticleEffectComponent::Submit(ParticleDrawPass pass)
{
	if (finished_ || dispatcher_ == nullptr) { return; }

	for (const EffectInstance& instance : instances_)
	{
		if (instance.IsLiquid())
		{
			if (pass == ParticleDrawPass::Default) { dispatcher_->SubmitLiquid(instance); }
		}
		else { dispatcher_->Submit(pass, instance); }
	}
}

// インスタンスをプールへ返してオブジェクトを破棄予約する
void ParticleEffectComponent::Finish()
{
	if (finished_) { return; }
	finished_ = true;

	if (dispatcher_ != nullptr) { dispatcher_->Return(instances_, names_); }
	GetOwner()->GetContext()->objectManager->Destroy(GetOwner());
}
