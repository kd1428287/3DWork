#include "StandardEnemyBehavior.h"
#include "EnemyStatusController.h"

// 反応のキーはEnemyCombatBehaviorDefinition::reactionTableが持つ。優先度は反応の種類ごとにここで決める。

// --- IEnemyBehavior -------------------------------------------------------
void StandardEnemyBehavior::OnStaggered(EnemyStatusController* owner, bool isLarge, float /*duration*/)
{
	// 体幹ダメージと崩壊判定はHitReactionComponent側で済んでいる(isLargeがその結果)
	const EnemyReactionTable& table = owner->GetCombat().reactionTable;
	RequestReaction(owner, isLarge ? table.bigStagger : table.hitReaction,
		isLarge ? ReactionPriority::BigStagger : ReactionPriority::HitReaction);
}

void StandardEnemyBehavior::OnAttackDeflected(EnemyStatusController* owner, const Events::AttackDeflected& /*event*/)
{
	// 体幹の加算はNotifyAttacker、崩しの判定はHitReactionComponentが行うため、ここでは演出の要求だけ
	RequestReaction(owner, owner->GetCombat().reactionTable.attackDeflected, ReactionPriority::Deflected);
}

void StandardEnemyBehavior::OnAttackInterrupted(EnemyStatusController* owner)
{
	// 溜めを中断された。大スタンの演出で怯ませる(攻撃本体は反応の要求で中断される)
	RequestReaction(owner, owner->GetCombat().reactionTable.bigStagger, ReactionPriority::BigStagger);
}

void StandardEnemyBehavior::OnDied(EnemyStatusController* owner)
{
	owner->StopMovement();

	// 致命で倒した場合は、被致命クリップの最終ポーズを保持する
	if (owner->DiedByFatality()) {
		const FatalityData* fatality = owner->GetFatalityData();
		if (fatality != nullptr && fatality->holdPoseOnDeath) return;
	}
	PlayOneShotAnimation(owner, owner->GetCombat().reactionTable.dying, false);
}

void StandardEnemyBehavior::OnBroken(EnemyStatusController* owner, bool /*byHealth*/)
{
	owner->ClearPendingReaction();	// 崩れ中は通常の割り込み演出を残さない
	owner->StopMovement();

	// 体幹崩壊は大スタン扱い。専用のBrokenが無ければBigStaggerのモーションを再生する
	const EnemyReactionTable& table = owner->GetCombat().reactionTable;
	if (PlayOneShotAnimation(owner, table.broken, true)) return;	// 致命されるまでループ
	PlayOneShotAnimation(owner, table.bigStagger, false);
}

void StandardEnemyBehavior::OnFatalized(EnemyStatusController* owner)
{
	owner->StopMovement();
	PlayOneShotAnimation(owner, owner->GetCombat().reactionTable.fatalized, false);
}

void StandardEnemyBehavior::OnResurrected(EnemyStatusController* owner)
{
	// 致命後の起き上がり。getUpのクリップが未定義の敵では要求が捨てられる
	RequestReaction(owner, owner->GetCombat().reactionTable.getUp, ReactionPriority::GetUp);
}

float StandardEnemyBehavior::GetDespawnDelay(const EnemyStatusController* owner) const
{
	const EnemyCombatBehaviorDefinition& combat = owner->GetCombat();
	const auto it = combat.oneShotAnimations.find(combat.reactionTable.dying);
	const float dyingDuration = (it != combat.oneShotAnimations.end()) ? it->second.duration : 0.0f;
	return dyingDuration + combat.postDeathLingerSeconds;
}

// --- 反応 -----------------------------------------------------------------
void StandardEnemyBehavior::RequestReaction(EnemyStatusController* owner, const std::string& oneShotAnimationKey, ReactionPriority priority)
{
	// キーが空の反応は出さない
	if (owner != nullptr && !oneShotAnimationKey.empty()) owner->RequestReaction(oneShotAnimationKey, priority);
}

bool StandardEnemyBehavior::PlayOneShotAnimation(EnemyStatusController* owner, const std::string& key, bool loop)
{
	if (key.empty()) return false;

	const auto& table = owner->GetCombat().oneShotAnimations;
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
