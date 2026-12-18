

#pragma once
#include "Application/Definitions/Character/Player/PlayerCombatTypes.h"
#include "Application/Definitions/Character/Player/PlayerInputTypes.h"
#include "Application/Definitions/Character/Common/StateMachine/StateMachine.h"
#include "Application/Definitions/Character/Common/StateMachine/StateWithData.h"
#include "Application/Components/GamePlay/Character/Common/AttackTimeline.h"
#include "PlayerStateTraits.h"

// 前方宣言
struct PlayerStateContext;

// ============================================================
// IPlayerState
// 共通StateMachine基盤(IState<PlayerStateContext>)に、
// プレイヤー戦闘特有の問い合わせ(具体フェーズ・遷移可否・ジャスト判定)を
// 追加した軽量Stateパターンのインターフェース。GameObjectにはアタッチせず、
// PlayerStatusController内部でインスタンスとして保持される。
// ============================================================
class IPlayerState : public IState<PlayerStateContext> {
public:
	// 現在の具体的なフェーズと経過時間を返す
	virtual CombatState GetDetailedState() const = 0;
	virtual float GetElapsed() const = 0;

	// 遷移時に適用される静的な性質。既定は拘束状態なので、動けるStateだけ上書きする。
	virtual PlayerStateTraits Traits() const { return {}; }

	// 次のアクションへの遷移可否（デフォルトは不可）。
	// Guardもここに揃え、呼び出し側でCombatStateを直接判定しないようにする。
	virtual bool CanStartAttack(const PlayerStateContext* ctx) const { return false; }
	virtual bool CanStartEvade(const PlayerStateContext* ctx) const { return false; }
	virtual bool CanStartGuard(const PlayerStateContext* ctx) const { return false; }
	virtual bool CanStartMove(const PlayerStateContext* ctx) const { return false; }

	// ガードキーを離した際に即座に解除してよいか(デフォルトは常に許可)。
	// StateGuardがパリィ成功演出中だけfalseを返し、演出を強制的に
	// 見せ切る。
	virtual bool CanReleaseGuard(const PlayerStateContext* ctx) const { return true; }

	// 入力ディスパッチャ向けの統一窓口。個別のCanStartXxxへ振り分けるだけ。
	bool Allows(PlayerAction action, const PlayerStateContext* ctx) const {
		switch (action) {
		case PlayerAction::Attack: return CanStartAttack(ctx);
		case PlayerAction::Evade:  return CanStartEvade(ctx);
		case PlayerAction::Guard:  return CanStartGuard(ctx);
		case PlayerAction::Charge: return CanStartAttack(ctx) && CanStartGuard(ctx);
		case PlayerAction::Move:   return CanStartMove(ctx);
		case PlayerAction::Fatality: return CanStartAttack(ctx);
		}
		return false;
	}

	// ジャスト判定の問い合わせ（該当するStateのみがオーバーライドしてtrueを返す）
	virtual bool IsInvincible(const PlayerStateContext* ctx) const { return false; }
	virtual bool IsInJustEvadeWindow(const PlayerStateContext* ctx) const { return false; }
	virtual bool IsInParryWindow(const PlayerStateContext* ctx) const { return false; }
};

// 自分用のデータ構造体をメンバに持つStateの共通基底(実体は敵と共通のStateWithData)。
// データはSetData()で注入し、Stateはdata_を直接参照する。
template<class TData>
using DataState = StateWithData<IPlayerState, TData>;

class StateNone : public IPlayerState {
public:
	// Noneに戻った瞬間、現在の入力状態に合わせてIdle/Walk/Runへ
	// アニメーションを同期し直す(行動中ずっと同じ入力のままだった場合の
	// 固まり対策。詳細はPlayerStatusController::RefreshMovementAnimation参照)。
	void Enter(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override { return CombatState::None; }
	float GetElapsed() const override { return 0.0f; }

	PlayerStateTraits Traits() const override
	{
		PlayerStateTraits t;
		t.movementEnabled = true;
		t.facing = PlayerFacingMode::Movement;
		return t;
	}

	// None状態からは何でも出せる
	bool CanStartAttack(const PlayerStateContext* ctx) const override { return true; }
	bool CanStartEvade(const PlayerStateContext* ctx) const override { return true; }
	bool CanStartGuard(const PlayerStateContext* ctx) const override { return true; }
};

class StateAttack : public DataState<AttackStateData> {
public:
	void Enter(PlayerStateContext* ctx) override;
	void Update(PlayerStateContext* ctx, float deltaTime) override;
	void Exit(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override { return ToCombatState(timeline_.GetPhase()); }
	float GetElapsed() const override { return timeline_.GetElapsed(); }

	PlayerStateTraits Traits() const override
	{
		PlayerStateTraits t;
		t.facing = PlayerFacingMode::AttackTarget;
		t.startsCombo = true;
		t.opensComboWindowOnReturn = true;
		return t;
	}

	// Recovery中の一定タイミングを過ぎたら、回避だけでなく次の攻撃
	// (コンボ)によるキャンセルも許可する。
	bool CanStartAttack(const PlayerStateContext* ctx) const override;
	bool CanStartEvade(const PlayerStateContext* ctx) const override;
	bool CanStartGuard(const PlayerStateContext* ctx) const override;
	bool CanStartMove(const PlayerStateContext* ctx) const override;

private:
	// AttackChargeの更新。入力の離しで溜め完了ならWindupへ、早離しなら失敗技へ遷移する。
	void UpdateCharge(PlayerStateContext* ctx, const AttackData& data);
	void BeginWindup(PlayerStateContext* ctx, const AttackData& data);

	// 進行(局面と経過秒)は敵と共通のAttackTimelineが持つ。
	AttackTimeline timeline_;

	// ルートモーション踏み込みの距離スケールをクランプする範囲。
	// 敵が遠すぎる/近すぎる場合に不自然な速度で動くのを防ぐ安全弁で、
	// 技ごとの調整値ではないためここに定数として持つ。
	static constexpr float kMinRootMotionWarpScale = 0.1f;
	static constexpr float kMaxRootMotionWarpScale = 1.8f;
};


class StateEvade : public DataState<EvadeData> {
public:
	// 入力方向(実行時入力)。静的な回避データはSetData()で渡す。
	void Setup(const Math::Vector3& direction) { direction_ = direction; }

	void Enter(PlayerStateContext* ctx) override;
	void Update(PlayerStateContext* ctx, float deltaTime) override;
	void Exit(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override { return phase_; }
	float GetElapsed() const override { return elapsed_; }

	bool IsInJustEvadeWindow(const PlayerStateContext* ctx) const override;
	bool IsInvincible(const PlayerStateContext* ctx) const override;

private:
	CombatState phase_ = CombatState::Evade;
	float elapsed_ = 0.0f;
	Math::Vector3 direction_ = Math::Vector3::Zero;
};


class StateGuard : public DataState<GuardData> {
public:
	void SetUp(PlayerStateContext* ctx);
	void Enter(PlayerStateContext* ctx) override;
	void Update(PlayerStateContext* ctx, float deltaTime) override;
	void Exit(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override { return CombatState::Guard; }
	float GetElapsed() const override { return elapsed_; }

	bool IsInParryWindow(const PlayerStateContext* ctx) const override;

	// パリィ成功演出中はガードキーを離しても解除させない(強制的に見せ切る)。
	bool CanReleaseGuard(const PlayerStateContext* ctx) const override;

	bool CanStartAttack(const PlayerStateContext* ctx) const override;
	bool CanStartEvade(const PlayerStateContext* ctx) const override;
	bool CanStartGuard(const PlayerStateContext* ctx) const override;
	bool CanStartMove(const PlayerStateContext* ctx) const override;

	// HitReactionComponent(IHitReactionQuery経由、PlayerStatusController::
	// NotifyParrySuccess/NotifyGuardHit)から呼ばれる通知。
	void ParrySuccess(PlayerStateContext* ctx);
	void GuardHit(PlayerStateContext* ctx);

	// ガードキーを離したときに呼ぶ。終了アニメーションを再生し、
	// endDuration後にUpdate()でNoneへ戻る。
	void RequestRelease(PlayerStateContext* ctx);

private:
	// パリィはGuard内のサブフェーズ。NotifyParrySuccess()で始まり、
	// parrySuccessDuration秒でNormalBlockに戻る。
	enum class GuardPhase { JustWindow, NormalBlock, ParrySuccess, Release };
	GuardPhase GetGuardPhase(const PlayerStateContext* ctx) const;

	// パリィ成功/ガードヒットの単発リアクション再生が終わった後、
	// 継続姿勢のLoopアニメーションへ明示的に再生し直すためのヘルパー。
	void ResumeLoopAnimation(PlayerStateContext* ctx);



	float elapsed_ = 0.0f;

	// 構え動作(animationName)の単発再生が終わり、継続姿勢のLoop
	// アニメーションへ切り替え済みかどうか。
	bool hasEnteredLoop_ = false;

	bool parrySucceeded_ = false;
	float parrySuccessElapsed_ = 0.0f;

	// パリィ成功と異なりゲームプレイ上の制約(CanReleaseGuard/CanStartAttack)
	// には影響させない、ガードヒットのアニメーション再生専用のフラグ。
	bool isReactingToGuardHit_ = false;
	float guardHitElapsed_ = 0.0f;

	// ガード解除要求を受けてから、終了アニメーション(endAnimationName)を
	// 再生し終えるまでの間だけtrue。この間はStart/Loop/各リアクションの
	// 更新を止め、endDuration経過を待つだけの状態になる。
	bool isReleasing_ = false;
	float releaseElapsed_ = 0.0f;

	ScopedSubscriber HitReactionSub_;
};


// Attack+Guard同時押し中
class StateCharge : public DataState<ChargeData> {
public:
	void Enter(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override { return CombatState::AttackCharge; }
	float GetElapsed() const override { return 0; }
};


class StateStagger : public DataState<StaggerData> {
public:
	// 怯み/ダウンの種別だけを受け取る。Reaction/Recoveryの秒数は
	// StaggerData(small/large)側の値を使う(Enter()で読み込む)。
	void Setup(bool isLarge) { isLarge_ = isLarge; }

	void Enter(PlayerStateContext* ctx) override;
	void Update(PlayerStateContext* ctx, float deltaTime) override;
	void Exit(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override {
		return isLarge_ ? CombatState::StaggerLarge : CombatState::StaggerSmall;
	}
	float GetElapsed() const override { return elapsed_; }

	// Recovery中、一定タイミングを過ぎたらEvade/移動によるキャンセルを許可する
	// (StateAttack::CanStartEvade/CanStartMoveと同じ考え方)。
	bool CanStartEvade(const PlayerStateContext* ctx) const override;
	bool CanStartMove(const PlayerStateContext* ctx) const override;

private:
	enum class Phase { Reaction, Recovery };
	Phase phase_ = Phase::Reaction;

	// isLarge_に応じてsmall/largeどちらのデータを見るかをまとめるヘルパー。
	const StaggerPhaseData& GetPhaseData(const PlayerStateContext* ctx) const;

	bool isLarge_ = false;
	float reactionDuration_ = 0.0f;
	float elapsed_ = 0.0f;
};


// 死亡状態。CanStart*は全てfalseのままで、入力でも移動キャンセルでも抜けられない終端State。
class StateDead : public DataState<DeadData> {
public:
	void Enter(PlayerStateContext* ctx) override;
	void Update(PlayerStateContext* ctx, float deltaTime) override;
	void Exit(PlayerStateContext* ctx) override;

	CombatState GetDetailedState() const override { return CombatState::Dead; }
	float GetElapsed() const override { return elapsed_; }

	// 死体への追加被弾を無効化する。
	bool IsInvincible(const PlayerStateContext* ctx) const override { return true; }

private:
	float elapsed_ = 0.0f;
	bool reloadRequested_ = false;
};


