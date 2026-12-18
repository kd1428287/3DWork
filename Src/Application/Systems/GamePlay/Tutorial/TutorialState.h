#pragma once
#include <cstdint>
#include "Application/Definitions/Character/Common/StateMachine/StateMachine.h"
#include "TutorialContext.h"
#include "TutorialTypes.h"

// 共通のIStateに完了判定を追加。遷移はTutorialManagerだけが行う。
// 各Stateは、開始時に達成条件の画面と全体停止の説明を出し、説明が閉じてから課題を始める。
class ITutorialState : public IState<TutorialContext> {
public:
	virtual bool IsCompleted() const = 0;

protected:
	void ResetAttackTimer() { attackTimer_ = 0.0f; }
	// delay秒が経過したら敵の攻撃を解禁する(負なら何もしない)
	void UpdateAttackUnlock(TutorialContext* ctx, float deltaTime, float delay);

private:
	float attackTimer_ = 0.0f;
};

// 指定位置のトリガーへプレイヤーが触れると完了
class StateReachArea : public ITutorialState {
public:
	explicit StateReachArea(const ReachAreaData& data) : data_(data) {}

	void Enter(TutorialContext* ctx) override;
	void Update(TutorialContext* ctx, float deltaTime) override;
	void Exit(TutorialContext* ctx) override;

	bool IsCompleted() const override { return isReached_; }

private:
	void SpawnTrigger(TutorialContext* ctx);

	ReachAreaData data_;
	bool isReached_ = false;
	bool isSpawned_ = false;
	Handle<GameObject> trigger_;
	ScopedSubscriber reachedSub_; // シーンバスのPlayerReached購読
};

// 共通の敵との戦闘。目標は最初の被弾(攻撃練習)か撃破(総合練習)
class StateEnemyBattle : public ITutorialState {
public:
	enum class Goal { FirstHit, Defeat };

	StateEnemyBattle(const BattleData& data, Goal goal) : data_(data), goal_(goal) {}

	void Enter(TutorialContext* ctx) override;
	void Update(TutorialContext* ctx, float deltaTime) override;
	void Exit(TutorialContext* ctx) override;

	bool IsCompleted() const override { return isCompleted_; }

private:
	BattleData data_;
	Goal goal_;
	bool isCompleted_ = false;
	bool isHit_ = false;
	bool isWatching_ = false; // 被弾の購読を済ませたか
	ScopedSubscriber hitSub_; // 敵のDamageTaken(被弾)
};

// パリィを規定回数成功させるか、敵が死亡すると完了
class StateParry : public ITutorialState {
public:
	explicit StateParry(const ParryData& data) : data_(data) {}

	void Enter(TutorialContext* ctx) override;
	void Update(TutorialContext* ctx, float deltaTime) override;
	void Exit(TutorialContext* ctx) override;

	bool IsCompleted() const override { return isCompleted_; }

private:
	// Intro: 説明待ち / WaitAttack: 敵の攻撃待ち / Approach: 合図を出す時刻まで待つ / Prompt: 敵を止めてガード入力待ち / Resolve: 攻撃の成否待ち
	enum class Phase { Intro, WaitAttack, Approach, Prompt, Resolve };

	void BeginBattle(TutorialContext* ctx);
	void UpdateWaitAttack(TutorialContext* ctx);
	void UpdateApproach(TutorialContext* ctx, float deltaTime);
	void UpdatePrompt(TutorialContext* ctx);
	void UpdateResolve(TutorialContext* ctx, float deltaTime);
	void BeginPrompt(TutorialContext* ctx);
	void BeginResolve();
	void EnterWaitAttack();
	// 合図中だけ、ガード以外の入力を封じる/戻す
	void SetPromptInputLock(bool locked);
	bool ShouldPause() const;
	void NotifyParrySuccess();
	// 敵の停止・入力ロック・合図を解除する(重ねて呼んでも安全)
	void EndPrompt(TutorialContext* ctx);

	ParryData data_;
	Phase phase_ = Phase::Intro;
	int successCount_ = 0;
	int failStreak_ = 0;	// 連続失敗の回数
	int promptCount_ = 0;	// 停止して合図を出した回数
	float resolveTimer_ = 0.0f;
	float imminentTime_ = 0.0f;	// 予告時点の、判定発生までの残り時間
	float approachTimer_ = 0.0f;	// 合図を出すまでの残り時間
	bool isCompleted_ = false;
	uint64_t pauseId_ = 0;	// 敵の時間停止要求のid(0なら停止していない)

	// イベントのコールバックはフラグを立てるだけにし、処理はUpdateで行う
	bool attackImminent_ = false;
	bool parried_ = false;
	bool guarded_ = false;
	bool inputRestricted_ = false;	// ガード以外の入力を封じている間true

	ScopedSubscriber imminentSub_;   // 敵のAttackImminent
	ScopedSubscriber parrySub_;      // 変更: プレイヤーのHitOccurred(type==Parryでパリィ成功。弾かれない攻撃でも届く)
	ScopedSubscriber guardSub_;      // プレイヤーのHitReaction(通常ガード)
};