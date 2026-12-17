// ScriptedPlayerInputDevice.h
#pragma once
#include "PlayerInputDevice.h"
#include <vector>

// 台本どおりの生入力を1フレームずつ返す。シナリオの再現(前後比較)用。
class ScriptedPlayerInputDevice : public IPlayerInputDevice
{
public:
	// 同じ入力をframesフレーム返す。*Pressedは区間の先頭1フレームだけ立てる。
	ScriptedPlayerInputDevice& Hold(int frames, const PlayerRawInput& raw)
	{
		if (frames > 0) {
			steps_.push_back({ frames, raw });
			length_ += frames;
		}
		return *this;
	}
	ScriptedPlayerInputDevice& Idle(int frames) { return Hold(frames, PlayerRawInput{}); }

	// 次の入力をトレースのF=frameから始める(それまでは無入力で埋める)。すでに過ぎていれば何もしない。
	ScriptedPlayerInputDevice& At(int frame)
	{
		const int pad = frame - 1 - length_;
		if (pad > 0) Idle(pad);
		return *this;
	}

	PlayerRawInput Poll() override
	{
		if (IsFinished()) return PlayerRawInput{};

		PlayerRawInput raw = steps_[index_].raw;
		if (elapsed_ > 0) {
			raw.attackPressed = raw.evadePressed = raw.guardPressed = raw.lockPressed = false;
		}
		if (++elapsed_ >= steps_[index_].frames) {
			++index_;
			elapsed_ = 0;
		}
		return raw;
	}

	bool IsFinished() const { return index_ >= steps_.size(); }
	void Restart() { index_ = 0; elapsed_ = 0; }

	// --- 入力の組み立て補助 ---
	static PlayerRawInput Move(float x, float y, bool dash = false)
	{
		PlayerRawInput raw;
		raw.moveAxis = Math::Vector2(x, y);
		raw.dashHeld = dash;
		return raw;
	}
	static PlayerRawInput Attack()
	{
		PlayerRawInput raw;
		raw.attackPressed = raw.attackHeld = true;
		return raw;
	}
	static PlayerRawInput Evade(float x = 0.0f, float y = 0.0f)
	{
		PlayerRawInput raw;
		raw.moveAxis = Math::Vector2(x, y);
		raw.evadePressed = true;
		return raw;
	}
	static PlayerRawInput Guard()
	{
		PlayerRawInput raw;
		raw.guardPressed = raw.guardHeld = true;
		return raw;
	}
	// Attack+Guardの同時押し(Chargeに合成される)。
	static PlayerRawInput Chord()
	{
		PlayerRawInput raw;
		raw.attackPressed = raw.attackHeld = true;
		raw.guardPressed = raw.guardHeld = true;
		return raw;
	}
	static PlayerRawInput LockToggle()
	{
		PlayerRawInput raw;
		raw.lockPressed = true;
		return raw;
	}

private:
	struct Step
	{
		int frames;
		PlayerRawInput raw;
	};

	std::vector<Step> steps_;
	size_t index_ = 0;
	int elapsed_ = 0;
	int length_ = 0; // 台本の総フレーム数
};
