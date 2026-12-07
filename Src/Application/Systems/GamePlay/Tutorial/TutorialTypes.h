#pragma once
#include <string>
#include <unordered_map>
#include <vector>

// チュートリアル用の設定データ。値はTutorialDataTableで生成する。
// guideScreens: 開始時に全体停止で順に表示する説明(複数ページ) / goalScreen: 課題の間ずっと出す達成条件。空なら出さない。

struct EnemySpawnData
{
	std::string prefabId; // PrefabCatalogに登録したid
	Math::Vector3 position;
};

struct ReachAreaData
{
	std::vector<std::string> guideScreens;
	std::string goalScreen;
	std::string triggerPrefabId; // 到達判定用トリガーのPrefab id(範囲はPrefab側で決める)
	Math::Vector3 targetPosition;
};

struct BattleData
{
	std::vector<std::string> guideScreens;
	std::string goalScreen;
	float attackDelay = -1.0f; // 説明が閉じてから敵の攻撃を解禁するまでの秒数(負なら解禁しない)
};

struct ParryData
{
	std::vector<std::string> guideScreens;
	std::string goalScreen;
	std::string promptScreen; // 敵の攻撃直前に出す合図(暗幕なし。敵だけ止めるので全体停止の説明は使えない)
	float attackDelay = -1.0f; // 説明が閉じてから敵の攻撃を解禁するまでの秒数(負なら解禁しない)
	int requiredCount = 0;
	bool pauseOnPrompt = true; // 合図の間に敵を止めるか
	float promptLeadTime = 0.2f; // 判定発生の何秒前に敵を止めて合図を出すか(小さいほど遅い。ガード押下から命中までの時間になる)
};

struct TutorialConfig
{
	// Prefab id → JSONパス。TutorialSceneがPrefabCatalogへ渡す
	std::unordered_map<std::string, std::string> prefabPaths;
	float transitionDelay = 1.5f; // 完了から次のStateへ進むまでの待ち時間(秒)
	float exitDelay = 2.0f; // 全完了からシーン遷移を要求するまでの待ち時間(スキップ時は待たない)

	ReachAreaData move;
	EnemySpawnData enemy; // 攻撃練習から総合練習まで通して相手にする敵
	BattleData attack;
	ParryData parry;
	BattleData finalBattle;

	// 読み込む画面名を描画順(奥→手前)で返す。説明を最前面に描くため、達成条件→合図→説明の順
	std::vector<std::string> CollectUIScreens() const
	{
		std::vector<std::string> screens;
		auto add = [&screens](const std::string& name) { if (!name.empty()) screens.push_back(name); };

		add(move.goalScreen);
		add(attack.goalScreen);
		add(parry.goalScreen);
		add(finalBattle.goalScreen);
		add(parry.promptScreen);
		for (const auto* pages : { &move.guideScreens, &attack.guideScreens, &parry.guideScreens, &finalBattle.guideScreens }) {
			for (const std::string& name : *pages) add(name);
		}
		return screens;
	}
};
