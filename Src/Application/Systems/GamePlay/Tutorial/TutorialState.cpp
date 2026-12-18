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
#include "Application/Components/GamePlay/Character/Player/PlayerStatusController.h"
#include "Application/Components/GamePlay/Character/Common/HitResolution.h" // 変更: HitOccurred / HitType(実際のパスに合わせる)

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

	// 全体停止つきの説明を開始する。ページが空なら何もしない
	void StartGuide(TutorialContext* ctx, const std::vector<std::string>& pages)
	{
		if (pages.empty() || ctx->guide == nullptr) return;
		ctx->guide->Start(pages);
	}

	// 説明が閉じるまで課題を始めないための判定
	bool IsGuideRunning(const TutorialContext* ctx)
	{
		return ctx->guide != nullptr && ctx->guide->IsRunning();
	}
}

// --- 共通 ---
void ITutorialState::UpdateAttackUnlock(TutorialContext* ctx, float deltaTime, float delay) {
	if (delay < 0.0f || ctx->attackAllowed) return;

	attackTimer_ += deltaTime;
	if (attackTimer_ >= delay) ctx->attackAllowed = true;
}

// --- ReachArea State ---
void StateReachArea::Enter(TutorialContext* ctx) {
	isReached_ = false;
	isSpawned_ = false;
	RequestScreen(ctx, data_.goalScreen, true);
	StartGuide(ctx, data_.guideScreens);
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

// --- EnemyBattle State ---
void StateEnemyBattle::Enter(TutorialContext* ctx) {
	isHit_ = false;
	isWatching_ = false;
	ResetAttackTimer();
	// 前のフェーズで撃破済みなら、説明を出さずに完了する
	isCompleted_ = ctx->enemyDead;
	if (isCompleted_) return;

	RequestScreen(ctx, data_.goalScreen, true);
	StartGuide(ctx, data_.guideScreens);
}

void StateEnemyBattle::Update(TutorialContext* ctx, float deltaTime)
{
	if (IsGuideRunning(ctx)) return;

	if (goal_ == Goal::FirstHit && !isWatching_) {
		if (GameObject* enemy = ctx->enemy.Resolve()) {
			isWatching_ = true;
			hitSub_ = enemy->GetLocalEventBus().SubscribeScoped<Events::DamageTaken>(
				[this](const Events::DamageTaken&) { isHit_ = true; });
		}
	}
	UpdateAttackUnlock(ctx, deltaTime, data_.attackDelay);
	isCompleted_ = isHit_ || ctx->enemyDead;
}

void StateEnemyBattle::Exit(TutorialContext* ctx) {
	hitSub_.reset();
	RequestScreen(ctx, data_.goalScreen, false);
}

// --- Parry State ---
void StateParry::Enter(TutorialContext* ctx) {
	phase_ = Phase::Intro;
	successCount_ = 0;
	failStreak_ = 0;
	promptCount_ = 0;
	resolveTimer_ = 0.0f;
	pauseId_ = 0;
	attackImminent_ = false;
	parried_ = false;
	guarded_ = false;
	ResetAttackTimer();
	// 前のフェーズで撃破済みなら、説明を出さずに完了する
	isCompleted_ = ctx->enemyDead;
	if (isCompleted_) return;

	RequestScreen(ctx, data_.goalScreen, true);
	StartGuide(ctx, data_.guideScreens);
}

void StateParry::Update(TutorialContext* ctx, float deltaTime) {
	// 完了後はUpdateが呼ばれないので、停止などはここで解除する
	if (ctx->enemyDead) {
		EndPrompt(ctx);
		isCompleted_ = true;
		return;
	}

	// 説明が閉じてから課題を始める
	if (phase_ == Phase::Intro) {
		if (IsGuideRunning(ctx)) return;
		BeginBattle(ctx);
		return;
	}

	UpdateAttackUnlock(ctx, deltaTime, data_.attackDelay);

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
	EndPrompt(ctx);
	imminentSub_.reset();
	parrySub_.reset(); // 変更: deflectedSub_の代わり
	guardSub_.reset();

	RequestScreen(ctx, data_.goalScreen, false);
}

void StateParry::BeginBattle(TutorialContext* ctx) {
	GameObject* enemy = ctx->enemy.Resolve();
	if (!enemy) return; // 破棄済みは次のUpdateで完了になる

	// 敵側: 攻撃の予告
	EventBus& enemyBus = enemy->GetLocalEventBus();
	imminentSub_ = enemyBus.SubscribeScoped<Events::AttackImminent>(
		[this](const Events::AttackImminent& e) { attackImminent_ = true; imminentTime_ = e.timeUntilActive; });

	// プレイヤー側: パリィ成功と通常ガード(パリィ失敗)。
	// 敵のAttackDeflectedは弾かれない攻撃(isReboundable=false)だと発行されないため、
	// 必ず発行される被弾側のHitOccurredでパリィ成功を判定する
	if (ctx->player) {
		EventBus& playerBus = ctx->player->GetLocalEventBus();
		parrySub_ = playerBus.SubscribeScoped<Events::HitOccurred>(
			[this](const Events::HitOccurred& e) {
				if (e.resolved.type == HitType::Parry) parried_ = true;
			});
		guardSub_ = playerBus.SubscribeScoped<Events::HitReaction>(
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

	EndPrompt(ctx);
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
	if (ctx->sceneBus) Events::PublishObjectPause(*ctx->sceneBus, ctx->enemy, pauseId_);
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

void StateParry::EndPrompt(TutorialContext* ctx) {
	if (pauseId_ != 0 && ctx->sceneBus) Events::PublishPauseCancel(*ctx->sceneBus, pauseId_);
	pauseId_ = 0;
	SetPromptInputLock(false);
	RequestScreen(ctx, data_.promptScreen, false);
}

bool StateParry::ShouldPause() const {
	return data_.pauseOnPrompt && (promptCount_ == 0 || failStreak_ >= kFailsBeforeReprompt);
}

void StateParry::NotifyParrySuccess() {
	++successCount_;
	isCompleted_ = successCount_ >= data_.requiredCount;
}