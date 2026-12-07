#include "Application/main.h"

#include "FatalityCueEditor.h"
#include "Application/Definitions/Character/Enemy/EnemyDefinitionJson.h"

#include "../EditorHost.h"
#include "../Common/EditorUtil.h"
#include "../Common/ComponentInspector.h"
#include "../Common/PrefabJson.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cmath>

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 内部ヘルパー
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
namespace
{
	constexpr float kSimStep = 1.0f / 60.0f;	// プレビューのシミュレーション刻み(秒の編集スナップも兼ねる)
	const char* const kAnchorNames[2] = { "Victim(敵)", "Player" };

	// 左:対象 / 中央:Inspector / 右:Preview / 下:Timeline
	void SetupDockLayout(ImGuiID dockspaceId, const ImVec2& size)
	{
		ImGui::DockBuilderRemoveNode(dockspaceId);
		ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
		ImGui::DockBuilderSetNodeSize(dockspaceId, size);

		ImGuiID center = dockspaceId;
		ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.2f, nullptr, &center);
		ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.3f, nullptr, &center);
		ImGuiID preview = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.6f, nullptr, &center);

		ImGui::DockBuilderDockWindow("Fatality Targets", left);
		ImGui::DockBuilderDockWindow("Fatality Inspector", center);
		ImGui::DockBuilderDockWindow("Fatality Preview", preview);
		ImGui::DockBuilderDockWindow("Fatality Timeline", bottom);

		ImGui::DockBuilderFinish(dockspaceId);
	}

	float SnapSec(float v) { return std::max(0.0f, std::round(v / kSimStep) * kSimStep); }

	// ActionEditor.cppの同名ヘルパーと同じ内容(共通化は未対応)
	RootMotionAxis ParseAxis(const std::string& s, RootMotionAxis fallback)
	{
		if (s == "X") return RootMotionAxis::X;
		if (s == "Y") return RootMotionAxis::Y;
		if (s == "Z") return RootMotionAxis::Z;
		return fallback;
	}

	RootMotionConfig ReadRootMotionConfig(const nlohmann::json& j)
	{
		RootMotionConfig c;
		c.boneName = j.value("boneName", c.boneName);
		c.unitScale = j.value("unitScale", c.unitScale);
		c.forwardAxis = ParseAxis(j.value("forwardAxis", std::string()), c.forwardAxis);
		c.forwardSign = j.value("forwardSign", c.forwardSign);
		c.rightAxis = ParseAxis(j.value("rightAxis", std::string()), c.rightAxis);
		c.rightSign = j.value("rightSign", c.rightSign);
		c.extractRotation = j.value("extractRotation", c.extractRotation);
		c.yawSign = j.value("yawSign", c.yawSign);
		return c;
	}

	// typeが一致するコンポーネントのparamsを持つか(一覧の絞り込み用)
	const nlohmann::json* FindComponentJson(const nlohmann::json& prefab, const char* type)
	{
		if (!prefab.is_object() || !prefab.contains("components") || !prefab["components"].is_array()) return nullptr;

		for (const auto& c : prefab["components"])
		{
			if (c.is_object() && c.value("type", std::string()) == type) return &c;
		}
		return nullptr;
	}
}

FatalityCueEditor::FatalityCueEditor()
{
	EditorPreviewViewport::Settings settings;
	settings.UseMaskRT = false;
	settings.InitialDistance = 6.0f;
	settings.MinDistance = 0.5f;
	settings.MaxDistance = 60.0f;
	settings.WheelSensitivity = 0.6f;
	m_preview.Configure(settings);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 毎フレームの更新(ImGuiウィンドウ + 再生の進行)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FatalityCueEditor::Update()
{
	const bool wasFocused = m_focused;
	m_focused = false;

	ImGuiIO& io = ImGui::GetIO();

	if (wasFocused && !io.WantTextInput && io.KeyCtrl)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
		{
			if (io.KeyShift) { Redo(); }
			else { Undo(); }
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Y, false)) { Redo(); }
	}

	if (m_playing)
	{
		const float total = Duration();
		if (m_loaded && total > 0.0f)
		{
			m_time += io.DeltaTime;
			if (m_time >= total)
			{
				if (m_loop) { m_time = 0.0f; }
				else { m_time = total; m_playing = false; }
			}
			m_poseDirty = true;
		}
		else
		{
			m_playing = false;
		}
	}

	ImGuiViewport* mainViewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(
		ImVec2(mainViewport->Pos.x + mainViewport->Size.x + 20.0f, mainViewport->Pos.y + 40.0f),
		ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(1200.0f, 760.0f), ImGuiCond_FirstUseEver);

	ImGui::Begin("Fatality Cue Editor Window");
	{
		ImGuiID dockId = ImGui::GetID("FatalityCueDockSpace");
		if (ImGui::DockBuilderGetNode(dockId) == nullptr)
		{
			SetupDockLayout(dockId, ImGui::GetContentRegionAvail());
		}
		ImGui::DockSpace(dockId, ImVec2(0, 0));
	}
	ImGui::End();

	DrawTargets();
	DrawInspector();
	DrawTimeline();
	DrawPreviewWindow();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 対象ウィンドウ(敵Prefab・プレイヤーモデルの選択と保存)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FatalityCueEditor::DrawTargets()
{
	ImGui::Begin("Fatality Targets");
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }

	if (ImGui::CollapsingHeader("Enemy(致命データあり)", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::PushID("enemy");
		std::string path;
		if (m_enemyList.Draw(m_enemyPath, path, 120.0f)) { RequestLoad(path); }
		ImGui::PopID();
	}

	if (ImGui::CollapsingHeader("Player(プレイヤー側のモデル)", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::PushID("player");
		std::string path;
		if (m_playerList.Draw(m_playerPath, path, 100.0f)) { LoadPlayer(path); }
		ImGui::PopID();
	}

	ImGui::BeginDisabled(!m_loaded || !m_dirty);
	if (ImGui::Button("Save")) { Save(); }
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::BeginDisabled(!m_history.CanUndo());
	if (ImGui::Button("Undo")) { Undo(); }
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::BeginDisabled(!m_history.CanRedo());
	if (ImGui::Button("Redo")) { Redo(); }
	ImGui::EndDisabled();

	if (!m_loaded)
	{
		ImGui::TextDisabled("一覧から敵を選んでください");
		DrawUnsavedConfirm(true);
		ImGui::End();
		return;
	}

	ImGui::TextDisabled("%s%s", m_enemyPath.c_str(), m_dirty ? " *" : "");
	ImGui::Separator();

	const ImVec4 warnCol(1.0f, 0.8f, 0.2f, 1.0f);
	ImGui::Text("再生長(敵のFatalized): %.3f s", Duration());
	ImGui::Text("敵クリップ: %s", m_victimClip.animationName.c_str());
	ImGui::Text("プレイヤークリップ: %s", m_fatality.playerClip.animationName.c_str());

	if (Duration() <= 0.0f) { ImGui::TextColored(warnCol, "oneShotAnimationsにFatalized(duration>0)がありません"); }
	if (!m_victim.model.IsEnable()) { ImGui::TextColored(warnCol, "敵モデルを読み込めていません"); }
	if (m_playerPath.empty()) { ImGui::TextColored(warnCol, "プレイヤーのPrefabを選ぶと2体で再生します"); }
	else if (!m_player.model.IsEnable()) { ImGui::TextColored(warnCol, "プレイヤーモデルを読み込めていません"); }

	// 読み込みで内容が差し替わるため、一覧を描き終えてから処理する
	DrawUnsavedConfirm(true);

	ImGui::End();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// Inspector(キュー一覧と、選択中のキューの編集)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FatalityCueEditor::DrawInspector()
{
	ImGui::Begin("Fatality Inspector");
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }

	if (!m_loaded)
	{
		ImGui::TextDisabled("敵を選択してください");
		ImGui::End();
		return;
	}

	const float total = Duration();
	std::vector<FatalityCue>& cues = m_fatality.cues;

	if (ImGui::Button("Add cue (現在時刻)")) { AddCue(); }
	ImGui::SameLine();
	ImGui::BeginDisabled(m_selected < 0);
	if (ImGui::Button("Delete")) { DeleteCue(m_selected); }
	ImGui::EndDisabled();

	// キュー一覧(並びは保存順のまま)
	ImGui::BeginChild("##cuelist", ImVec2(0, 110.0f), true);
	for (int i = 0; i < (int)cues.size(); ++i)
	{
		const FatalityCue& c = cues[i];
		char label[192];
		snprintf(label, sizeof(label), "%d: %.3f (%.2fs) %s %s [%d]", i, c.phase, c.phase * total,
			(c.anchor == FatalityCueAnchor::Player) ? "Player" : "Victim", c.bone.c_str(),
			c.actions.is_array() ? (int)c.actions.size() : 0);
		if (ImGui::Selectable(label, i == m_selected)) { m_selected = i; }
	}
	ImGui::EndChild();

	if (m_selected < 0 || m_selected >= (int)cues.size())
	{
		ImGui::TextDisabled("キューを選択してください");
		ImGui::End();
		return;
	}

	FatalityCue& cue = cues[m_selected];
	ImGui::Separator();

	// 変更の開始(IsItemActivated)でUndo用スナップショットを取る
	if (total > 0.0f)
	{
		float sec = cue.phase * total;
		if (ImGui::DragFloat("time (s)", &sec, kSimStep, 0.0f, total, "%.3f"))
		{
			cue.phase = std::clamp(sec / total, 0.0f, 1.0f);
			MarkEdited();
		}
		if (ImGui::IsItemActivated()) { PushUndo(); }
		ImGui::SameLine();
		ImGui::TextDisabled("%d f @60", (int)std::round(cue.phase * total * 60.0f));
	}
	if (ImGui::DragFloat("phase (0-1)", &cue.phase, 0.001f, 0.0f, 1.0f, "%.4f")) { MarkEdited(); }
	if (ImGui::IsItemActivated()) { PushUndo(); }

	int anchor = (int)cue.anchor;
	if (ImGui::Combo("anchor", &anchor, kAnchorNames, 2))
	{
		PushUndo();
		cue.anchor = (FatalityCueAnchor)anchor;
		MarkEdited();
	}

	{
		char buf[128];
		snprintf(buf, sizeof(buf), "%s", cue.bone.c_str());
		if (ImGui::InputText("bone (空=原点)", buf, sizeof(buf))) { cue.bone = buf; MarkEdited(); }
		if (ImGui::IsItemActivated()) { PushUndo(); }

		// ボーン名が実際のモデルにあるかを表示する
		Rig& rig = (cue.anchor == FatalityCueAnchor::Player) ? m_player : m_victim;
		if (!cue.bone.empty())
		{
			if (!rig.model.IsEnable()) { ImGui::TextDisabled("(モデル未読み込み)"); }
			else if (rig.model.FindNode(cue.bone) == nullptr) { ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "ボーンが見つかりません"); }
		}
	}

	if (ImGui::DragFloat3("offset (ボーンローカル)", &cue.offset.x, 0.005f)) { MarkEdited(); }
	if (ImGui::IsItemActivated()) { PushUndo(); }
	if (ImGui::DragFloat3("direction (ボーンローカル)", &cue.direction.x, 0.01f)) { MarkEdited(); }
	if (ImGui::IsItemActivated()) { PushUndo(); }

	ImGui::Separator();
	ImGui::TextDisabled("actions(SE / Effect / CameraShake など)");
	if (!cue.actions.is_array()) { cue.actions = nlohmann::json::array(); }
	if (ComponentInspector::DrawFeedbackActions(cue.actions, false, [this]() { PushUndo(); })) { MarkEdited(); }

	ImGui::End();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// タイムライン(再生操作・2体のクリップ帯・キューのマーカー)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FatalityCueEditor::DrawTimeline()
{
	ImGui::Begin("Fatality Timeline");
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }

	const float total = Duration();
	if (!m_loaded || total <= 0.0f)
	{
		ImGui::TextDisabled("敵を選択してください(oneShotAnimationsにFatalizedが必要)");
		ImGui::End();
		return;
	}

	if (ImGui::Button(m_playing ? "Pause" : "Play"))
	{
		if (!m_playing && m_time >= total) { m_time = 0.0f; }
		m_playing = !m_playing;
		m_poseDirty = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Stop"))
	{
		m_playing = false;
		m_time = 0.0f;
		m_poseDirty = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("<")) { m_playing = false; m_time = std::clamp(SnapSec(m_time - kSimStep), 0.0f, total); m_poseDirty = true; }
	ImGui::SameLine();
	if (ImGui::Button(">")) { m_playing = false; m_time = std::clamp(SnapSec(m_time + kSimStep), 0.0f, total); m_poseDirty = true; }
	ImGui::SameLine();
	ImGui::Checkbox("Loop", &m_loop);
	ImGui::SameLine();
	ImGui::Text("%.3f / %.3f s  (%d / %d f @60)  phase %.3f", m_time, total,
		(int)std::round(m_time * 60.0f), (int)std::round(total * 60.0f), m_time / total);

	ImDrawList* dl = ImGui::GetWindowDrawList();
	ImGuiIO& io = ImGui::GetIO();

	const float width = std::max(ImGui::GetContentRegionAvail().x - 8.0f, 100.0f);
	constexpr float kBar = 18.0f;
	constexpr float kCueRow = 26.0f;
	constexpr float kHeight = kBar * 2.0f + kCueRow;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float pxPerSec = width / total;

	// 背景クリック・ドラッグでシーク
	ImGui::InvisibleButton("##scrub", ImVec2(width, kHeight));
	const float mouseSec = (io.MousePos.x - origin.x) / pxPerSec;
	if (ImGui::IsItemActive())
	{
		m_time = std::clamp(mouseSec, 0.0f, total);
		m_playing = false;
		m_poseDirty = true;
	}

	// 目盛り
	for (float s = 0.0f; s <= total + 0.0001f; s += 0.5f)
	{
		const float x = origin.x + s * pxPerSec;
		const bool whole = (std::fmod(s, 1.0f) < 0.01f);
		dl->AddLine(ImVec2(x, origin.y + kHeight), ImVec2(x, origin.y + kHeight + (whole ? 6.0f : 3.0f)), IM_COL32(150, 150, 150, 255));
	}

	// 2体のクリップ帯(どちらもFatalizedの長さに揃えて再生する)
	const float endX = origin.x + total * pxPerSec;
	auto drawBar = [&](float y, ImU32 color, const char* who, const std::string& clip)
		{
			dl->AddRectFilled(ImVec2(origin.x, y), ImVec2(endX, y + kBar), color);
			dl->AddRect(ImVec2(origin.x, y), ImVec2(endX, y + kBar), IM_COL32(20, 20, 20, 255));
			char text[160];
			snprintf(text, sizeof(text), "%s: %s", who, clip.c_str());
			dl->PushClipRect(ImVec2(origin.x, y), ImVec2(endX, y + kBar), true);
			dl->AddText(ImVec2(origin.x + 4.0f, y + 2.0f), IM_COL32(255, 255, 255, 255), text);
			dl->PopClipRect();
		};
	drawBar(origin.y, IM_COL32(70, 110, 200, 255), "Player", m_fatality.playerClip.animationName);
	drawBar(origin.y + kBar, IM_COL32(200, 70, 70, 255), "Victim", m_victimClip.animationName);

	// キューのマーカー(ひし形)。通過済みは緑、選択中は黄
	const float cueY = origin.y + kBar * 2.0f + kCueRow * 0.5f;
	const float cur = m_time / total;
	for (int i = 0; i < (int)m_fatality.cues.size(); ++i)
	{
		const FatalityCue& c = m_fatality.cues[i];
		const float x = origin.x + std::clamp(c.phase, 0.0f, 1.0f) * total * pxPerSec;
		const bool sel = (i == m_selected);
		const ImU32 col = sel ? IM_COL32(255, 230, 60, 255) : (c.phase <= cur + 0.0001f ? IM_COL32(90, 230, 110, 255) : IM_COL32(170, 170, 170, 255));
		const float r = sel ? 8.0f : 6.0f;
		dl->AddQuadFilled(ImVec2(x, cueY - r), ImVec2(x + r, cueY), ImVec2(x, cueY + r), ImVec2(x - r, cueY), col);
		dl->AddQuad(ImVec2(x, cueY - r), ImVec2(x + r, cueY), ImVec2(x, cueY + r), ImVec2(x - r, cueY), IM_COL32(20, 20, 20, 255));
	}

	// 再生位置
	const float px = origin.x + m_time * pxPerSec;
	dl->AddLine(ImVec2(px, origin.y - 4.0f), ImVec2(px, origin.y + kHeight + 4.0f), IM_COL32(255, 255, 255, 255), 2.0f);

	// マーカーのドラッグ(1/60秒刻み)。クリックで選択
	for (int i = 0; i < (int)m_fatality.cues.size(); ++i)
	{
		FatalityCue& c = m_fatality.cues[i];
		const float x = origin.x + std::clamp(c.phase, 0.0f, 1.0f) * total * pxPerSec;

		ImGui::SetCursorScreenPos(ImVec2(x - 7.0f, origin.y + kBar * 2.0f + 2.0f));
		ImGui::PushID(i);
		ImGui::InvisibleButton("##cue", ImVec2(14.0f, kCueRow - 4.0f));

		if (ImGui::IsItemActivated()) { m_selected = i; PushUndo(); m_draggingCue = true; }
		if (ImGui::IsItemActive())
		{
			c.phase = std::clamp(SnapSec(mouseSec) / total, 0.0f, 1.0f);
			m_time = c.phase * total;	// 動かしている瞬間のポーズを見ながら合わせる
			m_poseDirty = true;
			MarkEdited();
		}
		if (ImGui::IsItemDeactivated()) { m_draggingCue = false; }
		if (ImGui::IsItemHovered() || ImGui::IsItemActive())
		{
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
			ImGui::SetTooltip("%d: %.3f s  (phase %.3f)", i, c.phase * total, c.phase);
		}
		ImGui::PopID();
	}

	ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + kHeight + 10.0f));
	ImGui::Dummy(ImVec2(width, 0.0f));

	ImGui::End();
}

void FatalityCueEditor::DrawPreviewWindow()
{
	m_preview.DrawWindow("Fatality Preview", 0, [this]()
		{
			if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }
			if (!m_loaded) { return; }

			const float total = Duration();
			char text[128];
			snprintf(text, sizeof(text), "t=%.3fs  phase %.3f", m_time, (total > 0.0f) ? m_time / total : 0.0f);

			const ImVec2 pos = m_preview.GetScreenPos();
			ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x + 8.0f, pos.y + 8.0f), IM_COL32(255, 255, 255, 255), text);
		});
}

// 専用カメラ・専用バッファへ、2体のモデルとキューのマーカーを描画する
void FatalityCueEditor::RenderPreviewViewport()
{
	if (!m_preview.IsReady()) { return; }

	if (m_poseDirty) { EvaluatePose(); }

	m_preview.Render(m_previewTarget, [this]()
		{
			Rig* rigs[2] = { &m_victim, &m_player };
			for (Rig* rig : rigs)
			{
				if (rig->model.IsEnable() && rig->model.NeedCalcNodeMatrices()) { rig->model.CalcNodeMatrices(); }
			}

			auto& shader = KdShaderManager::Instance().m_StandardShader;
			shader.BeginGenerateDepthMapFromLight();
			for (Rig* rig : rigs) { if (rig->model.IsEnable()) { shader.DrawModel(rig->model, rig->world); } }
			shader.EndGenerateDepthMapFromLight();
			shader.BeginLit();
			for (Rig* rig : rigs) { if (rig->model.IsEnable()) { shader.DrawModel(rig->model, rig->world); } }
			shader.EndLit();

			DrawCueWires();
		});
}

// 時刻m_timeのポーズを作る。敵はワールド原点、プレイヤーは致命の配置(placement)に置く
void FatalityCueEditor::EvaluatePose()
{
	m_poseDirty = false;

	const float duration = Duration();
	const float t = std::clamp(m_time, 0.0f, std::max(duration, 0.0f));

	// 敵(プレイヤーの正面側が-Zになる向きで原点に置く)
	EvaluateRig(m_victim, m_victimClip, duration, t);
	m_victim.world = Math::Matrix::CreateScale(m_victim.scale) * Math::Matrix::CreateTranslation(m_victim.rootAccum);

	// プレイヤー(実行時と同じく、敵のローカル空間のlocalOffset・relativeYawで配置する)
	EvaluateRig(m_player, m_fatality.playerClip, duration, t);
	const FatalityPlacement& placement = m_fatality.placement;
	const Math::Quaternion rot = Math::Quaternion::CreateFromAxisAngle(Math::Vector3::Up, placement.relativeYaw);
	m_player.world = Math::Matrix::CreateScale(m_player.scale)
		* Math::Matrix::CreateFromQuaternion(rot)
		* Math::Matrix::CreateTranslation(placement.localOffset + Math::Vector3::Transform(m_player.rootAccum, rot));
}

// 実行時と同じ手順(クリップをduration秒へ収めて再生)で、時刻tのポーズを作る。
// 毎回先頭から1/60秒刻みで進めるので、シークも逆再生も同じ結果になる(ブレンドは省略)
void FatalityCueEditor::EvaluateRig(Rig& rig, const MotionClipData& clip, float duration, float t)
{
	rig.rootAccum = Math::Vector3::Zero;
	if (!rig.model.IsEnable() || duration <= 0.0f) { return; }

	const auto anim = rig.model.GetAnimation(clip.animationName);
	if (anim == nullptr) { return; }

	KdAnimator animator;
	RootMotionExtractor rootMotion;
	rootMotion.SetConfig(rig.rootMotion);

	animator.SetAnimation(anim, false, clip.startFrame, clip.endFrame);
	rootMotion.SetActive(clip.useRootMotion);
	rootMotion.NotifyAnimationChanged(false);

	// Playと同じ速度スケーリング(クリップの尺 ÷ duration)
	const float speed = animator.GetDuration() / duration;
	const bool useSegments = !clip.segments.empty();
	MotionClipData timing;
	if (useSegments) { timing = clip; timing.duration = duration; }
	const int steps = (int)(std::min(t, duration) / kSimStep + 0.0001f) + 1;

	for (int s = 0; s < steps; ++s)
	{
		rootMotion.PrepareFrame(rig.model);
		if (useSegments) { animator.ApplyAtNormalizedTime(rig.model.WorkNodes(), timing.EvaluatePosition((float)s * kSimStep)); }
		else { animator.AdvanceTime(rig.model.WorkNodes(), kSimStep * speed); }
		rootMotion.FinalizeFrame(false);
		rig.rootAccum += rootMotion.ConsumeDelta();
	}
}

// キューの基準(ボーン)の現在姿勢から、位置と向きを求める(実行時のPlayCueと同じ計算)
bool FatalityCueEditor::ResolveCue(const FatalityCue& cue, Math::Vector3& pos, Math::Vector3& dir)
{
	Rig& rig = (cue.anchor == FatalityCueAnchor::Player) ? m_player : m_victim;
	if (!rig.model.IsEnable()) { return false; }

	Math::Matrix world = rig.world;
	if (!cue.bone.empty())
	{
		const KdModelWork::Node* node = rig.model.FindNode(cue.bone);
		if (node == nullptr) { return false; }
		world = node->m_worldTransform * rig.world;
	}
	else
	{
		// 原点基準はスケールを除く(実行時のGetUnscaledMatrixと同じ)
		Math::Vector3 s, p;
		Math::Quaternion r;
		if (rig.world.Decompose(s, r, p)) { world = Math::Matrix::CreateFromQuaternion(r) * Math::Matrix::CreateTranslation(p); }
	}

	pos = Math::Vector3::Transform(cue.offset, world);
	dir = Math::Vector3::TransformNormal(cue.direction, world);
	if (dir.LengthSquared() < 1e-6f) { dir = Math::Vector3::Up; }
	dir.Normalize();
	return true;
}

// 各キューの位置を球、向きを細い線で描く。選択中は黄、通過済みは緑、未到達は灰
void FatalityCueEditor::DrawCueWires()
{
	const float total = Duration();
	const float cur = (total > 0.0f) ? m_time / total : 0.0f;

	for (int i = 0; i < (int)m_fatality.cues.size(); ++i)
	{
		const FatalityCue& cue = m_fatality.cues[i];

		Math::Vector3 pos, dir;
		if (!ResolveCue(cue, pos, dir)) { continue; }

		const bool sel = (i == m_selected);
		const Math::Color col = sel ? Math::Color(1.0f, 0.9f, 0.2f, 1.0f)
			: (cue.phase <= cur + 0.0001f ? Math::Color(0.3f, 1.0f, 0.4f, 1.0f) : Math::Color(0.6f, 0.6f, 0.6f, 1.0f));

		ColliderShapeParams sphere;
		sphere.shape = "Sphere";
		sphere.radius = sel ? 0.09f : 0.06f;

		ColliderShapeParams line;
		line.shape = "Capsule";
		line.radius = 0.012f;
		line.capsuleEnd = dir * 0.35f;

		const Math::Matrix world = Math::Matrix::CreateTranslation(pos);
		WireFrameComponent::AddShapeWire(m_wire, ToPreviewEntry(sphere), world, col);
		WireFrameComponent::AddShapeWire(m_wire, ToPreviewEntry(line), world, col);
	}

	m_wire.Draw();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// Prefabの読み込みと保存
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool FatalityCueEditor::HasFatality(const nlohmann::json& prefab)
{
	const nlohmann::json* ai = FindComponentJson(prefab, "EnemyAIController");
	if (ai == nullptr || !ai->contains("params") || !(*ai)["params"].is_object()) { return false; }

	const nlohmann::json& params = (*ai)["params"];
	return params.contains("data") && params["data"].is_object()
		&& params["data"].contains("fatality") && params["data"]["fatality"].is_object();
}

bool FatalityCueEditor::IsPlayerPrefab(const nlohmann::json& prefab)
{
	return FindComponentJson(prefab, "PlayerAttackSelector") != nullptr;
}

void FatalityCueEditor::RequestLoad(const std::string& path)
{
	if (!m_dirty) { LoadEnemy(path); return; }

	m_pendingPath = path;
	m_openPopupRequested = true;
}

// 保存に失敗したら読み込まない
void FatalityCueEditor::DrawUnsavedConfirm(bool canSave)
{
	const auto choice = EditorFileUI::DrawUnsavedPopup(m_openPopupRequested, canSave);
	if (choice == EditorFileUI::UnsavedChoice::Discard || (choice == EditorFileUI::UnsavedChoice::Save && Save()))
	{
		LoadEnemy(m_pendingPath);
	}
}

bool FatalityCueEditor::LoadEnemy(const std::string& path)
{
	nlohmann::ordered_json root;
	if (!JsonLoader::Load(path, root))
	{
		KdDebugGUI::Instance().AddLog("FatalityCueEditor: Prefab読み込み失敗 %s\n", path.c_str());
		return false;
	}

	nlohmann::ordered_json* ai = PrefabJson::FindComponent(root, "EnemyAIController");
	if (ai == nullptr || !ai->contains("params") || !(*ai)["params"].contains("data") || !(*ai)["params"]["data"].contains("fatality"))
	{
		KdDebugGUI::Instance().AddLog("FatalityCueEditor: fatalityが見つかりません(EnemyAIController::data)\n");
		return false;
	}

	const nlohmann::ordered_json& data = (*ai)["params"]["data"];
	FatalityData fatality;
	MotionClipData victimClip;
	try
	{
		fatality = PrefabJson::ToJson(data["fatality"]).get<FatalityData>();

		// 被致命クリップが無いとプレビューできない(キューの編集だけは可能)
		if (data.contains("oneShotAnimations") && data["oneShotAnimations"].contains("Fatalized"))
		{
			victimClip = PrefabJson::ToJson(data["oneShotAnimations"]["Fatalized"]).get<MotionClipData>();
		}
	}
	catch (const nlohmann::json::exception& e)
	{
		KdDebugGUI::Instance().AddLog("FatalityCueEditor: データの変換に失敗 %s\n", e.what());
		return false;
	}

	for (FatalityCue& c : fatality.cues)
	{
		if (!c.actions.is_array()) { c.actions = nlohmann::json::array(); }
	}

	m_root = std::move(root);
	m_enemyPath = path;
	m_fatality = std::move(fatality);
	m_victimClip = std::move(victimClip);

	LoadRig(path, m_victimClip.animationName, m_victim);
	if (!m_playerPath.empty()) { LoadRig(m_playerPath, m_fatality.playerClip.animationName, m_player); }

	// カメラは2体の中間を見る
	const float height = 0.9f * std::max(m_victim.scale.y, m_player.scale.y);
	m_previewTarget = Math::Vector3(m_fatality.placement.localOffset.x * 0.5f, height, m_fatality.placement.localOffset.z * 0.5f);

	m_history.Clear();
	m_dirty = false;
	m_loaded = true;
	m_selected = m_fatality.cues.empty() ? -1 : 0;
	m_time = 0.0f;
	m_playing = false;
	m_poseDirty = true;

	KdDebugGUI::Instance().AddLog("FatalityCueEditor: 読み込みました %s\n", path.c_str());
	return true;
}

void FatalityCueEditor::LoadPlayer(const std::string& path)
{
	m_playerPath = path;
	if (!m_loaded) { return; }

	LoadRig(path, m_fatality.playerClip.animationName, m_player);
	m_poseDirty = true;
}

// Prefabからモデル・アニメーションフォルダ・ルートモーション設定・scaleを読み、プレビュー用のRigを作る
bool FatalityCueEditor::LoadRig(const std::string& prefabPath, const std::string& clipName, Rig& rig)
{
	nlohmann::ordered_json root;
	if (!JsonLoader::Load(prefabPath, root))
	{
		KdDebugGUI::Instance().AddLog("FatalityCueEditor: Prefab読み込み失敗 %s\n", prefabPath.c_str());
		return false;
	}

	rig.scale = PrefabJson::ReadScale(root);

	std::string modelPath, animDir;
	if (nlohmann::ordered_json* mr = PrefabJson::FindComponent(root, "ModelRender"))
	{
		if (mr->contains("params"))
		{
			const EditorUtil::ModelRef ref = EditorUtil::ReadModelRef((*mr)["params"]);
			modelPath = ref.model;
			animDir = ref.animations;
		}
	}

	rig.rootMotion = RootMotionConfig();
	if (nlohmann::ordered_json* ma = PrefabJson::FindComponent(root, "ModelAnimator"))
	{
		if (ma->contains("params") && (*ma)["params"].contains("rootMotion"))
		{
			rig.rootMotion = ReadRootMotionConfig(PrefabJson::ToJson((*ma)["params"]["rootMotion"]));
		}
	}

	if (modelPath != rig.modelPath || !rig.model.IsEnable())
	{
		rig.modelPath = modelPath;
		rig.model = KdModelWork();

		if (std::shared_ptr<KdModelData> data = KdAssets::Instance().m_modeldatas.GetData(modelPath))
		{
			rig.model.SetModelData(data);
		}
		else
		{
			KdDebugGUI::Instance().AddLog("FatalityCueEditor: モデル読み込み失敗 %s\n", modelPath.c_str());
			return false;
		}
	}

	// 必要なクリップが未登録の時だけアニメーションフォルダを読み込む
	const bool hasClip = !clipName.empty() && rig.model.GetAnimation(clipName);
	if (!hasClip && !animDir.empty())
	{
		if (std::shared_ptr<KdModelData> data = KdAssets::Instance().m_modeldatas.GetData(modelPath))
		{
			data->LoadAnimationDirectory(animDir);
		}
	}
	return true;
}

// Prefabのfatality.cuesだけを差し替えて書き出す(他のキーは読み込み時のまま)
bool FatalityCueEditor::Save()
{
	if (!m_loaded) { return false; }

	nlohmann::ordered_json* ai = PrefabJson::FindComponent(m_root, "EnemyAIController");
	if (ai == nullptr) { return false; }

	nlohmann::ordered_json& fatality = (*ai)["params"]["data"]["fatality"];
	if (m_fatality.cues.empty()) { fatality.erase("cues"); }
	else { fatality["cues"] = nlohmann::ordered_json(m_fatality.cues); }

	if (!JsonLoader::Save(m_enemyPath, m_root))
	{
		KdDebugGUI::Instance().AddLog("FatalityCueEditor: 保存失敗 %s\n", m_enemyPath.c_str());
		return false;
	}

	m_dirty = false;
	KdDebugGUI::Instance().AddLog("FatalityCueEditor: 保存しました %s\n", m_enemyPath.c_str());

	// シーンの再読み込みはエディタを閉じた時に行う
	EditorHost::Instance().MarkSceneDirty();
	return true;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 編集操作
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 現在時刻に新しいキューを足す。基準・ボーン・位置は選択中のキューから引き継ぐ(演出は空)
void FatalityCueEditor::AddCue()
{
	if (!m_loaded) { return; }
	PushUndo();

	FatalityCue cue;
	if (m_selected >= 0 && m_selected < (int)m_fatality.cues.size())
	{
		const FatalityCue& src = m_fatality.cues[m_selected];
		cue.anchor = src.anchor;
		cue.bone = src.bone;
		cue.offset = src.offset;
		cue.direction = src.direction;
	}
	const float total = Duration();
	if (total > 0.0f) { cue.phase = std::clamp(SnapSec(m_time) / total, 0.0f, 1.0f); }
	cue.actions = nlohmann::json::array();

	m_fatality.cues.push_back(std::move(cue));
	m_selected = (int)m_fatality.cues.size() - 1;
	MarkEdited();
}

void FatalityCueEditor::DeleteCue(int index)
{
	if (index < 0 || index >= (int)m_fatality.cues.size()) { return; }
	PushUndo();

	m_fatality.cues.erase(m_fatality.cues.begin() + index);
	ClampSelection();
	MarkEdited();
}

void FatalityCueEditor::ClampSelection()
{
	const int count = (int)m_fatality.cues.size();
	if (count == 0) { m_selected = -1; return; }
	m_selected = std::clamp(m_selected, 0, count - 1);
}

void FatalityCueEditor::PushUndo()
{
	m_history.Push(m_fatality.cues);
}

void FatalityCueEditor::Undo()
{
	if (!m_loaded || !m_history.Undo(m_fatality.cues)) { return; }
	ClampSelection();
	MarkEdited();
}

void FatalityCueEditor::Redo()
{
	if (!m_loaded || !m_history.Redo(m_fatality.cues)) { return; }
	ClampSelection();
	MarkEdited();
}
