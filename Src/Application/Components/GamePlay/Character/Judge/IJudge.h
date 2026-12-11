#pragma once
#include "IActionHost.h"
#include "IJudgeSensors.h"

// 判断層。センサーを読み、要求を出し、移動意図を出す。これ以外には触れない。
class IJudge
{
public:
	virtual ~IJudge() = default;
	virtual void Tick(IActionHost& host, const IJudgeSensors& sensors, float deltaTime) = 0;
};
