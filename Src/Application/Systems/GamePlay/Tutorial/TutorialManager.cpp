#include "TutorialManager.h"
#include "Application/Factories/Prefab/PrefabSpawner.h"
#include "Application/Components/GamePlay/Character/Common/HealthComponent.h"
#include "Application/Components/GamePlay/Character/Common/LifeComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerStatusController.h"
#include "Application/Core/EventBus/EventBus.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"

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
	enemyData_ = config.enemy;
	enemySpawned_ = false;
	enemyDown_ = false;
	sentAttackAllowed_.reset();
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

	// 生成直後は敵の購読が揃っていない可能性があるため、生成より前に通知する
	SyncEnemyAttack();

	// 最初の説明が閉じてから敵を出す
	if (!enemySpawned_ && !guide_.IsRunning()) SpawnEnemy();
	UpdateEnemy();

	// 完了後はStateを更新せず、待ち時間だけ進める
	if (!current->IsCompleted()) stateMachine_.Update(&ctx_, deltaTime);
	if (!current->IsCompleted()) return;
	ctx_.attackAllowed = false; // 切り替え待ちの間は攻撃させない

	waitTimer_ += deltaTime;
	if (waitTimer_ >= transitionDelay_) ChangeState(currentIndex_ + 1);
}

void TutorialManager::Finalize()
{
	stateMachine_.TransitionTo(&ctx_, nullptr); // 現在のStateのExitを呼ぶ
	ReleaseEnemy();
	states_.clear();

	if (guideReady_) {
		guide_.Finalize(); // 停止・入力ロックの解除と購読解除
		guideReady_ = false;
	}
	SetPlayerMinHealth(0.0f); // HP下限を解除する
}

void TutorialManager::BuildStates(const TutorialConfig& config)
{
	WarnIfUnregistered(ctx_.prefabSpawner, config.enemy.prefabId);

	// TODO: StateReachAreaは到達トリガーのPrefab作成後に有効にする
	//states_.push_back(std::make_unique<StateReachArea>(config.move));
	states_.push_back(std::make_unique<StateEnemyBattle>(config.attack, StateEnemyBattle::Goal::FirstHit));
	states_.push_back(std::make_unique<StateParry>(config.parry));
	states_.push_back(std::make_unique<StateEnemyBattle>(config.finalBattle, StateEnemyBattle::Goal::Defeat));
}

void TutorialManager::ChangeState(std::size_t index)
{
	if (index >= states_.size()) {
		Finish();
		return;
	}
	currentIndex_ = index;
	waitTimer_ = 0.0f;
	ctx_.attackAllowed = false; // 解禁は各Stateが間を置いて行う
	stateMachine_.TransitionTo(&ctx_, states_[currentIndex_].get());
}

void TutorialManager::Finish()
{
	if (isFinished_) return; // 遷移要求の多重発行を防ぐ
	isFinished_ = true;
	stateMachine_.TransitionTo(&ctx_, nullptr);
	ReleaseEnemy();

	// スキップで説明の途中だった場合に、停止と入力ロックを残さない
	if (guideReady_ && guide_.IsRunning()) guide_.Cancel();
	// シーン遷移はTutorialSceneがIsFinished()を見て要求する
}

void TutorialManager::SpawnEnemy()
{
	enemySpawned_ = true;
	ctx_.enemy = ctx_.prefabSpawner->Spawn(enemyData_.prefabId, enemyData_.position);
	GameObject* enemy = ctx_.enemy.Resolve();
	if (!enemy) {
		// 敵を作れないと進行できないため、戦闘の課題は飛ばす
		OutputDebugStringA(("Tutorial: failed to spawn " + enemyData_.prefabId + "\n").c_str());
		ctx_.enemyDead = true;
		return;
	}

	enemyDownSub_ = enemy->GetLocalEventBus().SubscribeScoped<Events::Down>(
		[this](const Events::Down&) { enemyDown_ = true; });
}

void TutorialManager::UpdateEnemy()
{
	if (!enemySpawned_ || ctx_.enemyDead) return;

	GameObject* enemy = ctx_.enemy.Resolve();
	if (enemy && !enemyDown_) return;
	ctx_.enemyDead = true;
	if (!enemy) return;

	// HP0の敵は崩れて復活するため死亡させる。LifeComponentが無ければ破棄する
	if (LifeComponent* life = enemy->GetComponent<LifeComponent>()) life->ForceKill();
	else ctx_.prefabSpawner->Despawn(ctx_.enemy);
}

void TutorialManager::SyncEnemyAttack()
{
	if (ctx_.enemyDead || sentAttackAllowed_ == ctx_.attackAllowed) return;

	GameObject* enemy = ctx_.enemy.Resolve();
	if (!enemy) return;

	sentAttackAllowed_ = ctx_.attackAllowed;
	Events::AttackPermissionChanged e;
	e.allowed = ctx_.attackAllowed;
	enemy->GetLocalEventBus().Publish(e);
}

void TutorialManager::ReleaseEnemy()
{
	enemyDownSub_.reset();
	if (!ctx_.enemy.IsValid()) return;

	if (ctx_.playerStatus) ctx_.playerStatus->ClearLockOn();
	// 撃破済みの敵は死亡演出の後に自分で消える
	if (!ctx_.enemyDead) ctx_.prefabSpawner->Despawn(ctx_.enemy);
	ctx_.enemy = Handle<GameObject>();
}

void TutorialManager::SetPlayerMinHealth(float value)
{
	if (ctx_.player == nullptr) return;
	if (HealthComponent* health = ctx_.player->GetComponent<HealthComponent>()) {
		health->SetMinHealth(value);
	}
}
