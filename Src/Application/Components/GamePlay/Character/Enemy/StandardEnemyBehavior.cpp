#include "StandardEnemyBehavior.h"
#include "EnemyAIController.h"

// --- IEnemyBehavior -------------------------------------------------------
void StandardEnemyBehavior::OnStaggered(EnemyAIController* owner, bool isLarge, float /*duration*/)
{
	// 体幹ダメージと崩壊判定はHitReactionComponent側で済んでいる(isLargeがその結果)
	RequestReaction(owner, isLarge ? "BigStagger" : "HitReaction",
		isLarge ? ReactionPriority::BigStagger : ReactionPriority::HitReaction);
}

void StandardEnemyBehavior::OnAttackDeflected(EnemyAIController* owner, const Events::AttackDeflected& /*event*/)
{
	// 体幹の加算はNotifyAttacker、崩しの判定はHitReactionComponentが行うため、ここでは演出の要求だけ
	RequestReaction(owner, "AttackDeflected", ReactionPriority::Deflected);
}

void StandardEnemyBehavior::OnAttackInterrupted(EnemyAIController* owner)
{
	// 溜めを中断された。大スタンの演出で怯ませる(攻撃本体は反応の要求で中断される)
	RequestReaction(owner, "BigStagger", ReactionPriority::BigStagger);
}

void StandardEnemyBehavior::OnDied(EnemyAIController* owner)
{
	owner->StopMovement();

	// 致命で倒した場合は、被致命クリップの最終ポーズを保持する
	if (owner->IsFatalizing()) {
		const FatalityData* fatality = owner->GetFatalityData();
		if (fatality != nullptr && fatality->holdPoseOnDeath) return;
	}

	PlayOneShotAnimation(owner, "Dying", false);
}

void StandardEnemyBehavior::OnBroken(EnemyAIController* owner, bool /*byHealth*/)
{
	owner->ClearPendingReaction();	// 崩れ中は通常の割り込み演出を残さない
	owner->StopMovement();
	// 体幹崩壊は大スタン扱い。専用のBrokenが無ければBigStaggerのモーションを再生する
	if (PlayOneShotAnimation(owner, "Broken", true)) return;	// 致命されるまでループ
	PlayOneShotAnimation(owner, "BigStagger", false);
}

void StandardEnemyBehavior::OnFatalized(EnemyAIController* owner)
{
	owner->StopMovement();
	PlayOneShotAnimation(owner, "Fatalized", false);
}

void StandardEnemyBehavior::OnResurrected(EnemyAIController* owner)
{
	// 致命後の起き上がり。"GetUp"が未定義の敵では要求が捨てられる
	RequestReaction(owner, "GetUp", ReactionPriority::GetUp);
}

float StandardEnemyBehavior::GetDespawnDelay(const EnemyAIController* owner) const
{
	const auto& data = owner->GetData();
	const auto it = data.oneShotAnimations.find("Dying");
	const float dyingDuration = (it != data.oneShotAnimations.end()) ? it->second.duration : 0.0f;
	return dyingDuration + data.postDeathLingerSeconds;
}

// --- 反応 -----------------------------------------------------------------
void StandardEnemyBehavior::RequestReaction(EnemyAIController* owner, const std::string& oneShotAnimationKey, ReactionPriority priority)
{
	if (owner != nullptr) owner->RequestReaction(oneShotAnimationKey, priority);
}

bool StandardEnemyBehavior::PlayOneShotAnimation(EnemyAIController* owner, const std::string& key, bool loop)
{
	const auto& table = owner->GetData().oneShotAnimations;
	const auto it = table.find(key);
	if (it == table.end()) return false;

	MotionClipData clip = it->second;
	// ループ指定時は旧挙動どおり、長さ・ルートモーション・区間を無効にして名前だけで回す
	if (loop) {
		clip.loop = true;
		clip.duration = -1.0f;
		clip.useRootMotion = false;
		clip.segments.clear();
	}
	owner->PlayAnimation(clip);
	return true;
}
