#include "Framework/KdFramework.h"

#include <algorithm>
#include <cmath>
#include <random>
#include "FeedbackActionRegistry.h"
#include "Application/Core/EventBus/EventBus.h"
#include "Application/Core/EventBus/Events/AudioEvents.h"
#include "Application/Core/EventBus/Events/CameraEvents.h"
#include "Application/Core/EventBus/Events/EffectEvents.h"
#include "Application/Core/EventBus/Events/TimeScaleEvents.h"

namespace
{
	using nlohmann::json;
	using nlohmann::ordered_json;

	// 実行順(小さいほど先)。従来のPlayFeedbackの順を維持する
	constexpr int kOrderSE = 0;
	constexpr int kOrderCameraShake = 1;
	constexpr int kOrderHitStop = 2;
	constexpr int kOrderEffect = 3;
	constexpr int kOrderDistortion = 4;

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

	Math::Vector3 ReadVec3(const json& j, const char* key, const Math::Vector3& def)
	{
		const auto it = j.find(key);
		if (it == j.end() || !it->is_array() || it->size() != 3) return def;
		return Math::Vector3((*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>());
	}

	// 初期値JSONの見た目用。floatの誤差(0.3f→0.30000001...)を丸めて書き出す
	double Rounded(float v) { return std::round(static_cast<double>(v) * 10000.0) / 10000.0; }

	ordered_json Vec3Json(const Math::Vector3& v)
	{
		return ordered_json::array({ Rounded(v.x), Rounded(v.y), Rounded(v.z) });
	}

	// ---- SE ----
	class SEAction final : public IFeedbackAction
	{
	public:
		struct Params
		{
			std::string	name;
			float		pitchRandom = 0.0f;	// ピッチの揺らぎ幅
		};

		explicit SEAction(Params p) : p_(std::move(p)) {}

		static Params Parse(const json& j)
		{
			Params p;
			p.name = j.value("name", p.name);
			p.pitchRandom = j.value("pitchRandom", p.pitchRandom);
			return p;
		}
		static ordered_json Defaults() { return ordered_json{ { "name", "" }, { "pitchRandom", 0.0 } }; }

		void Play(const FeedbackContext&) const override
		{
			if (p_.name.empty()) return;
			Events::PublishSoundPlayEvent(*GlobalEventBus::Instance(), p_.name, false, 1.0f, RandomPitchOffset(p_.pitchRandom));
		}
		FeedbackPolicy Policy() const override { return FeedbackPolicy::Layer; }
		int Order() const override { return kOrderSE; }

	private:
		Params p_;
	};

	// ---- CameraShake(強さと性格をまとめて持つ。後勝ち)----
	class CameraShakeAction final : public IFeedbackAction
	{
	public:
		struct Params
		{
			float			intensity = 0.3f;
			float			perSecond = 1.5f;
			float			frequency = 12.0f;
			Math::Vector3	posAmplitude = { 0.05f, 0.05f, 0.0f };
			Math::Vector3	rotAmplitude = { 0.1f, 0.1f, 0.15f };
		};

		explicit CameraShakeAction(Params p) : p_(p) {}

		static Params Parse(const json& j)
		{
			Params p;
			p.intensity = j.value("intensity", p.intensity);
			p.perSecond = j.value("perSecond", p.perSecond);
			p.frequency = j.value("frequency", p.frequency);
			p.posAmplitude = ReadVec3(j, "posAmplitude", p.posAmplitude);
			p.rotAmplitude = ReadVec3(j, "rotAmplitude", p.rotAmplitude);
			return p;
		}
		static ordered_json Defaults()
		{
			const Params d;
			return ordered_json{
				{ "intensity", Rounded(d.intensity) }, { "perSecond", Rounded(d.perSecond) }, { "frequency", Rounded(d.frequency) },
				{ "posAmplitude", Vec3Json(d.posAmplitude) }, { "rotAmplitude", Vec3Json(d.rotAmplitude) } };
		}

		void Play(const FeedbackContext& ctx) const override
		{
			// 設定はカメラ側に残るため、シェイクの度に送り直す
			Events::PublishCameraShakeSettings(ctx.contextBus, p_.perSecond, p_.frequency, p_.posAmplitude, p_.rotAmplitude);
			Events::PublishCameraShake(ctx.contextBus, p_.intensity);
		}
		FeedbackPolicy Policy() const override { return FeedbackPolicy::Replace; }
		int Order() const override { return kOrderCameraShake; }

	private:
		Params p_;
	};

	// ---- HitStop(後勝ち)----
	class HitStopAction final : public IFeedbackAction
	{
	public:
		struct Params
		{
			float delay = 0.0f;		// 発動までの遅れ(秒)
			float duration = 0.06f;	// 止める長さ(秒)
		};

		explicit HitStopAction(Params p) : p_(p) {}

		static Params Parse(const json& j)
		{
			Params p;
			p.delay = j.value("delay", p.delay);
			p.duration = j.value("duration", p.duration);
			return p;
		}
		static ordered_json Defaults()
		{
			const Params d;
			return ordered_json{ { "delay", Rounded(d.delay) }, { "duration", Rounded(d.duration) } };
		}

		void Play(const FeedbackContext& ctx) const override
		{
			Events::PublishHitStop(ctx.contextBus, p_.delay, p_.duration);
		}
		FeedbackPolicy Policy() const override { return FeedbackPolicy::Replace; }
		int Order() const override { return kOrderHitStop; }

	private:
		Params p_;
	};

	// ---- Effect(重ねる)----
	class EffectAction final : public IFeedbackAction
	{
	public:
		struct Params
		{
			std::string	name;
			bool		reflect = false;		// trueなら自武器上の衝突点から、反射方向へ出す
			float		normalBlend = 0.5f;		// 反射時の法線との合成比(0=反射のみ、1=法線のみ)
		};

		explicit EffectAction(Params p) : p_(std::move(p)) {}

		static Params Parse(const json& j)
		{
			Params p;
			p.name = j.value("name", p.name);
			p.reflect = j.value("reflect", p.reflect);
			p.normalBlend = j.value("normalBlend", p.normalBlend);
			return p;
		}
		static ordered_json Defaults()
		{
			const Params d;
			return ordered_json{ { "name", "" }, { "reflect", d.reflect }, { "normalBlend", Rounded(d.normalBlend) } };
		}

		void Play(const FeedbackContext& ctx) const override
		{
			if (p_.name.empty()) return;

			const HitResolved& r = ctx.hit;
			if (p_.reflect) {
				const Math::Vector3 dir = BlendReflectDirection(r.clashNormal, r.incomingDir, p_.normalBlend);
				Events::PublishGenericEffect(ctx.sceneBus, p_.name, r.clashPos, dir);
			}
			else {
				Events::PublishGenericEffect(ctx.sceneBus, p_.name, r.hitPos, r.bodyNormal);
			}
		}
		FeedbackPolicy Policy() const override { return FeedbackPolicy::Layer; }
		int Order() const override { return kOrderEffect; }

	private:
		Params p_;
	};

	// ---- Distortion(項目なし。あれば出す。後勝ち)----
	class DistortionAction final : public IFeedbackAction
	{
	public:
		struct Params {};

		DistortionAction() = default;
		explicit DistortionAction(Params) {}

		static Params Parse(const json&) { return {}; }
		static ordered_json Defaults() { return ordered_json::object(); }

		void Play(const FeedbackContext& ctx) const override
		{
			KdShaderManager::Instance().m_postProcessShader.AddShockwaveWorld(ctx.hit.hitPos, 0.45f, 0.7f, 0.03f);
		}
		FeedbackPolicy Policy() const override { return FeedbackPolicy::Replace; }
		int Order() const override { return kOrderDistortion; }
	};

	template <typename Action>
	void RegisterAction(FeedbackActionRegistry& registry, const char* type)
	{
		registry.Register(type, Action::Defaults(),
			[](const json& j) -> FeedbackActionPtr { return std::make_shared<Action>(Action::Parse(j)); });
	}
}

void RegisterBuiltinFeedbackActions(FeedbackActionRegistry& registry)
{
	RegisterAction<SEAction>(registry, "SE");
	RegisterAction<CameraShakeAction>(registry, "CameraShake");
	RegisterAction<HitStopAction>(registry, "HitStop");
	RegisterAction<EffectAction>(registry, "Effect");
	RegisterAction<DistortionAction>(registry, "Distortion");
}
