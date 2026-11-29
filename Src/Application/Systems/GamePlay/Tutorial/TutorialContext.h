#pragma once

class PrefabSpawner;
class GameObject;
class PlayerStatusController;
class EventBus;
class TutorialGuide;

// 各Stateが参照する依存をまとめたもの(所有はしない)
struct TutorialContext
{
	GameObject* player = nullptr;
	PlayerStatusController* playerStatus = nullptr;
	PrefabSpawner* prefabSpawner = nullptr;
	EventBus* sceneBus = nullptr;  // シーンのバス(PlayerReached購読・UI画面の要求・時間停止)
	TutorialGuide* guide = nullptr; // 全体停止つきの説明表示。TutorialManagerが設定する
};
