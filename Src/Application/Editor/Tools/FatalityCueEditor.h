#pragma once

#include "nlohmann/json.hpp"
#include "Application/Definitions/Character/Common/FatalityData.h"
#include "Application/Definitions/Physics/ColliderParams.h"
#include "Application/Components/Graphics/Animation/RootMotionExtractor.h"
#include "../Common/EditorPreviewViewport.h"
#include "../Common/UndoHistory.h"
#include "../Common/EditorFileUI.h"
#include "Application/Components/Graphics/Render/WireFrameComponent.h"

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 致命演出のキュー(FatalityData::cues)を、2体のアニメーションを見ながら調整するエディタ
//	敵Prefab(EnemyAIController::data.fatality)を一覧で選び、プレイヤーモデルは別に選ぶ。
//	敵のoneShotAnimations["Fatalized"]の長さを基準に、プレイヤーのplayerClipと同時再生する。
//	キューの位置はボーンに追従するマーカーで表示し、保存はPrefabのfatality.cuesだけを書き換える。
//	EditorHost::Draw() から Update()、EditorHost::RenderPreviewViewports() から
//	RenderPreviewViewport() を呼ぶ
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class FatalityCueEditor
{
public:

	void Update();
	void RenderPreviewViewport();

	// このエディタのウィンドウにフォーカスがあるか(Ctrl+Zなどのショートカットを他エディタと奪い合わないため)
	bool IsFocused() const { return m_focused; }

private:

	// プレビューする1体分(モデル・ルートモーション設定・現在の配置)
	struct Rig
	{
		KdModelWork			model;
		std::string			modelPath;
		Math::Vector3		scale = { 1, 1, 1 };
		RootMotionConfig	rootMotion;
		Math::Matrix		world = Math::Matrix::Identity;
		Math::Vector3		rootAccum = { 0, 0, 0 };	// 現在時刻までのルートモーション移動量
	};

	// ---- ウィンドウ ----
	void DrawTargets();
	void DrawInspector();
	void DrawTimeline();
	void DrawPreviewWindow();
	void DrawUnsavedConfirm(bool canSave);

	// ---- データ ----
	void RequestLoad(const std::string& path);	// 未保存変更があれば確認を挟む
	bool LoadEnemy(const std::string& path);
	void LoadPlayer(const std::string& path);
	bool LoadRig(const std::string& prefabPath, const std::string& clipName, Rig& rig);
	bool Save();
	static bool HasFatality(const nlohmann::json& prefab);		// 敵一覧に出す条件
	static bool IsPlayerPrefab(const nlohmann::json& prefab);	// プレイヤー一覧に出す条件
	float Duration() const { return std::max(m_victimClip.duration, 0.0f); }

	// ---- 編集操作 ----
	void AddCue();
	void DeleteCue(int index);
	void ClampSelection();
	void PushUndo();
	void Undo();
	void Redo();
	void MarkEdited() { m_dirty = true; }

	// ---- プレビュー ----
	void EvaluatePose();
	void EvaluateRig(Rig& rig, const MotionClipData& clip, float duration, float t);
	bool ResolveCue(const FatalityCue& cue, Math::Vector3& pos, Math::Vector3& dir);
	void DrawCueWires();

	// 読み込み状態
	JsonFileList	m_enemyList{ "Asset/Data/Game/Character/", &FatalityCueEditor::HasFatality };
	JsonFileList	m_playerList{ "Asset/Data/Game/Character/", &FatalityCueEditor::IsPlayerPrefab };
	std::string		m_enemyPath;
	std::string		m_playerPath;
	std::string		m_pendingPath;			// 確認ダイアログ後に読み込む敵Prefab
	bool			m_openPopupRequested = false;
	bool			m_loaded = false;
	bool			m_dirty = false;
	bool			m_focused = false;

	nlohmann::ordered_json	m_root;			// 読み込み中の敵Prefab(保存時にcuesだけ差し替える)
	FatalityData			m_fatality;
	MotionClipData			m_victimClip;	// 敵のoneShotAnimations["Fatalized"]

	int		m_selected = -1;
	UndoHistory<std::vector<FatalityCue>>	m_history;

	// 再生
	float	m_time = 0.0f;
	bool	m_playing = false;
	bool	m_loop = true;
	bool	m_draggingCue = false;

	// プレビュー
	EditorPreviewViewport	m_preview;
	Rig						m_victim;
	Rig						m_player;
	Math::Vector3			m_previewTarget = { 0, 1.0f, 0 };
	bool					m_poseDirty = true;
	KdDebugWireFrame		m_wire;

	//=====================================================
	// シングルトンパターン
	//=====================================================
private:
	FatalityCueEditor();
	~FatalityCueEditor() {}

public:
	static FatalityCueEditor& Instance() {
		static FatalityCueEditor instance;
		return instance;
	}
};
