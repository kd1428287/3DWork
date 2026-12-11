#pragma once

#include "Event.h"

class GameObject;

namespace Events
{
	// 汎用のエフェクト再生要求。粒子かShapeかは名前で解決され、発行側は区別しない。
	struct PlayEffect : public Event
	{
		std::string			name;
		Math::Vector3		position;
		Math::Vector3		direction = Math::Vector3::Zero;	// ゼロなら方向なし

		Handle<GameObject>	follow;				// 指定すると、そのオブジェクトの位置へ追従し、死んだら終了する
		bool				loop = false;		// 継続/リピート再生(粒子)。Stopか追従先の死亡で終わる
		float				maxDuration = 0.0f;	// >0: この秒数で停止(持ち主のStop漏れ対策)
		float				scale = 1.0f;		// Shapeの位置・大きさへの倍率

		// 粒子のみ: >0なら単発で、Converge層がこの秒数ちょうどで収束し、追従先の移動に粒子ごと追従する
		float				convergeDuration = 0.0f;
		float				spawnSpread = 0.0f;	// 0〜1: 発生を収束時間のこの割合へばらけさせる
	};

	// PlayEffectで追従先を指定して出したエフェクトを止める。宛先は(追従先, 名前)
	struct StopEffect : public Event
	{
		Handle<GameObject>	follow;
		std::string			name;
		bool				immediate = false;	// true: 残りの粒子も即座に消す / false: 発生だけ止めて自然に消す
	};

	// Publishヘルパー
	inline void PublishPlayEffect(EventBus& bus, const std::string& name, const Math::Vector3& pos, const Math::Vector3& dir = Math::Vector3::Zero)
	{
		PlayEffect e;
		e.name = name;
		e.position = pos;
		e.direction = dir;
		e.direction.Normalize();

		bus.Publish(e);
	}

	// 移行用の別名(FootDustComponent等の旧呼び出し元向け)。呼び出し元をPublishPlayEffectへ直したら削除する
	inline void PublishGenericEffect(EventBus& bus, const std::string& id, const Math::Vector3& pos, const Math::Vector3& dir = Math::Vector3::Zero)
	{
		PublishPlayEffect(bus, id, pos, dir);
	}

	inline void PublishStopEffect(EventBus& bus, Handle<GameObject> follow, const std::string& name, bool immediate = false)
	{
		StopEffect e;
		e.follow = follow;
		e.name = name;
		e.immediate = immediate;

		bus.Publish(e);
	}
}
