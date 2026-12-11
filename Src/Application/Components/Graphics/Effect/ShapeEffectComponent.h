#pragma once
#include "../../Tags/IRenderable.h"
#include "Application/Effect/Shape/ShapeEffectInstance.h"

class ShapeEffectDispatcher;
class TransformComponent;

// ============================================================
// 一枚テクスチャエフェクト1個ぶんを再生するコンポーネント(1エフェクト=1GameObject)。
// 位置・向きは同一オブジェクトのTransformComponentから取り、
// 時間はオブジェクトのタイムスケールに従って進む。描画はDispatcherのキューへ積む。
// ============================================================
class ShapeEffectComponent : public ComponentBase, public IRenderable
{
public:
	struct Config
	{
		std::string	name;					// shapeeffectmapの定義名
		bool		autoPlay = true;
		bool		loop = false;
		bool		destroyOnFinish = true;	// 終了時にオブジェクトごと破棄する
		float		maxDuration = 0.0f;		// 0より大きければ、この秒数で強制終了
		float		scale = 1.0f;			// 位置・大きさへの一様倍率
		Handle<GameObject> follow;			// 指定時はその位置へ追従し、死んだら終了する
	};

	explicit ShapeEffectComponent(GameObject* owner) : ComponentBase(owner) {}

	void SetConfig(const Config& config) { config_ = config; }

	void Awake() override;
	void Update(float deltaTime) override;

	void DrawEffect() override { Submit(ParticleDrawPass::Default); }
	void DrawBright() override { Submit(ParticleDrawPass::Bright); }

	void Play() { instance_.SetTime(0.0f); elapsed_ = 0.0f; playing_ = true; }
	void Stop() { Finish(); }
	bool IsPlaying() const { return playing_; }

private:
	void Submit(ParticleDrawPass pass);
	void Finish();

	Config					config_;
	ShapeEffectInstance		instance_;
	ShapeEffectDispatcher*	dispatcher_ = nullptr;
	TransformComponent*		transform_ = nullptr;

	bool	hasFollow_ = false;
	float	elapsed_ = 0.0f;	// maxDuration判定用の経過秒
	bool	playing_ = false;
};
