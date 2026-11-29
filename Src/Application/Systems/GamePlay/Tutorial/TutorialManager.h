#pragma once
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>
#include "TutorialGuide.h"
#include "TutorialState.h"

// チュートリアルの順番と遷移を管理する。TutorialSceneがメンバとして持つ。
class TutorialManager {
public:
	void Initialize(const TutorialContext& context, const TutorialConfig& config);
	void Update(float deltaTime);
	void Finalize(); // シーンの依存が破棄される前に呼ぶ

	void Skip() { Finish(); }
	bool IsFinished() const { return isFinished_; }

	// 説明の表示中はtrue。決定キーとスキップキーの競合を避けるためにシーンが参照する
	bool IsGuideRunning() const { return guide_.IsRunning(); }

private:
	void BuildStates(const TutorialConfig& config);
	void ChangeState(std::size_t index);
	void Finish();
	void SpawnEnemy();
	// HP0または破棄を検知して撃破を確定する(フェーズの切り替え待ち中も行う)
	void UpdateEnemy();
	// 購読とロックオンを解除し、生きていれば破棄する
	void ReleaseEnemy();
	// 攻撃許可が変わったら敵へ通知する
	void SyncEnemyAttack();
	void SetPlayerMinHealth(float value);

	TutorialContext ctx_;
	TutorialGuide guide_;
	bool guideReady_ = false; // guide_.Initialize済みか
	bool started_ = false;    // 最初のStateを開始済みか
	EnemySpawnData enemyData_;
	bool enemySpawned_ = false;
	bool enemyDown_ = false;  // コールバックはフラグを立てるだけにする
	std::optional<bool> sentAttackAllowed_; // 敵へ最後に通知した値(未通知なら空)
	ScopedSubscriber enemyDownSub_; // 敵のDown(HP0)
	std::vector<std::unique_ptr<ITutorialState>> states_;
	std::size_t currentIndex_ = 0;
	bool isFinished_ = false;
	float transitionDelay_ = 0.0f;
	float waitTimer_ = 0.0f; // 現在のStateの完了後の経過時間
	StateMachine<TutorialContext, ITutorialState> stateMachine_;
};
