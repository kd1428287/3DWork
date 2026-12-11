#include "ShapeEffectComponent.h"
#include "Application/Components/Core/TransformComponent.h"
#include "Application/Effect/Shape/ShapeEffectDispatcher.h"
#include "EffectFollow.h"

// Dispatcherはここで解決する(OnDestroyでは触らない:破棄順でDispatcherが先に消えるため)
void ShapeEffectComponent::Awake()
{
	dispatcher_ = GetOwner()->GetContext()->shapeEffectDispatcher;
	transform_ = GetOwner()->GetComponent<TransformComponent>();

	if (!dispatcher_ || !transform_ || !dispatcher_->Build(config_.name, instance_))
	{
		OutputDebugStringA(("ShapeEffectComponent: 初期化失敗 name=" + config_.name + "\n").c_str());
		GetOwner()->GetContext()->objectManager->Destroy(GetOwner());
		SetEnabled(false);
		return;
	}

	hasFollow_ = (config_.follow != Handle<GameObject>());

	if (config_.autoPlay) { Play(); }
}

void ShapeEffectComponent::Update(float deltaTime)
{
	if (!playing_) { return; }

	if (hasFollow_)
	{
		Math::Vector3 pos;
		if (!ResolveFollowPosition(config_.follow, pos)) { Finish(); return; }
		transform_->SetPosition(pos);
	}

	instance_.Update(deltaTime);
	elapsed_ += deltaTime;

	if (config_.maxDuration > 0.0f && elapsed_ >= config_.maxDuration) { Finish(); return; }

	if (instance_.IsFinished())
	{
		const float duration = instance_.GetDuration();
		if (config_.loop && duration > 0.0f) { instance_.SetTime(fmodf(instance_.GetTime(), duration)); }
		else { Finish(); }
	}
}

void ShapeEffectComponent::Submit(ParticleDrawPass pass)
{
	if (!playing_ || !dispatcher_ || !transform_) { return; }
	if (!KdHasDrawPassFlag(instance_.GetParams().DrawPassFlags, pass)) { return; }

	dispatcher_->Submit(pass, instance_, transform_->GetUnscaledMatrix(), config_.scale);
}

// 終了時は破棄予約、残す設定なら停止して非表示にする
void ShapeEffectComponent::Finish()
{
	playing_ = false;
	if (config_.destroyOnFinish) { GetOwner()->GetContext()->objectManager->Destroy(GetOwner()); }
}
