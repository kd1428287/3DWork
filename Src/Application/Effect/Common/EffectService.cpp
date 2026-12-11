#include "EffectService.h"
#include "Application/Components/Core/TransformComponent.h"
#include "Application/Components/Graphics/Effect/ParticleEffectComponent.h"
#include "Application/Components/Graphics/Effect/ShapeEffectComponent.h"
#include "Application/Effect/Particle/EffectDispatcher.h"
#include "Application/Effect/Shape/ShapeEffectDispatcher.h"

EffectService::EffectService(EventBus& bus, ObjectManager& objectManager, EffectDispatcher& particles, ShapeEffectDispatcher& shapes)
	: objectManager_(objectManager), particles_(particles), shapes_(shapes)
{
	subscriptions_.push_back(bus.SubscribeScoped<Events::PlayEffect>(
		[this](const Events::PlayEffect& e)
		{
			std::lock_guard<std::mutex> lock(pendingMutex_);
			pending_.push_back(e);
		}));

	subscriptions_.push_back(bus.SubscribeScoped<Events::StopEffect>(
		[this](const Events::StopEffect& e)
		{
			std::lock_guard<std::mutex> lock(pendingMutex_);
			pending_.push_back(e);
		}));
}

void EffectService::Update()
{
	// 消えたエフェクトを忘れる
	active_.erase(std::remove_if(active_.begin(), active_.end(),
		[](const Active& a) { return !a.object.IsValid(); }), active_.end());

	std::vector<Pending> events;
	{
		std::lock_guard<std::mutex> lock(pendingMutex_);
		events.swap(pending_);
	}

	// PlayとStopは発行順に処理する
	for (const Pending& ev : events)
	{
		std::visit([this](const auto& e)
			{
				using T = std::decay_t<decltype(e)>;
				if constexpr (std::is_same_v<T, Events::PlayEffect>) { Play(e); }
				else { Stop(e); }
			}, ev);
	}
}

void EffectService::Play(const Events::PlayEffect& e)
{
	// 追従先を指定したのに、すでに死んでいる場合は出さない
	const bool hasFollow = (e.follow != Handle<GameObject>());
	if (hasFollow && !e.follow.IsValid()) { return; }

	if (particles_.HasEffect(e.name)) { PlayParticle(e); }
	else if (shapes_.HasDefinition(e.name)) { PlayShape(e); }
	else { OutputDebugStringA(("EffectService: 未定義のエフェクト " + e.name + "\n").c_str()); }
}

void EffectService::PlayParticle(const Events::PlayEffect& e)
{
	const bool hasFollow = (e.follow != Handle<GameObject>());
	const bool oneShot = !hasFollow && !e.loop && e.maxDuration <= 0.0f && e.convergeDuration <= 0.0f;

	// 追従なしの単発はオブジェクトを作らない(ヒットスパーク等を毎回生成しないため)
	if (oneShot)
	{
		particles_.EmitOneShot(e.name, e.position, e.direction);
		return;
	}

	GameObject* object = objectManager_.Instantiate("Effect_" + e.name);
	object->AddComponent<TransformComponent>()->SetPosition(e.position);

	ParticleEffectComponent::Config config;
	config.name = e.name;
	config.follow = e.follow;
	config.direction = e.direction;
	config.loop = e.loop;
	config.maxDuration = e.maxDuration;
	config.convergeDuration = e.convergeDuration;
	config.spawnSpread = e.spawnSpread;
	object->AddComponent<ParticleEffectComponent>()->SetConfig(config);

	if (hasFollow) { active_.push_back({ Handle<GameObject>(object), e.follow, e.name }); }
}

void EffectService::PlayShape(const Events::PlayEffect& e)
{
	const bool hasFollow = (e.follow != Handle<GameObject>());

	GameObject* object = objectManager_.Instantiate("Effect_" + e.name);
	object->AddComponent<TransformComponent>()->SetPosition(e.position);

	ShapeEffectComponent::Config config;
	config.name = e.name;
	config.follow = e.follow;
	config.loop = e.loop;
	config.maxDuration = e.maxDuration;
	config.scale = e.scale;
	object->AddComponent<ShapeEffectComponent>()->SetConfig(config);

	if (hasFollow) { active_.push_back({ Handle<GameObject>(object), e.follow, e.name }); }
}

void EffectService::Stop(const Events::StopEffect& e)
{
	for (const Active& a : active_)
	{
		if (a.follow != e.follow || a.name != e.name) { continue; }

		GameObject* object = a.object.Resolve();
		if (object == nullptr) { continue; }

		if (ParticleEffectComponent* particle = object->GetComponent<ParticleEffectComponent>())
		{
			if (e.immediate) { particle->Cancel(); } else { particle->RequestStop(); }
		}
		else if (ShapeEffectComponent* shape = object->GetComponent<ShapeEffectComponent>())
		{
			shape->Stop();
		}
	}
}
