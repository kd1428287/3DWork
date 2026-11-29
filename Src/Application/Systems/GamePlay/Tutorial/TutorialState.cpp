#include "TutorialState.h"
#include <algorithm>
#include "TutorialGuide.h"
#include "Application/main.h"
#include "Application/Core/EventBus/Events/InputLockEvents.h"
#include "Application/Factories/Prefab/PrefabSpawner.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "Application/Core/EventBus/Events/TriggerEvents.h"
#include "Application/Core/EventBus/Events/TimeScaleEvents.h"
#include "Application/Core/EventBus/Events/UIScreenEvents.h"
#include "Application/Components/GamePlay/Character/Common/LifeComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerStatusController.h"

namespace
{
	// 停止して合図を出すのは初回と、この回数だけ連続で失敗した後
	constexpr int kFailsBeforeReprompt = 2;

	// 再開後、この秒数で成否が確定しなければ空振りとして失敗扱いにする
	constexpr float kResolveTimeout = 2.0f;

	// UI画面の表示/非表示を要求する。名前が空なら何もしない
	void RequestScreen(TutorialContext* ctx, const std::string& screen, bool visible)
	{
		if (screen.empty() || ctx->sceneBus == nullptr) return;

		Events::UIScreenRequest e;
		e.screen = screen;
		e.visible = visible;
		ctx->sceneBus->Publish(e);
	}

	// 全体停止つきの説明を開始する。名前が空なら何もしない
	void StartGuide(TutorialContext* ctx, const std::string& screen)
	{
		if (screen.empty() || ctx->guide == nullptr) return;
		ctx->guide->Start(screen);
	}

	// 説明が閉じるまで課題を始めないための判定
	bool IsGuideRunning(const TutorialContext* ctx)
	{
		return ctx->guide != nullptr && ctx->guide->IsRunning();
	}
}

// --- ReachArea State ---
void StateReachArea::Enter(TutorialContext* ctx) {
	isReached_ = false;
	isSpawned_ = false;
	RequestScreen(ctx, data_.goalScreen, true);
	StartGuide(ctx, data_.guideScreen);
}

void StateReachArea::Update(TutorialContext* ctx, float deltaTime) {
	if (isSpawned_ || IsGuideRunning(ctx)) return;
	SpawnTrigger(ctx);
}

void StateReachArea::Exit(TutorialContext* ctx) {
	RequestScreen(ctx, data_.goalScreen, false);
	reachedSub_.reset();
	ctx->prefabSpawner->Despawn(trigger_);
	trigger_ = Handle<GameObject>();
}

void StateReachArea::SpawnTrigger(TutorialContext* ctx) {
	isSpawned_ = true;

	// 生成直後の接触を取りこぼさないよう、購読を先に行う
	if (ctx->sceneBus) {
		reachedSub_ = ctx->sceneBus->SubscribeScoped<Events::PlayerReached>(
			[this](const Events::PlayerReached&) { isReached_ = true; });
	}

	trigger_ = ctx->prefabSpawner->Spawn(data_.triggerPrefabId, data_.targetPosition);
	if (!trigger_.IsValid()) {
		// トリガーを作れないと進行できないため、この課題は飛ばす
		OutputDebugStringA(("Tutorial: failed to spawn trigger " + data_.triggerPrefabId + "\n").c_str());
		isReached_ = true;
	}
}

// --- DefeatEnemies State ---
void StateDefeatEnemies::Enter(TutorialContext* ctx) {
	isCleared_ = false;
	isSpawned_ = false;
	enemies_.clear();
	RequestScreen(ctx, data_.goalScreen, true);
	StartGuide(ctx, data_.guideScreen);
}

void StateDefeatEnemies::Update(TutorialContext* ctx, float deltaTime)
{
	if (isCleared_) return;

	// 説明が閉じてから敵を出す
	if (!isSpawned_) {
		if (IsGuideRunning(ctx)) return;
		SpawnEnemies(ctx);
	}

	bool allDefeated = true;
	for (TrackedEnemy& e : enemies_) {
		GameObject* obj = e.handle.Resolve();
		if (!obj) continue; // 破棄済みは撃破扱い

		if (!e.isDown) {
			allDefeated = false;
			continue;
		}
		if (e.isKilled) continue;

		// HP0の敵は崩れて復活するため、ここで死亡させる(コールバック内では触らない)
		e.isKilled = true;
		if (LifeComponent* life = obj->GetComponent<LifeComponent>()) life->ForceKill();
		else ctx->prefabSpawner->Despawn(e.handle);
	}
	isCleared_ = allDefeated;
}

void StateDefeatEnemies::Exit(TutorialContext* ctx) {
	RequestScreen(ctx, data_.goalScreen, false);
	if (ctx->playerStatus) ctx->playerStatus->ClearLockOn();

	for (TrackedEnemy& e : enemies_) {
		e.downSub.reset();
		// 撃破済みの敵は死亡演出の後に自分で消える
		if (!e.isKilled) ctx->prefabSpawner->Despawn(e.handle);
	}
	enemies_.clear();
}

void StateDefeatEnemies::SpawnEnemies(TutorialContext* ctx)
{
	isSpawned_ = true;
	for (const EnemySpawnData& spawn : data_.enemies) {
		Handle<GameObject> enemy = ctx->prefabSpawner->Spawn(spawn.prefabId, spawn.position);
		// 生成に失敗した敵(未登録id)は追跡対象に入れない
		if (enemy.IsValid()) Track(enemy);
	}
}

void StateDefeatEnemies::Track(Handle<GameObject> enemy)
{
	GameObject* obj = enemy.Resolve();
	if (!obj) return;

	TrackedEnemy tracked;
	tracked.handle = enemy;
	tracked.downSub = obj->GetLocalEventBus().SubscribeScoped<Events::Down>(
		[this, enemy](const Events::Down&) { OnEnemyDown(enemy); });
	enemies_.push_back(std::move(tracked));
}

void StateDefeatEnemies::OnEnemyDown(const Handle<GameObject>& enemy)
{
	// コールバックではフラグを立てるだけにする
	for (TrackedEnemy& e : enemies_) {
		if (e.handle == enemy) {
			e.isDown = true;
			return;
		}
	}
}

// --- Parry State ---
void StateParry::Enter(TutorialContext* ctx) {
	phase_ = Phase::Intro;
	successCount_ = 0;
	failStreak_ = 0;
	promptCount_ = 0;
	resolveTimer_ = 0.0f;
	isCompleted_ = false;
	pauseId_ = 0;
	attackImminent_ = false;
	parried_ = false;
	guarded_ = false;

	RequestScreen(ctx, data_.goalScreen, true);
	StartGuide(ctx, data_.guideScreen);
}

void StateParry::Update(TutorialContext* ctx, float deltaTime) {
	// 説明が閉じてから敵を出す
	if (phase_ == Phase::Intro) {
		if (IsGuideRunning(ctx)) return;
		BeginBattle(ctx);
		return;
	}

	// パリィ成功はどのフェーズでも数える
	if (parried_) {
		parried_ = false;
		failStreak_ = 0;
		NotifyParrySuccess();
		if (isCompleted_) return;
		if (phase_ == Phase::Resolve) EnterWaitAttack();
	}

	switch (phase_) {
	case Phase::WaitAttack: UpdateWaitAttack(ctx); break;
	case Phase::Approach:   UpdateApproach(ctx, deltaTime); break;
	case Phase::Prompt:     UpdatePrompt(ctx); break;
	case Phase::Resolve:    UpdateResolve(ctx, deltaTime); break;
	default: break;
	}
}

void StateParry::Exit(TutorialContext* ctx) {
	// 停止したまま抜けても敵の時間とプレイヤーの移動が戻るようにする
	ReleasePause(ctx);
	SetPromptInputLock(false);
	imminentSub_.reset();
	deflectedSub_.reset();
	guardSub_.reset();

	RequestScreen(ctx, data_.promptScreen, false);
	RequestScreen(ctx, data_.goalScreen, false);
	if (ctx->playerStatus) ctx->playerStatus->ClearLockOn();
	ctx->prefabSpawner->Despawn(enemy_);
	enemy_ = Handle<GameObject>();
}

void StateParry::BeginBattle(TutorialContext* ctx) {
	enemy_ = ctx->prefabSpawner->Spawn(data_.enemy.prefabId, data_.enemy.position);
	GameObject* enemy = enemy_.Resolve();
	if (!enemy) {
		// 敵を作れないと進行できないため、この課題は飛ばす
		OutputDebugStringA(("Tutorial: failed to spawn " + data_.enemy.prefabId + "\n").c_str());
		isCompleted_ = true;
		return;
	}

	// 敵側: 攻撃の予告とパリィ成功。プレイヤー側: 通常ガード(パリィ失敗)
	EventBus& enemyBus = enemy->GetLocalEventBus();
	imminentSub_ = enemyBus.SubscribeScoped<Events::AttackImminent>(
		[this](const Events::AttackImminent& e) { attackImminent_ = true; imminentTime_ = e.timeUntilActive; });
	deflectedSub_ = enemyBus.SubscribeScoped<Events::AttackDeflected>(
		[this](const Events::AttackDeflected&) { parried_ = true; });

	if (ctx->player) {
		guardSub_ = ctx->player->GetLocalEventBus().SubscribeScoped<Events::HitReaction>(
			[this](const Events::HitReaction& e) {
				if (e.type == Events::HitReaction::HitReactionType::Guard) guarded_ = true;
			});
	}
	EnterWaitAttack();
}

void StateParry::UpdateWaitAttack(TutorialContext* ctx) {
	if (!attackImminent_) return;
	attackImminent_ = false;

	if (!ShouldPause()) {
		BeginResolve();
		return;
	}

	// 予告の瞬間ではなく、判定発生のpromptLeadTime秒前まで待ってから止める
	approachTimer_ = (std::max)(imminentTime_ - data_.promptLeadTime, 0.0f);
	phase_ = Phase::Approach;
}

void StateParry::UpdateApproach(TutorialContext* ctx, float deltaTime) {
	approachTimer_ -= deltaTime;
	if (approachTimer_ <= 0.0f) BeginPrompt(ctx);
}

void StateParry::UpdatePrompt(TutorialContext* ctx) {
	// パリィ窓はガード開始から開くので、ガードを押した時点で再開する
	if (!ctx->playerStatus || !ctx->playerStatus->IsInParryWindow()) return;

	ReleasePause(ctx);
	SetPromptInputLock(false);
	RequestScreen(ctx, data_.promptScreen, false);
	BeginResolve();
}

void StateParry::UpdateResolve(TutorialContext* ctx, float deltaTime) {
	resolveTimer_ += deltaTime;

	// 成功はUpdate冒頭で処理済み。通常ガード・被弾・空振りは失敗とする
	const bool hit = ctx->playerStatus && ctx->playerStatus->IsStaggered();
	if (!guarded_ && !hit && resolveTimer_ < kResolveTimeout) return;

	++failStreak_;
	EnterWaitAttack();
}

void StateParry::BeginPrompt(TutorialContext* ctx) {
	++promptCount_;
	failStreak_ = 0;

	// ガードの猶予を押した瞬間から数え直すため、一度通常状態へ戻す
	if (ctx->playerStatus) ctx->playerStatus->ChangeStateToNone();
	// ガード入力だけを通す
	SetPromptInputLock(true);

	// 敵だけを止める(プレイヤーは動けるので、ガード入力が通る)
	if (ctx->sceneBus) Events::PublishObjectPause(*ctx->sceneBus, enemy_, pauseId_);
	RequestScreen(ctx, data_.promptScreen, true);
	phase_ = Phase::Prompt;
}

void StateParry::BeginResolve() {
	phase_ = Phase::Resolve;
	resolveTimer_ = 0.0f;
	guarded_ = false;
}

void StateParry::EnterWaitAttack() {
	phase_ = Phase::WaitAttack;
	// 成否待ちの間に来た予告は、すでに進行中の連続技のものなので捨てる
	attackImminent_ = false;
	guarded_ = false;
}

void StateParry::SetPromptInputLock(bool locked) {
	if (inputRestricted_ == locked) return;
	inputRestricted_ = locked;

	Events::InputLockChanged e;
	e.locked = locked;
	e.allowedInputs = Events::InputKind::Guard | Events::InputKind::Camera;
	GLOBALEVENT->Publish(e);
}

void StateParry::ReleasePause(TutorialContext* ctx) {
	if (pauseId_ != 0 && ctx->sceneBus) Events::PublishPauseCancel(*ctx->sceneBus, pauseId_);
	pauseId_ = 0;
}

bool StateParry::ShouldPause() const {
	return data_.pauseOnPrompt && (promptCount_ == 0 || failStreak_ >= kFailsBeforeReprompt);
}

void StateParry::NotifyParrySuccess() {
	++successCount_;
	isCompleted_ = successCount_ >= data_.requiredCount;
}
