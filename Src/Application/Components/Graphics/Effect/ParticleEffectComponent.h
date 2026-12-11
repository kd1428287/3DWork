#pragma once
#include "../../Tags/IRenderable.h"
#include "Application/Effect/Particle/EffectInstance.h"

class EffectDispatcher;
class TransformComponent;

// ============================================================
// 追従・継続再生するGPUパーティクル1件ぶんを再生するコンポーネント(1エフェクト=1GameObject)。
// 粒子はEffectDispatcherから借り、位置・寿命はこのオブジェクトが持つ。描画はDispatcherのキューへ積む。
// 更新はタイムスケールの影響を受けない(SceneContextの生のdeltaTimeで進める)。
// ============================================================
class ParticleEffectComponent : public ComponentBase, public IRenderable
{
public:
	struct Config
	{
		std::string			name;				// エフェクト名またはグループ名
		Handle<GameObject>	follow;				// 指定時はその位置へ追従し、死んだら即座に終了する
		Math::Vector3		direction = Math::Vector3::Zero;
		bool				loop = false;		// 継続/リピート再生。Stopか追従先の死亡で終わる
		float				maxDuration = 0.0f;	// >0: この秒数で発生を止める(0なら定義のMaxDurationを使う)
		float				convergeDuration = 0.0f;	// >0: 単発で全粒子がこの秒数ちょうどで収束し、追従先の移動に粒子ごと追従する
		float				spawnSpread = 0.0f;
	};

	explicit ParticleEffectComponent(GameObject* owner) : ComponentBase(owner) {}

	void SetConfig(const Config& config) { config_ = config; }

	void Awake() override;
	void Update(float deltaTime) override;

	void DrawEffect() override { Submit(ParticleDrawPass::Default); }
	void DrawBright() override { Submit(ParticleDrawPass::Bright); }

	// 新規発生を止め、残りの粒子が尽きたら終了する
	void RequestStop();

	// 残りの粒子ごと即座に終了する
	void Cancel() { Finish(); }

private:
	void Submit(ParticleDrawPass pass);
	void Finish();

	Config							config_;
	std::vector<EffectInstance>		instances_;
	std::vector<std::string>		names_;
	EffectDispatcher*				dispatcher_ = nullptr;
	TransformComponent*				transform_ = nullptr;

	Math::Vector3	lastPosition_ = Math::Vector3::Zero;
	bool	hasFollow_ = false;
	bool	carryParticles_ = false;	// 追従先の移動量を粒子ごと平行移動する(単発の収束エフェクト)
	bool	emitting_ = false;			// 継続発生中
	float	maxDurationRemaining_ = -1.0f;	// 0以上なら残り秒数で発生を止める
	float	lifeRemaining_ = -1.0f;			// 0以上なら残り秒数で終了(単発の収束エフェクト)
	bool	finished_ = false;
};
