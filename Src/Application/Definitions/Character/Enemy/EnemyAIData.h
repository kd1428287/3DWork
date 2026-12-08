
#pragma once
#include <algorithm>
#include <cfloat>
#include <optional>
#include <unordered_set>
#include "../Common/CombatData.h"
#include "../Common/CharacterDefinitionCommon.h" // MotionClipData
#include "../Common/FatalityData.h"

// ============================================================
// 敵1体分の挙動パラメータをまとめたデータ。C++の型を分けるのではなく、
// このデータの中身を差し替えることで敵種(Brute/Boss/今後追加する敵)の
// 個体差を表現する(データ駆動)。EnemyAIController(唯一の実行クラス)は
// 全ての敵種でこのデータを変えるだけで共用する。
//
// 【この一般化について】
// 以前はBruteAIDataという名前でBrute専用のつもりで作ったが、実際には
// Brute固有の要素は何も無く、どんな敵にもそのまま使える内容だった。
// Boss等の継承ベース実装(BruteStatusController/BossStatusController)を
// 廃止しBTへ全面移行するにあたり、Brute専用という名前は実態と合わなく
// なったためEnemyAIDataへ改名した。
//
// 【movementAnimations/oneShotAnimationsについて】
// 以前は移動ループ("Idle"/"Walk"/"Run")や被弾リアクション・咆哮・死亡等の
// 単発演出のアニメーション名・尺が、EnemyActions.cpp/WarrockBehavior.cpp側に
// 直接ハードコードされていた(データ駆動という設計方針と矛盾していた)。
// 攻撃データ(EnemyAttackDefinition)と同じ扱いに揃えるため、この2つを
// EnemyAIData側のデータへ移す。実行層(EnemyActions/WarrockBehavior等)を
// 実際にこのデータを読む形へ配線する作業は、BT実行層の大規模リファクタリング
// で行う(現時点ではデータを持たせるところまで)。
// ============================================================

// 攻撃中にターゲットへ向き直る速さ(攻撃ごとのデータ)。
// 値の単位はFacingDirectionComponent::rotationSpeedと同じ(毎秒の補間率。
// 大きいほど素早く向き直る)。Recoveryフェーズでは常に向き直らない
// (隙を晒している間は振り向かない)。
struct EnemyAttackFacingData
{
	// Windup中にターゲットへ滑らかに向き直る速さ。
	// 0以下なら追従せず、開始時に一度だけ瞬時に正対して向きを固定する
	// (旧実装と同じ挙動)。
	float windupTurnSpeed = 6.0f;

	// Active(判定発生中)に向き直る速さ。0なら追従しない
	// (判定が出る瞬間に向きを確定させ、横へ動けば避けられる)。
	float activeTurnSpeed = 0.0f;
};

// 予備動作エフェクトの警告種別(演出の色分け等の拡張用)。
enum class TelegraphType { None, Normal, Danger };

// 攻撃の予備動作エフェクト。Windup中、判定発生のleadTime前に1回だけ出す。
struct EnemyAttackTelegraphData
{
	// 既定はStarConvergeを出す。出したくない技はtype=Noneにする。
	TelegraphType type = TelegraphType::Normal;
	std::string effectName = "PreConverge";
	std::string anchorSlot;                   // 基準オブジェクトの武器スロット名("Main"等。空ならルート)
	Math::Vector3 offset = Math::Vector3(0.0f, 2.0f, 0.0f); // 基準位置からのオフセット(敵の向きで回転、メートル)
	float leadTime = 0.4f;                    // 判定発生の何秒前に出すか
};

// コンボの繋ぎ先。入力が無いので、間合いと確率で解決する。
struct EnemyComboLink
{
	std::string nextAttackId;
	float chance = 1.0f;			// 繋がる確率(0〜1)
	float minRange = 0.0f;			// 繋ぐ時点のターゲット距離の条件
	float maxRange = FLT_MAX;
	int priority = 0;				// 小さいほど優先
};

// 攻撃1種類分のデータ。ダメージ/体幹ダメージ、windup/active/recoveryの
// 3フェーズ構成、モーション制御、キャンセル設定等は汎用のAttackData
// (CombatData.h、Player側のAttackDataと共通)にまとめてあり、ここには
// BTの技選択(EnemyAIController/BTWeightedAttackAction<T>)にしか
// 使わない値だけを残す。
struct EnemyAttackDefinition
{
	std::string id;					// コンボの参照先。attacks/gapCloserAttacks横断で一意
	std::string name = "Attack";

	bool isEntry = true;			// falseならコンボ専用(単発の抽選候補にしない)
	std::vector<EnemyComboLink> comboLinks;
	float intervalAfter = -1.0f;	// 攻撃後インターバル。負ならEnemyAIData::attackIntervalDuration

	AttackData attackData;

	// 有効間合い[minRange, maxRange]。範囲外なら選択候補にならない。
	float minRange = 0.0f;
	float maxRange = 2.0f;

	float weight = 1.0f;	// 抽選重み

	bool isInterruptible = false;	// 溜め(chargeData)中に、canInterruptの攻撃で中断できるか

	// 攻撃中の向き制御(ターゲット追従の速さ)。
	EnemyAttackFacingData facing;

	// 予備動作エフェクト。
	EnemyAttackTelegraphData telegraph;
};

// 2つの技プール(attacks/gapCloserAttacks)を横断してidで技を探す。無ければnullptr。
inline const EnemyAttackDefinition* FindAttackInPools(const std::vector<EnemyAttackDefinition>& a,
	const std::vector<EnemyAttackDefinition>& b, const std::string& id)
{
	if (id.empty()) return nullptr;
	for (const auto* pool : { &a, &b }) {
		for (const auto& atk : *pool) if (atk.id == id) return &atk;
	}
	return nullptr;
}

// 2つの技プールのidの重複と、comboLinksの参照先不在を検出する。
inline bool ValidateAttackPools(const std::vector<EnemyAttackDefinition>& a, const std::vector<EnemyAttackDefinition>& b)
{
	std::unordered_set<std::string> ids;
	for (const auto* pool : { &a, &b }) {
		for (const auto& atk : *pool) {
			if (!atk.id.empty() && !ids.insert(atk.id).second) return false;
		}
	}
	for (const auto* pool : { &a, &b }) {
		for (const auto& atk : *pool) {
			for (const auto& link : atk.comboLinks) {
				if (FindAttackInPools(a, b, link.nextAttackId) == nullptr) return false;
			}
		}
	}
	return true;
}

// 常時ループする移動系アニメーションの名前。全敵種が必ず持つ役割
// なので固定フィールドとして持つ(oneShotAnimationsのような「敵種に
// よって有る/無い」という性質ではないため、名前引きのテーブルには
// しない)。Player側のMovementPhaseClips(Start/Loop/End)ほどの作り込みは
// 現状のBT実行層(ループ再生のみ)には不要なため、まずはLoop名だけを
// 持つ簡易版とする。Start/Endのブレンドが必要になった時点で
// Player側と同じ形へ拡張するかどうかを再検討すること。
struct EnemyMovementAnimationData
{
	MotionClipData idle;
	MotionClipData walk;
	MotionClipData run;
};

struct EnemyAIData
{
	// attacks/gapCloserAttacksを横断してidで技を探す。無ければnullptr。
	const EnemyAttackDefinition* FindAttack(const std::string& id) const
	{
		return FindAttackInPools(attacks, gapCloserAttacks, id);
	}

	// idの重複と、comboLinksの参照先不在を検出する。
	bool ValidateAttacks() const { return ValidateAttackPools(attacks, gapCloserAttacks); }

	// 巡回するウェイポイント(ワールド座標、この順番で巡回する)。
	// 空の場合、その場に立って待機し続けるだけの敵になる
	// (EnemyActionIdle::Tick()参照。ボスのように「持ち場を離れず
	// プレイヤーを待つ」敵はこれを空のままにする)。
	std::vector<Math::Vector3> patrolPoints;

	float patrolSpeed = 1.5f;
	float chaseSpeed = 3.0f;

	// 各ウェイポイントで足を止める時間(秒)。「待機」フェーズの長さ。
	float idleDuration = 1.5f;

	// この距離以内にターゲットが入ったら追跡を開始する。
	float detectionRange = 30.0f;

	// 追跡中、この距離より離れたら追跡を打ち切ってパトロールへ戻る。
	// detectionRangeより大きい値にしてヒステリシスを持たせることで、
	// 境界上でChase/Patrolを毎フレーム往復してしまう事故を防ぐ。
	float loseTargetRange = 9.0f;

	// EnemyActionMaintainDistance(EnemyActions.h参照)が使う、
	// ターゲットとの間合い。この距離以下まで近づいたら接近をやめて
	// その場に停止する(近すぎても後退はしない設計)。Chaseのように
	// 距離0まで詰めたくない敵(遠距離攻撃タイプ等)向けの汎用値。
	float maintainDistance = 3.0f;

	// 攻撃が1回終わってから、次の攻撃を選択できるようになるまでの
	// インターバル秒数(EnemyAIController::NotifyAttackCompleted()/
	// IsAttackOnCooldown()参照)。0ならインターバル無し(従来通り
	// Recovery終了直後から即座に次の攻撃を選べる)。
	// 「攻撃と攻撃の間」という敵の意思決定全体に関わる値であり、
	// 個々の技の性能ではないため、EnemyAttackDefinitionではなく
	// こちらに置く。インターバル中でも移動(追跡/巡回/待機)は
	// 制限されない(攻撃Sequenceの入り口だけで判定するため)。
	float attackIntervalDuration = 0.0f;

	// 攻撃中(Recovery以外)のハイパーアーマー。falseなら攻撃中も被弾で怯む(雑魚向け)。
	bool hyperArmor = true;

	// 攻撃パターン。近接プール(間合い内で重み付き抽選)。
	std::vector<EnemyAttackDefinition> attacks;

	// 間合い詰め専用プール。近接プールの範囲外(遠距離)にいる時だけ
	// 選択候補になる、別枠の技セット(BTWeightedAttackAction参照)。
	std::vector<EnemyAttackDefinition> gapCloserAttacks;

	// 巡回/追跡/待機で使うループアニメーションの名前。
	EnemyMovementAnimationData movementAnimations;

	// 単発の割り込み演出(被弾リアクション/大スタン/パリィされた時の
	// リアクション/咆哮/死亡等)を論理名で引けるテーブル。
	// キー例: "HitReaction", "BigStagger", "AttackDeflected", "Roar", "Dying", "Broken", "Fatalized"
	//
	// 【mapにした理由】演出の種類は敵種ごとに増減する(Warrockには
	// Roarがあるが他の敵には無い、等)。EnemyAIDataに毎回専用フィールドを
	// 足す方式だと、このデータ構造自体が「新しい演出を増やすたびに
	// 触る」問題を抱えてしまうため、キーが存在しなければ「その敵種には
	// その演出が無い」として扱える名前引き方式にする。Behavior側は
	// find()/atで有無を見てからSequenceを組む想定。
	//
	// クリップの型はPlayer側のTurnAnimationSet等と共通のMotionClipData
	// (CharacterDefinitionCommon.h)を使う。以前はEnemy専用に
	// EnemyAnimationClip(animationName+durationのみ)を新設するつもり
	// だったが、Player側のMotionClipDataと概念が完全に重複していたため、
	// AttackDataをCombatData.hへ統合した時と同じ考え方でこちらへ寄せた
	// (useRootMotion/blendDurationも無償で使えるようになる)。
	std::unordered_map<std::string, MotionClipData> oneShotAnimations;

	// Dying演出(oneShotAnimations["Dying"].duration)の再生が終わってから、
	// 実際に消滅(RequestDespawn)するまでの余白秒数。唐突に消えないための
	// 「間」。旧WarrockBehavior::GetDespawnDelay()が独自定数として
	// 持っていた値をこちらへ移した。
	float postDeathLingerSeconds = 1.0f;

	// 致命されない時の崩れ継続秒数。この時間で崩れから復帰する。
	float brokenDurationSeconds = 5.0f;

	// HP0の崩れがタイムアウトした時に戻すHPの割合(0〜1)。
	float brokenTimeoutHealRatio = 0.3f;

	// 致命演出の終了通知(FatalityFinished)が来ない時の保険タイムアウト(秒)。
	float fatalityTimeoutSeconds = 10.0f;

	// 致命のペアデータ。無い敵は致命できない。
	std::optional<FatalityData> fatality;

	// ルートモーション抽出に使うボーン名。
	// 【経緯】以前はEnemyAIController::kRootMotionBoneNameという
	// C++定数として持っていたが、実際にはどこからも参照されておらず
	// (ApplyRootMotion()はModelAnimatorComponent::ConsumeRootMotionDelta()
	// を呼ぶだけでボーン名を扱わない)、実質的な二重管理にすらなっていない
	// 死んだ定数だった。Warrock.json側は元々ModelAnimatorコンポーネントの
	// params.rootMotion.boneNameとして同じ値("mixamorig:Hips")を持って
	// おり、実行時のルートモーション抽出はそちらの値だけで完結している。
	// このフィールドはEnemyAIData側にも同じ値を持たせておくための箱で、
	// 実行層(EnemyAIController)側からModelAnimatorComponentへ明示的に
	// 渡す配線は未実装(oneShotAnimationsを追加した時と同じく、まずは
	// データを持たせるところまで。EnemyAIData.h冒頭コメント参照)。
	std::string rootMotionBoneName = "mixamorig:Hips";
};

