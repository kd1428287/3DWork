#pragma once
#include <cstdint>
#include <vector>
#include "Application/Definitions/Character/Common/StateMachine/StateMachine.h"
#include "TutorialContext.h"
#include "TutorialTypes.h"

// 共通のIStateに完了判定を追加。遷移はTutorialManagerだけが行う。
// 各Stateは、開始時に達成条件の画面と全体停止の説明を出し、説明が閉じてから課題(敵・トリガーの生成)を始める。
class ITutorialState : public IState<TutorialContext> {
public:
	virtual bool IsCompleted() const = 0;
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

// 生成した敵のHP0(Down)で撃破とみなし、全員撃破で完了(攻撃練習と総合練習で共用)
class StateDefeatEnemies : public ITutorialState {
public:
	explicit StateDefeatEnemies(const DefeatEnemiesData& data) : data_(data) {}

	void Enter(TutorialContext* ctx) override;
	void Update(TutorialContext* ctx, float deltaTime) override;
	void Exit(TutorialContext* ctx) override;

	bool IsCompleted() const override { return isCleared_; }

private:
	struct TrackedEnemy
	{
		Handle<GameObject> handle;
		ScopedSubscriber downSub; // 敵のローカルバスのDown購読
		bool isDown = false;
		bool isKilled = false;    // 撃破処理済み(以後は敵自身が死亡演出後に消える)
	};

	void SpawnEnemies(TutorialContext* ctx);
	void Track(Handle<GameObject> enemy);
	void OnEnemyDown(const Handle<GameObject>& enemy);

	DefeatEnemiesData data_;
	bool isCleared_ = false;
	bool isSpawned_ = false;
	std::vector<TrackedEnemy> enemies_;
};

// パリィを規定回数成功させると完了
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
	void ReleasePause(TutorialContext* ctx);
	// 合図中だけ、ガード以外の入力を封じる/戻す
	void SetPromptInputLock(bool locked);
	bool ShouldPause() const;
	void NotifyParrySuccess();

	ParryData data_;
	Phase phase_ = Phase::Intro;
	int successCount_ = 0;
	int failStreak_ = 0;	// 連続失敗の回数
	int promptCount_ = 0;	// 停止して合図を出した回数
	float resolveTimer_ = 0.0f;
	float imminentTime_ = 0.0f;	// 予告時点の、判定発生までの残り時間
	float approachTimer_ = 0.0f;	// 合図を出すまでの残り時間
	bool isCompleted_ = false;
	Handle<GameObject> enemy_ = Handle<GameObject>();
	uint64_t pauseId_ = 0;	// 敵の時間停止要求のid(0なら停止していない)

	// イベントのコールバックはフラグを立てるだけにし、処理はUpdateで行う
	bool attackImminent_ = false;
	bool parried_ = false;
	bool guarded_ = false;
	bool inputRestricted_ = false;	// ガード以外の入力を封じている間true

	ScopedSubscriber imminentSub_;   // 敵のAttackImminent
	ScopedSubscriber deflectedSub_;  // 敵のAttackDeflected(パリィ成功)
	ScopedSubscriber guardSub_;      // プレイヤーのHitReaction(通常ガード)
};
