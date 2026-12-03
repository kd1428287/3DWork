#pragma once

#include "Event.h"
#include "Application/Definitions/Character/Common/CombatData.h"

class GameObject;
class AttackSourceComponent;

namespace Events
{
	// HPが変化した(ダメージ/回復/SetCurrent/SetMax等)
	struct HealthChanged : public Event {
		Handle<GameObject> source; // 誰のHPが変化したか
		float ratio = 1.0f;        // 変化後の割合(0.0～1.0)
	};

	// HPが0になった(死亡)
	struct Died : public Event {
		Handle<GameObject> source;
	};

	struct Down : public Event {};
	struct Resurrect : public Event {};

	// 体幹値が変化した(被弾/自然回復/リセット時)
	struct PostureChanged : public Event {
		Handle<GameObject> source;
		float ratio = 0.0f;
	};

	struct InkGaugeChanged : public Event {
		Handle<GameObject> source;
		float ratio = 0.0f;
	};

	struct AttackHit : public Event {
		CollisionMath::OverlapResult hitResult;
		Handle<GameObject> attacker;
		Handle<AttackSourceComponent> attackSource;
		Handle<GameObject> weaponObject;
		AttackDamageData damageData;
		AttackVisualData visualData;
		Math::Vector3 lastValidSwingDir;
	};

	struct AttackDeflected : public Event
	{
		float parryPostureDamage = 0.0f;
		Math::Vector3 incomingDir;		// 攻撃の進入方向(ワールド、正規化済み)
		ReactionEventConfig reaction;	// パリィされた攻撃のparry演出データ
	};

	struct ParrySucceeded : public Event {};

	struct DamageTaken : public Event {};

	// 敵の攻撃許可の切り替え。敵のローカルバスへ発行する。
	struct AttackPermissionChanged : public Event {
		bool allowed = true;
	};

	// 敵の攻撃判定が出る直前(予備動作の開始時)。敵のローカルバスへ発行する。
	struct AttackImminent : public Event {
		float timeUntilActive = 0.0f; // 判定発生までの残り時間(秒)
	};

	struct HitReaction : public Event
	{
		enum class HitReactionType
		{
			Hit = 0,
			Guard,
			Parry
		};

		HitReactionType type;

	};

	struct Syncronization : public Event
	{
		Handle<GameObject> attacker;
		Handle<GameObject> victim;

	};

	// 致命が成立した事実の通知。シーンバスと攻撃側のローカルバスへ発行する。
	struct FatalityStarted : public Event {
		Handle<GameObject> attacker;
		Handle<GameObject> victim;
	};

	// 致命演出が終わった。被致命側のローカルバスへ発行し、LifeComponent(SetDeferToFatality(true))が
	// Lifeを1つ消費する。シーンバスと攻撃側のローカルバスへも発行する。
	struct FatalityFinished : public Event {
		Handle<GameObject> attacker;
		Handle<GameObject> victim;
	};

	inline void PublishHealthChangeEvent(EventBus& bus, Handle<GameObject> obj, float ratio)
	{
		HealthChanged e;
		e.source = obj;
		e.ratio = ratio;
		bus.Publish(e);
	}
}