#pragma once
#include "../../../Tags/IRenderStateModifier.h"
#include "../../../Tags/IRenderable.h"
#include "Framework/Shader/PostProcessShader/FluidSimulator.h"	// includeパスは配置に合わせて調整
#include "Application/Core/EventBus/Events/EffectEvents.h"

// 床の墨の設定。ワールドXZの範囲と、床の高さ等(未指定のキーは初期値)
struct FluidFloorConfig
{
	float originX = 0.0f;		// 流体マップのワールドXZ最小値
	float originZ = 0.0f;
	float sizeX = 100.0f;		// 流体マップのワールドXZの大きさ
	float sizeZ = 100.0f;
	float floorY = 0.0f;		// 床の高さ
	float floorBand = 0.05f;	// 床とみなす高さの幅
	float absorb = 3.5f;		// 墨の濃さ
	int   simWidth = 256;		// 流体の格子の幅
	int   sourceCount = 6;		// 墨の湧き点の数
	float rippleSpeed = 2.5f;	// 波紋の広がる速さ(m/秒)
	float rippleLife = 1.2f;	// 波紋の寿命(秒)
	float rippleWidth = 0.3f;	// 波紋の山の幅(m)
	std::string rippleEffectId = "FootDust";	// このIDのエフェクトが出た位置から波紋を出す(空なら出さない)
};

// 付けたGameObject(ステージ)の床へ、墨の流体を描く。流体の更新(PreDraw)と、Litパス中だけの適用(Apply/Restore)を担う。
// 同じGameObjectのModelRenderComponentより前にAddComponentすること(modifiers_に収集されるため)。
class FluidFloorComponent : public ComponentBase, public IRenderable, public IRenderStateModifier
{
public:
	FluidFloorComponent(GameObject* owner, const FluidFloorConfig& config)
		: ComponentBase(owner), simWidth_(config.simWidth), sourceCount_(config.sourceCount), rippleEffectId_(config.rippleEffectId)
	{
		params_.MapOrigin = { config.originX, config.originZ };
		params_.MapSize = { config.sizeX, config.sizeZ };
		params_.Absorb = config.absorb;
		params_.FloorY = config.floorY;
		params_.FloorBand = config.floorBand;
		params_.RingSpeed = config.rippleSpeed;
		params_.RingLife = config.rippleLife;
		params_.RingWidth = config.rippleWidth;
	}

	void Awake() override
	{
		assert(params_.MapSize.x > 0.0f && params_.MapSize.y > 0.0f);

		// 格子はマップの縦横比に合わせ(テクセルがワールドで正方形になる)、床モードで動かす
		FluidSimulator::FloorSettings floor;
		floor.worldWidth = params_.MapSize.x;
		floor.sourceCount = sourceCount_;
		fluid_.Init(simWidth_, params_.MapSize.x / params_.MapSize.y, &floor);

		// 足音のFootDustなど、指定IDのエフェクトが出た位置から波紋を出す
		if (!rippleEffectId_.empty())
		{
			rippleSub_ = GetOwner()->GetContext()->eventBus->SubscribeScoped<Events::GenericEffectSpawn>(
				[this](const Events::GenericEffectSpawn& e) { if (e.Id == rippleEffectId_) { AddRipple(e.Position); } });
		}
	}

	// Stepは描画フェーズでしか呼べないため、ここでは経過時間を溜めるだけ
	void PostUpdate(float dt) override
	{
		dt_ += dt;
		time_ += dt;
		params_.Time = time_;
	}

	// 全ての描画より前に、流体を1フレーム進める
	void PreDraw() override
	{
		fluid_.Step(dt_);
		dt_ = 0.0f;
		density_ = fluid_.GetDensityTexture();
	}

	// 踏んだ位置(ワールド)から波紋を出す。strengthは1が標準。古い波紋から順に上書きする
	void AddRipple(const Math::Vector3& worldPos, float strength = 1.0f)
	{
		if (strength <= 0.0f) { return; }

		params_.Rings[nextRing_] = { worldPos.x, worldPos.z, time_, strength };
		nextRing_ = (nextRing_ + 1) % static_cast<int>(std::size(params_.Rings));
	}

	void Apply(KdStandardShader& shader) const override
	{
		if (density_) { shader.SetFluidFloor(*density_, params_); }
	}

	void Restore(KdStandardShader& shader) const override { shader.ClearFluidFloor(); }

private:
	KdStandardShader::cbFluidFloor params_;
	int simWidth_ = 256;
	int sourceCount_ = 6;
	std::string rippleEffectId_;

	FluidSimulator fluid_;
	std::shared_ptr<KdTexture> density_;	// 今フレームの読み側(Stepのたびに入れ替わる)
	float dt_ = 0.0f;						// 前回のStepからの経過時間
	float time_ = 0.0f;						// 波紋の開始時刻の基準
	int nextRing_ = 0;

	ScopedSubscriber rippleSub_;
};
