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

	// 全フェーズ共通の敵。生成・撃破・破棄はTutorialManagerが行う
	Handle<GameObject> enemy;
	bool enemyDead = false; // 撃破済み、または生成失敗・破棄済み
	bool attackAllowed = false; // 敵の攻撃許可。Stateが解禁し、Managerが敵へ通知する
};
