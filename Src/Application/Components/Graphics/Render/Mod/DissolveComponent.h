#pragma once
// 配置先: Render/Mod/DissolveComponent.h
#include "../../../Tags/IRenderStateModifier.h"

// ============================================================
// 完了通知イベント(EventBus用)。
// ※ 既存のEvents(EffectEvents.h等)の定義スタイルに合わせて、
//    基底(Event)の継承方法・置き場所を調整すること。
// ============================================================
namespace Events
{
	struct DissolveFinished : public Event
	{
		GameObject* owner = nullptr;	// ディゾルブが終わったGameObject
		bool appeared = false;			// false=消え切った / true=出現し切った
	};
}

// Prefab/JSONから受け取る設定(paramsのキー名はメンバ名と同じ)
struct DissolveConfig
{
	float			duration = 1.5f;				// 消え切る(出現し切る)までの秒数
	float			edgeRange = 0.04f;				// 縁(発光帯)の太さ 0〜1
	Math::Vector3	edgeColor = { 0.0f, 1.0f, 1.0f };	// 縁の発光色(HDR。加算される)
	std::string		noiseTexturePath;				// 空ならKdStandardShader既定のマスクを使う
	bool			playAppearOnAwake = false;		// trueなら生成時に出現演出を再生する(スポーン用)
};

// ============================================================
// 付けたGameObjectのモデルを、ノイズマスクでディゾルブ(消滅/出現)させる。
//
// ・進行度(0=通常 1=完全に消えた)の管理と、描画時のシェーダーへの受け渡しだけを担う。
//   死亡判定や消えた後の破棄は知らない(DissolveFinishedイベントで通知するのみ)。
// ・OutlineRenderComponent / AuraRenderComponentは、同じGameObjectのこのコンポーネントを
//   自分で探して追従する(modifierを通らない描画のため)。
// ・ModelRenderComponentが全パス(Lit/影/キャラ影)でApply()を呼ぶため、
//   影も本体と同じ閾値で消える。
// ・ModelRenderComponentはAwake時に1回だけmodifierを収集するので、
//   死亡時にAddComponent/SetEnabledせず、Prefabで最初から付けておくこと。
//   (非再生中はprogress_=0でApply()が即returnするためコストはほぼ無い)
// ・同じGameObjectのModelRenderComponentより前にAddComponentすること。
// ============================================================
class DissolveComponent : public ComponentBase, public IRenderStateModifier
{
public:
	using Config = DissolveConfig;

	explicit DissolveComponent(GameObject* owner) : ComponentBase(owner) {}

	void SetConfig(const Config& config)
	{
		duration_ = std::max(config.duration, 0.001f);
		edgeRange_ = std::clamp(config.edgeRange, 0.0f, 1.0f);
		edgeColor_ = config.edgeColor;
		playAppearOnAwake_ = config.playAppearOnAwake;
		tex_ = config.noiseTexturePath.empty()
			? nullptr
			: KdAssets::Instance().m_textures.GetData(config.noiseTexturePath);
	}

	// 生成直後の1フレーム目から隠した状態で始める(Awakeは最初の描画より前に呼ばれる)
	void Awake() override
	{
		if (playAppearOnAwake_) { PlayAppear(); }
	}

	//------------------------------------------------
	// 操作
	//------------------------------------------------
	// 現在の進行度から消滅へ向かう(死亡演出など)
	void Play()
	{
		direction_ = 1.0f;
		playing_ = progress_ < 1.0f;
	}
	// 完全に消えた状態から出現させる(スポーン演出など)
	void PlayAppear()
	{
		progress_ = 1.0f;
		direction_ = -1.0f;
		playing_ = true;
	}
	// 通常表示に戻す
	void Reset()
	{
		progress_ = 0.0f;
		playing_ = false;
	}
	// 演出側から直接制御したい場合(自動進行は止まる)
	void SetProgress(float progress)
	{
		progress_ = std::clamp(progress, 0.0f, 1.0f);
		playing_ = false;
	}

	//------------------------------------------------
	// 取得(OutlineRenderComponent / AuraRenderComponentから参照する)
	//------------------------------------------------
	float GetProgress() const { return progress_; }
	bool IsPlaying() const { return playing_; }
	bool IsFullyDissolved() const { return progress_ >= 1.0f; }
	// 見えている度合い(1=通常 0=消えた)。オーラなど、UVマスクを使えない描画の薄め率に使う
	float GetVisibility() const { return 1.0f - progress_; }

	// 時間を進め、終端に着いたら完了イベントを1回だけ流す
	void Update(float deltaTime) override
	{
		if (!playing_) { return; }
		progress_ += direction_ * deltaTime / duration_;
		const bool reachedEnd = (direction_ > 0.0f) ? (progress_ >= 1.0f) : (progress_ <= 0.0f);
		progress_ = std::clamp(progress_, 0.0f, 1.0f);
		if (!reachedEnd) { return; }
		playing_ = false;
		Events::DissolveFinished e;
		e.owner = GetOwner();
		e.appeared = (direction_ < 0.0f);
		// Diedと同じく、ローカル(自分宛て)とシーン(全体)の両方へ通知する
		GetOwner()->GetLocalEventBus().Publish(e);
		GetOwner()->GetSceneEventBus().Publish(e);
	}

	//------------------------------------------------
	// IRenderStateModifier
	//------------------------------------------------
	void Apply(KdStandardShader& shader) const override
	{
		if (progress_ <= 0.0f) { return; }	// 非再生中はコストゼロ
		shader.SetDissolve(GetThreshold(), &edgeRange_, &edgeColor_);
		if (tex_) { shader.SetDissolveTexture(*tex_); }
	}
	void Restore(KdStandardShader& shader) const override
	{
		// 定数バッファはDrawModel後に自動で初期値へ戻る。戻すのはt11のグローバル状態だけ
		if (progress_ > 0.0f && tex_) { shader.ResetDissolveTexture(); }
	}

	// 縁の発光なしでマスクだけ適用する(OutlineRenderComponent用。輪郭線が光らないようにする)
	void ApplyMaskOnly(KdStandardShader& shader) const
	{
		if (progress_ <= 0.0f) { return; }
		const float noEdge = 0.0f;
		shader.SetDissolve(GetThreshold(), &noEdge);
		if (tex_) { shader.SetDissolveTexture(*tex_); }
	}

private:
	// 縁の帯[閾値, 閾値+edgeRange)が、進行度1で完全に範囲外へ出るようにリマップする
	float GetThreshold() const { return progress_ * (1.0f + edgeRange_); }

	float			duration_ = 1.5f;
	float			edgeRange_ = 0.04f;
	Math::Vector3	edgeColor_ = { 0.0f, 1.0f, 1.0f };
	std::shared_ptr<KdTexture> tex_;	// nullなら既定のディゾルブテクスチャ

	float	progress_ = 0.0f;	// 0=通常 1=完全に消えた
	float	direction_ = 1.0f;	// +1=消える -1=出現する
	bool	playing_ = false;
	bool	playAppearOnAwake_ = false;
};
