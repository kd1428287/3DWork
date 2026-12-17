
// PlayerJudge.h
#pragma once
#include "../IJudge.h"

class PlayerInputComponent;

// 入力バッファを優先順位表に従って要求(Request)へ変換する判断層。ホストの型は知らない。
class PlayerJudge : public IJudge
{
public:
	explicit PlayerJudge(PlayerInputComponent* input) : input_(input) {}

	void Tick(IActionHost& host, const IJudgeSensors& sensors, float deltaTime) override;

private:
	PlayerInputComponent* input_ = nullptr;
};
