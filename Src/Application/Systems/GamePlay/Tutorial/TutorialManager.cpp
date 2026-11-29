#include "TutorialManager.h"
#include "Application/Factories/Prefab/PrefabSpawner.h"
#include "Application/Components/GamePlay/Character/Common/HealthComponent.h"

namespace
{
	// チュートリアル中にプレイヤーが倒れないためのHP下限
	constexpr float kPlayerMinHealth = 1.0f;

	// 未登録idは生成時に無効なHandleになるので、構築時に警告する
	void WarnIfUnregistered(const PrefabSpawner* spawner, const std::string& id)
	{
		if (spawner == nullptr || spawner->Contains(id)) return;
		OutputDebugStringA(("Tutorial: prefab id not registered: " + id + "\n").c_str());
	}
}

void TutorialManager::Initialize(const TutorialContext& context, const TutorialConfig& config)
{
	Finalize();
	ctx_ = context;
	ctx_.guide = &guide_;
	isFinished_ = false;
	started_ = false;
	transitionDelay_ = config.transitionDelay;
	waitTimer_ = 0.0f;
	SetPlayerMinHealth(kPlayerMinHealth);

	if (ctx_.sceneBus) {
		guide_.Initialize(*ctx_.sceneBus);
		guideReady_ = true;
	}
	BuildStates(config);
	// 最初のStateは初回のUpdateで開始する(入力ロックなどの購読が各コンポーネントのAwake後に揃うため)
}

void TutorialManager::Update(float deltaTime)
{
	if (isFinished_) return;

	if (guideReady_) guide_.Update(deltaTime);

	if (!started_) {
		started_ = true;
		ChangeState(0);
		return;
	}

	ITutorialState* current = stateMachine_.Current();
	if (current == nullptr) return;

	// 完了後はStateを更新せず、待ち時間だけ進める
	if (!current->IsCompleted()) stateMachine_.Update(&ctx_, deltaTime);
	if (!current->IsCompleted()) return;

	waitTimer_ += deltaTime;
	if (waitTimer_ >= transitionDelay_) ChangeState(currentIndex_ + 1);
}

void TutorialManager::Finalize()
{
	stateMachine_.TransitionTo(&ctx_, nullptr); // 現在のStateのExitを呼ぶ
	states_.clear();

	if (guideReady_) {
		guide_.Finalize(); // 停止・入力ロックの解除と購読解除
		guideReady_ = false;
	}
	SetPlayerMinHealth(0.0f); // HP下限を解除する
}

void TutorialManager::BuildStates(const TutorialConfig& config)
{
	for (const EnemySpawnData& e : config.attack.enemies) WarnIfUnregistered(ctx_.prefabSpawner, e.prefabId);
	WarnIfUnregistered(ctx_.prefabSpawner, config.parry.enemy.prefabId);
	for (const EnemySpawnData& e : config.finalBattle.enemies) WarnIfUnregistered(ctx_.prefabSpawner, e.prefabId);

	// TODO: StateReachAreaは到達トリガーのPrefab作成後に有効にする
	//states_.push_back(std::make_unique<StateReachArea>(config.move));
	states_.push_back(std::make_unique<StateDefeatEnemies>(config.attack));
	states_.push_back(std::make_unique<StateParry>(config.parry));
	states_.push_back(std::make_unique<StateDefeatEnemies>(config.finalBattle));
}

void TutorialManager::ChangeState(std::size_t index)
{
	if (index >= states_.size()) {
		Finish();
		return;
	}
	currentIndex_ = index;
	waitTimer_ = 0.0f;
	stateMachine_.TransitionTo(&ctx_, states_[currentIndex_].get());
}

void TutorialManager::Finish()
{
	if (isFinished_) return; // 遷移要求の多重発行を防ぐ
	isFinished_ = true;
	stateMachine_.TransitionTo(&ctx_, nullptr);

	// スキップで説明の途中だった場合に、停止と入力ロックを残さない
	if (guideReady_ && guide_.IsRunning()) guide_.Cancel();
	// シーン遷移はTutorialSceneがIsFinished()を見て要求する
}

void TutorialManager::SetPlayerMinHealth(float value)
{
	if (ctx_.player == nullptr) return;
	if (HealthComponent* health = ctx_.player->GetComponent<HealthComponent>()) {
		health->SetMinHealth(value);
	}
}
