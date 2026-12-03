#include "Application/main.h"

#include "ActionEditor.h"
#include "Application/Definitions/Character/Enemy/EnemyDefinitionJson.h"
#include "Application/Definitions/Physics/ColliderParamsJson.h"

#include "../EditorHost.h"
#include "../Common/EditorUtil.h"
#include "../Common/ComponentInspector.h"

#include "imgui_internal.h"

#include <cmath>

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 内部ヘルパー
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
namespace
{
	constexpr float kSimStep = 1.0f / 60.0f;	// プレビューのシミュレーション刻み(秒の編集スナップも兼ねる)

	// フェーズ番号は時間順。Chargeは AttackData::charge.isEnabled のときだけ長さを持つ(無効なら0秒扱い)
	constexpr int kPhaseCount = 4;
	constexpr int kPhaseCharge = 0;
	constexpr int kPhaseActive = 2;
	const char* const kPhaseNames[kPhaseCount] = { "Charge", "Windup", "Active", "Recovery" };
	const ImU32 kPhaseColors[kPhaseCount] = { IM_COL32(170, 110, 200, 255), IM_COL32(70, 110, 200, 255), IM_COL32(200, 70, 70, 255), IM_COL32(80, 170, 100, 255) };
	const char* const kTelegraphNames[3] = { "None", "Normal", "Danger" };
	const char* const kEaseNames[4] = { "Linear", "EaseIn", "EaseOut", "EaseInOut" };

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

		ImGui::DockBuilderDockWindow("Action Targets", left);
		ImGui::DockBuilderDockWindow("Action Inspector", center);
		ImGui::DockBuilderDockWindow("Action Preview", preview);
		ImGui::DockBuilderDockWindow("Action Timeline", bottom);

		ImGui::DockBuilderFinish(dockspaceId);
	}

	MotionClipData& PhaseClip(AttackData& a, int i)
	{
		AttackPhaseData& p = a.phaseData;
		return (i == 0) ? a.chargeData.clip : (i == 1) ? p.windup : (i == 2) ? p.active : p.recovery;
	}

	const MotionClipData& PhaseClip(const AttackData& a, int i)
	{
		const AttackPhaseData& p = a.phaseData;
		return (i == 0) ? a.chargeData.clip : (i == 1) ? p.windup : (i == 2) ? p.active : p.recovery;
	}

	// タイムライン上の長さ(秒)。無効なChargeは0
	float PhaseDuration(const AttackData& a, int i)
	{
		if (i == kPhaseCharge && !a.chargeData.isEnabled) { return 0.0f; }
		return std::max(PhaseClip(a, i).duration, 0.0f);
	}

	float PhaseTotalTime(const AttackData& a)
	{
		float total = 0.0f;
		for (int i = 0; i < kPhaseCount; ++i) { total += PhaseDuration(a, i); }
		return total;
	}

	// 時刻tが属するフェーズと、そのフェーズ開始からの経過秒
	int PhaseIndexAt(const AttackData& a, float t, float& local)
	{
		float acc = 0.0f;
		for (int i = 0; i < kPhaseCount; ++i)
		{
			const float d = PhaseDuration(a, i);
			if (t < acc + d || i == kPhaseCount - 1)
			{
				local = t - acc;
				return i;
			}
			acc += d;
		}
		local = 0.0f;
		return 0;
	}

	float SnapSec(float v) { return std::max(0.0f, std::round(v / kSimStep) * kSimStep); }

	// クリップ全体のフレーム数(クリップ自身のFPS基準。startFrame/endFrameと同じ単位)
	int ClipTotalFrames(const KdAnimationData& a)
	{
		return (a.m_fps > 0) ? (int)std::round(a.m_maxLength / 60.0f * (float)a.m_fps) : (int)a.m_maxLength;
	}

	// endFrameが0以下ならクリップ末尾
	int ClipEndFrame(const MotionClipData& c, int total)
	{
		return (c.endFrame <= 0) ? total : std::min(c.endFrame, total);
	}

	nlohmann::ordered_json* FindComponent(nlohmann::ordered_json& node, const char* type)
	{
		if (!node.contains("components") || !node["components"].is_array()) return nullptr;

		for (auto& c : node["components"])
		{
			if (c.value("type", std::string()) == type) return &c;
		}
		return nullptr;
	}

	// ordered_json → json(nlohmann::json専用のfrom_jsonを使うための変換)
	nlohmann::json ToJson(const nlohmann::ordered_json& j)
	{
		return nlohmann::json::parse(j.dump());
	}

	Math::Vector3 ReadScale(const nlohmann::ordered_json& node)
	{
		try
		{
			if (node.contains("scale")) { return ToJson(node["scale"]).get<Math::Vector3>(); }
		}
		catch (const nlohmann::json::exception&) {}
		return Math::Vector3(1, 1, 1);
	}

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

	// AttachToBoneの計算(実行時と同じ。ColliderEditor::TryComputeBoneAttachedWorld参照)。
	// ボーン位置+回転で回したオフセット、回転=attachRot*ボーン回転、スケール=自分*親。ボーンのscaleは使わない
	Math::Matrix ComputeSlotWorld(const Math::Vector3& attachPos, const Math::Quaternion& attachRot,
		const Math::Vector3& selfScale, const Math::Vector3& ownerScale,
		const Math::Matrix& boneModel, const Math::Matrix& modelWorld)
	{
		Math::Vector3 boneScale, bonePos;
		Math::Quaternion boneRot;
		if (!(boneModel * modelWorld).Decompose(boneScale, boneRot, bonePos)) { return modelWorld; }

		const Math::Vector3 rotatedOffset = Math::Vector3::Transform(attachPos * ownerScale, boneRot);

		return Math::Matrix::CreateScale(selfScale * ownerScale)
			* Math::Matrix::CreateFromQuaternion(attachRot * boneRot)
			* Math::Matrix::CreateTranslation(bonePos + rotatedOffset);
	}
}

ActionEditor::ActionEditor()
{
	EditorPreviewViewport::Settings settings;
	settings.UseMaskRT = false;
	settings.InitialDistance = 8.0f;
	settings.MinDistance = 0.5f;
	settings.MaxDistance = 60.0f;
	settings.WheelSensitivity = 0.6f;
	m_preview.Configure(settings);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 毎フレームの更新(ImGuiウィンドウ + 再生の進行)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void ActionEditor::Update()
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
		if (AttackData* ad = CurrentAttackData())
		{
			const float total = PhaseTotalTime(*ad);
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

	ImGui::Begin("Action Editor Window");
	{
		ImGuiID dockId = ImGui::GetID("ActionDockSpace");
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
// 対象一覧ウィンドウ(Prefab読み込み・保存・攻撃一覧)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void ActionEditor::DrawTargets()
{
	ImGui::Begin("Action Targets");
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }

	if (ImGui::CollapsingHeader("Characters", ImGuiTreeNodeFlags_DefaultOpen))
	{
		std::string path;
		if (m_prefabList.Draw(m_prefabPath, path, 160.0f)) { RequestLoad(path); }
	}

	// 整合性エラーのまま保存するとゲーム側のassertで落ちるため、直るまでSaveを止める
	const bool tableValid = !m_loaded || ((m_target == Target::Player) ? m_playerTable.Validate() : m_table.Validate());

	ImGui::BeginDisabled(!m_loaded || !m_dirty || !tableValid);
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
		ImGui::TextDisabled("一覧からキャラクターを選んでください");
		DrawUnsavedConfirm(tableValid);
		ImGui::End();
		return;
	}

	ImGui::TextDisabled("[%s] %s%s", (m_target == Target::Player) ? "Player" : "Enemy", m_tablePath.c_str(), m_dirty ? " *" : "");
	if (!tableValid) { ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "idの重複、またはcomboLinksの参照先なし(Save不可)"); }
	ImGui::Separator();

	if (m_target == Target::Player)
	{
		DrawPlayerList();
	}
	else
	{
		DrawPoolList("Attacks", Pool::Attacks);
		DrawPoolList("Gap Closers", Pool::GapClosers);
	}

	// 読み込みでテーブルが差し替わるため、一覧を描き終えてから処理する
	DrawUnsavedConfirm(tableValid);

	ImGui::End();
}

void ActionEditor::DrawPoolList(const char* title, Pool pool)
{
	std::vector<EnemyAttackDefinition>& vec = PoolVec(pool);

	ImGui::PushID(title);
	ImGui::TextDisabled("%s", title);

	for (int i = 0; i < (int)vec.size(); ++i)
	{
		ImGui::PushID(i);
		const std::string label = vec[i].isEntry ? vec[i].name : vec[i].name + "  [combo]";
		if (ImGui::Selectable(label.c_str(), m_pool == pool && m_index == i)) { SelectAttack(pool, i); }
		ImGui::PopID();
	}

	const bool hasSelection = (m_pool == pool && CurrentAttack() != nullptr);

	// 追加は選択中の技の複製(無ければ既定値)
	if (ImGui::Button("Add"))
	{
		EnemyAttackDefinition def = hasSelection ? *CurrentAttack() : EnemyAttackDefinition();
		def.name = MakeUniqueName(def.name + "_Copy");
		if (!def.id.empty()) { def.id = MakeUniqueId(def.id + "_Copy"); }

		PushUndo();
		vec.push_back(def);
		SelectAttack(pool, (int)vec.size() - 1);
		MarkEdited();
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(!hasSelection);
	if (ImGui::Button("Delete"))
	{
		PushUndo();
		vec.erase(vec.begin() + m_index);
		ClampSelection();
		m_time = 0.0f;
		m_playing = false;
		MarkEdited();
	}
	ImGui::EndDisabled();

	ImGui::PopID();
	ImGui::Spacing();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// プレイヤーの攻撃一覧(コンボ中継専用の技は[combo]付き)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void ActionEditor::DrawPlayerList()
{
	std::vector<PlayerAttackDefinition>& vec = m_playerTable.attacks;

	ImGui::PushID("PlayerAttacks");
	ImGui::TextDisabled("Attacks");

	for (int i = 0; i < (int)vec.size(); ++i)
	{
		ImGui::PushID(i);
		const std::string label = vec[i].entryCommand.has_value() ? vec[i].id : vec[i].id + "  [combo]";
		if (ImGui::Selectable(label.c_str(), m_pool == Pool::PlayerAttacks && m_index == i)) { SelectAttack(Pool::PlayerAttacks, i); }
		ImGui::PopID();
	}

	const bool hasSelection = (CurrentPlayerAttack() != nullptr);

	// 追加は選択中の技の複製(コンボ接続とentryCommandは外す。必要ならInspectorで設定する)
	if (ImGui::Button("Add"))
	{
		PlayerAttackDefinition def = hasSelection ? *CurrentPlayerAttack() : PlayerAttackDefinition();
		def.id = MakeUniqueId((def.id.empty() ? std::string("Attack") : def.id) + "_Copy");
		def.comboLinks.clear();
		def.entryCommand = std::nullopt;

		PushUndo();
		vec.push_back(def);
		SelectAttack(Pool::PlayerAttacks, (int)vec.size() - 1);
		MarkEdited();
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(!hasSelection);
	if (ImGui::Button("Delete"))
	{
		PushUndo();
		vec.erase(vec.begin() + m_index);
		ClampSelection();
		m_time = 0.0f;
		m_playing = false;
		MarkEdited();
	}
	ImGui::EndDisabled();

	ImGui::PopID();
	ImGui::Spacing();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// Inspector(選択中の攻撃の全項目)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void ActionEditor::DrawInspector()
{
	ImGui::Begin("Action Inspector");
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }

	AttackData* dp = CurrentAttackData();
	if (dp == nullptr)
	{
		ImGui::TextDisabled("攻撃を選択してください");
		ImGui::End();
		return;
	}

	AttackData& d = *dp;
	EnemyAttackDefinition* atk = CurrentAttack();			// 敵のときだけ非null
	PlayerAttackDefinition* pl = CurrentPlayerAttack();	// プレイヤーのときだけ非null

	// 変更の開始(IsItemActivated)でUndo用スナップショットを取る
	auto dragFloat = [&](const char* label, float& v, float speed, float mn, float mx)
		{
			if (ImGui::DragFloat(label, &v, speed, mn, mx, "%.3f")) { MarkEdited(); }
			if (ImGui::IsItemActivated()) { PushUndo(); }
		};
	auto dragFloat3 = [&](const char* label, Math::Vector3& v, float speed)
		{
			if (ImGui::DragFloat3(label, &v.x, speed)) { MarkEdited(); }
			if (ImGui::IsItemActivated()) { PushUndo(); }
		};
	auto inputInt = [&](const char* label, int& v)
		{
			if (ImGui::InputInt(label, &v)) { v = std::max(v, 0); MarkEdited(); }
			if (ImGui::IsItemActivated()) { PushUndo(); }
		};
	auto checkbox = [&](const char* label, bool& v)
		{
			bool b = v;
			if (ImGui::Checkbox(label, &b)) { PushUndo(); v = b; MarkEdited(); }
		};
	auto inputText = [&](const char* label, std::string& s)
		{
			char buf[128];
			snprintf(buf, sizeof(buf), "%s", s.c_str());
			if (ImGui::InputText(label, buf, sizeof(buf))) { s = buf; MarkEdited(); }
			if (ImGui::IsItemActivated()) { PushUndo(); }
		};

	if (atk != nullptr)
	{
		inputText("name", atk->name);
		inputText("id (コンボの参照先)", atk->id);
	}

	if (pl != nullptr)
	{
		const ImVec4 warnCol(1.0f, 0.8f, 0.2f, 1.0f);
		static const char* const kEntryNames[5] = { "(なし: コンボ中継専用)", "Attack", "Evade", "Guard", "ChargeAttack" };
		static const char* const kCommandNames[4] = { "Attack", "Evade", "Guard", "ChargeAttack" };

		// idを変えたら、それを繋ぎ先にしているリンクも追従させる
		{
			const std::string oldId = pl->id;
			inputText("id", pl->id);
			if (pl->id != oldId && !oldId.empty())
			{
				for (PlayerAttackDefinition& a : m_playerTable.attacks)
				{
					for (ComboLink& l : a.comboLinks)
					{
						if (l.nextAttackId == oldId) { l.nextAttackId = pl->id; }
					}
				}
			}
		}
		if (CountAttackId(pl->id) > 1) { ImGui::TextColored(warnCol, "id '%s' が重複しています", pl->id.c_str()); }

		int entry = pl->entryCommand.has_value() ? (int)pl->entryCommand.value() + 1 : 0;
		if (ImGui::Combo("entryCommand", &entry, kEntryNames, 5))
		{
			PushUndo();
			if (entry == 0) { pl->entryCommand = std::nullopt; }
			else { pl->entryCommand = (ActionCommand)(entry - 1); }
			MarkEdited();
		}
		if (pl->entryCommand.has_value())
		{
			// 同じentryCommandの技が複数ある場合、登録順で先頭の技だけが使われる
			for (const PlayerAttackDefinition& a : m_playerTable.attacks)
			{
				if (&a != pl && a.entryCommand == pl->entryCommand)
				{
					ImGui::TextColored(warnCol, "'%s' も同じentryCommandです(登録順で先頭だけが使われます)", a.id.c_str());
					break;
				}
			}
		}

		if (ImGui::CollapsingHeader("Combo Links", ImGuiTreeNodeFlags_DefaultOpen))
		{
			// この技へ繋がっている技(参照元)
			std::string referrers;
			for (const PlayerAttackDefinition& a : m_playerTable.attacks)
			{
				for (const ComboLink& l : a.comboLinks)
				{
					if (!pl->id.empty() && l.nextAttackId == pl->id) { referrers += a.id + " "; break; }
				}
			}
			if (!referrers.empty()) { ImGui::TextDisabled("参照元: %s", referrers.c_str()); }
			else if (!pl->entryCommand.has_value()) { ImGui::TextColored(warnCol, "どこからも繋がらず、entryCommandもないため出せません"); }

			const std::vector<std::string> ids = CollectAttackIds();
			int removeIdx = -1;
			for (int i = 0; i < (int)pl->comboLinks.size(); ++i)
			{
				ComboLink& link = pl->comboLinks[i];
				ImGui::PushID(i);
				ImGui::Separator();

				int cmd = (int)link.requiredCommand;
				if (ImGui::Combo("command", &cmd, kCommandNames, 4))
				{
					PushUndo();
					link.requiredCommand = (ActionCommand)cmd;
					MarkEdited();
				}

				if (ImGui::BeginCombo("next", link.nextAttackId.empty() ? "(未選択)" : link.nextAttackId.c_str()))
				{
					for (const std::string& n : ids)
					{
						if (ImGui::Selectable(n.c_str(), n == link.nextAttackId))
						{
							PushUndo();
							link.nextAttackId = n;
							MarkEdited();
						}
					}
					ImGui::EndCombo();
				}
				if (link.nextAttackId.empty()) { ImGui::TextColored(warnCol, "繋ぎ先が未選択です"); }
				else if (std::find(ids.begin(), ids.end(), link.nextAttackId) == ids.end())
				{
					ImGui::TextColored(warnCol, "繋ぎ先 '%s' がありません", link.nextAttackId.c_str());
				}

				inputInt("priority (小さいほど優先)", link.priority);

				if (ImGui::SmallButton("Remove link")) { removeIdx = i; }
				ImGui::PopID();
			}

			if (removeIdx >= 0)
			{
				PushUndo();
				pl->comboLinks.erase(pl->comboLinks.begin() + removeIdx);
				MarkEdited();
			}
			if (ImGui::SmallButton("+ Link"))
			{
				PushUndo();
				pl->comboLinks.push_back(ComboLink());
				MarkEdited();
			}

			// この技から先を、Attack入力で辿った場合の流れ
			{
				std::string chain = pl->id;
				const PlayerAttackDefinition* cur = pl;
				std::vector<const PlayerAttackDefinition*> visited = { cur };
				int steps = 1;
				bool looped = false;

				while (steps <= kMaxComboChainLength + 1)
				{
					const ComboLink* best = nullptr;
					for (const ComboLink& l : cur->comboLinks)
					{
						if (l.requiredCommand == ActionCommand::Attack && (best == nullptr || l.priority < best->priority)) { best = &l; }
					}
					if (best == nullptr) { break; }

					const PlayerAttackDefinition* next = m_playerTable.Find(best->nextAttackId);
					if (next == nullptr) { break; }

					chain += " -> " + next->id;
					++steps;
					if (std::find(visited.begin(), visited.end(), next) != visited.end()) { looped = true; break; }

					visited.push_back(next);
					cur = next;
				}

				ImGui::Spacing();
				ImGui::TextDisabled("Attack入力で辿る流れ(%d段): %s", steps, chain.c_str());
				if (looped) { ImGui::TextColored(warnCol, "ループしています(ゲーム側のassertに掛かります)"); }
				else if (steps > kMaxComboChainLength) { ImGui::TextColored(warnCol, "段数が安全弁(kMaxComboChainLength=%d)を超えています", kMaxComboChainLength); }
			}

			// 直線チェーンの延長: 選択中の技を複製し、Attack入力で繋ぐ
			if (ImGui::Button("+ Append next attack (clone and link)"))
			{
				PushUndo();

				PlayerAttackDefinition next = *pl;
				next.id = MakeUniqueId(pl->id + "_Next");
				next.comboLinks.clear();
				next.entryCommand = std::nullopt;

				ComboLink link;
				link.requiredCommand = ActionCommand::Attack;
				link.nextAttackId = next.id;
				pl->comboLinks.push_back(link);

				m_playerTable.attacks.push_back(std::move(next));
				SelectAttack(Pool::PlayerAttacks, (int)m_playerTable.attacks.size() - 1);
				MarkEdited();

				// attacksの再確保でpl/dが無効になるため、このフレームはここで止める
				ImGui::End();
				return;
			}
		}

		if (ImGui::CollapsingHeader("Cancel (Recovery内の秒)", ImGuiTreeNodeFlags_DefaultOpen))
		{
			AttackCancelData& cd = d.cancelData;
			dragFloat("recoveryMoveCancelStart", cd.recoveryMoveCancelStart, 0.01f, 0.0f, 5.0f);
			dragFloat("recoveryEvadeCancelStart", cd.recoveryEvadeCancelStart, 0.01f, 0.0f, 5.0f);
			dragFloat("recoveryAttackCancelStart", cd.recoveryAttackCancelStart, 0.01f, 0.0f, 5.0f);
			dragFloat("comboWindowAfterRecovery", cd.comboWindowAfterRecovery, 0.01f, 0.0f, 5.0f);

			const float recDur = d.phaseData.recovery.duration;
			if (cd.recoveryMoveCancelStart >= recDur || cd.recoveryEvadeCancelStart >= recDur || cd.recoveryAttackCancelStart >= recDur)
			{
				ImGui::TextColored(warnCol, "recovery.duration(%.2fs)以上の項目は、Recovery中には受け付けません", recDur);
			}
			ImGui::TextDisabled("タイムラインのM/E/Aマーカーをドラッグしても調整できます");
		}
	}

	if (atk != nullptr && ImGui::CollapsingHeader("Selection", ImGuiTreeNodeFlags_DefaultOpen))
	{
		dragFloat("minRange", atk->minRange, 0.05f, 0.0f, 100.0f);
		dragFloat("maxRange", atk->maxRange, 0.05f, 0.0f, 100.0f);
		dragFloat("weight", atk->weight, 0.05f, 0.0f, 100.0f);
		dragFloat("windupTurnSpeed", atk->facing.windupTurnSpeed, 0.1f, 0.0f, 50.0f);
		dragFloat("activeTurnSpeed", atk->facing.activeTurnSpeed, 0.1f, 0.0f, 50.0f);
	}

	if (atk != nullptr && ImGui::CollapsingHeader("Combo / Interval", ImGuiTreeNodeFlags_DefaultOpen))
	{
		const ImVec4 warnCol(1.0f, 0.8f, 0.2f, 1.0f);

		checkbox("isEntry (単発の抽選候補)", atk->isEntry);
		dragFloat("intervalAfter (-1=既定値)", atk->intervalAfter, 0.05f, -1.0f, 20.0f);
		dragFloat("linkStart (Recovery内の秒)", d.cancelData.recoveryAttackCancelStart, 0.01f, 0.0f, 5.0f);

		if (!atk->id.empty() && CountAttackId(atk->id) > 1)
		{
			ImGui::TextColored(warnCol, "id '%s' が重複しています", atk->id.c_str());
		}

		// この技へ繋がっている技(参照元)
		std::string referrers;
		for (const Pool p : { Pool::Attacks, Pool::GapClosers })
		{
			for (const EnemyAttackDefinition& a : PoolVec(p))
			{
				for (const EnemyComboLink& l : a.comboLinks)
				{
					if (!atk->id.empty() && l.nextAttackId == atk->id) { referrers += a.name + " "; break; }
				}
			}
		}
		if (!referrers.empty()) { ImGui::TextDisabled("参照元: %s", referrers.c_str()); }
		else if (!atk->isEntry) { ImGui::TextColored(warnCol, "どこからも繋がらず、単発でも選ばれません"); }

		const std::vector<std::string> ids = CollectAttackIds();
		int removeIdx = -1;
		for (int i = 0; i < (int)atk->comboLinks.size(); ++i)
		{
			EnemyComboLink& link = atk->comboLinks[i];
			ImGui::PushID(i);
			ImGui::Separator();

			if (ImGui::BeginCombo("next", link.nextAttackId.empty() ? "(未選択)" : link.nextAttackId.c_str()))
			{
				for (const std::string& n : ids)
				{
					if (ImGui::Selectable(n.c_str(), n == link.nextAttackId))
					{
						PushUndo();
						link.nextAttackId = n;
						MarkEdited();
					}
				}
				ImGui::EndCombo();
			}
			if (link.nextAttackId.empty()) { ImGui::TextColored(warnCol, "繋ぎ先が未選択です"); }
			else if (std::find(ids.begin(), ids.end(), link.nextAttackId) == ids.end())
			{
				ImGui::TextColored(warnCol, "繋ぎ先 '%s' がありません", link.nextAttackId.c_str());
			}

			dragFloat("chance", link.chance, 0.01f, 0.0f, 1.0f);
			dragFloat("minRange", link.minRange, 0.05f, 0.0f, 1000.0f);
			// 既定のFLT_MAXは「無制限」と表示する
			if (ImGui::DragFloat("maxRange", &link.maxRange, 0.05f, 0.0f, 1000.0f, link.maxRange >= 1000.0f ? "無制限" : "%.3f")) { MarkEdited(); }
			if (ImGui::IsItemActivated()) { PushUndo(); }
			inputInt("priority (小さいほど優先)", link.priority);

			if (ImGui::SmallButton("Remove link")) { removeIdx = i; }
			ImGui::PopID();
		}

		if (removeIdx >= 0)
		{
			PushUndo();
			atk->comboLinks.erase(atk->comboLinks.begin() + removeIdx);
			MarkEdited();
		}
		if (ImGui::SmallButton("+ Link"))
		{
			PushUndo();
			atk->comboLinks.push_back(EnemyComboLink());
			MarkEdited();
		}
	}

	if (ImGui::CollapsingHeader("Phases", ImGuiTreeNodeFlags_DefaultOpen))
	{
		for (int i = 0; i < kPhaseCount; ++i)
		{
			MotionClipData& clip = PhaseClip(d, i);
			float curLocal = 0.0f;
			const int curIdx = PhaseIndexAt(d, m_time, curLocal);

			ImGui::PushID(i);
			const bool open = ImGui::CollapsingHeader(kPhaseNames[i], ImGuiTreeNodeFlags_DefaultOpen);
			if (ImGui::IsItemClicked()) { m_selectedPhase = i; }

			if (open && i == kPhaseCharge)
			{
				const ImVec4 warnCol(1.0f, 0.8f, 0.2f, 1.0f);
				AttackChargeData& ch = d.chargeData;

				checkbox("isEnabled", ch.isEnabled);
				if (ch.isEnabled)
				{
					dragFloat("chargeTime (溜め完了までの秒)", ch.chargeTime, 0.01f, 0.0f, 20.0f);

					if (pl != nullptr)
					{
						// 溜め完了前に離したときに出す技(プレイヤーのみ)
						const std::vector<std::string> ids = CollectAttackIds();
						if (ImGui::BeginCombo("failedAttackId", ch.failedAttackId.empty() ? "(未選択)" : ch.failedAttackId.c_str()))
						{
							for (const std::string& n : ids)
							{
								if (ImGui::Selectable(n.c_str(), n == ch.failedAttackId))
								{
									PushUndo();
									ch.failedAttackId = n;
									MarkEdited();
								}
							}
							ImGui::EndCombo();
						}
						if (ch.failedAttackId.empty()) { ImGui::TextColored(warnCol, "failedAttackIdが未選択です(早離しで何も出ません)"); }
						else if (std::find(ids.begin(), ids.end(), ch.failedAttackId) == ids.end())
						{
							ImGui::TextColored(warnCol, "failedAttackId '%s' がありません(Saveできません)", ch.failedAttackId.c_str());
						}
					}
					else
					{
						ImGui::TextColored(warnCol, "敵のChargeは実行側(BTWeightedAttackAction)が未対応です。ゲーム内では再生されません");
					}
				}
			}

			// 無効なChargeはクリップを編集しない
			if (open && !(i == kPhaseCharge && !d.chargeData.isEnabled))
			{
				inputText("animation", clip.animationName);

				if (ImGui::BeginCombo("candidates", "選択..."))
				{
					for (const std::string& n : m_animNames)
					{
						if (ImGui::Selectable(n.c_str(), n == clip.animationName))
						{
							PushUndo();
							clip.animationName = n;
							MarkEdited();
						}
					}
					ImGui::EndCombo();
				}

				inputInt("startFrame", clip.startFrame);
				inputInt("endFrame (0=末尾)", clip.endFrame);
				dragFloat("duration (秒)", clip.duration, 0.01f, 0.0f, 20.0f);
				checkbox("useRootMotion", clip.useRootMotion);
				dragFloat("blendDuration", clip.blendDuration, 0.01f, 0.0f, 2.0f);

				// 実効再生速度(クリップの尺 ÷ duration)。極端な値はここで気付ける
				const auto anim = m_model.IsEnable() ? m_model.GetAnimation(clip.animationName) : nullptr;
				if (anim)
				{
					const int total = ClipTotalFrames(*anim);
					const int endF = ClipEndFrame(clip, total);
					const float clipSec = (float)(endF - clip.startFrame) / (float)std::max(anim->m_fps, 1);
					const float speed = (clip.duration > 0.0f) ? clipSec / clip.duration : 0.0f;
					const bool warn = clip.duration <= 0.0f || speed < 0.5f || speed > 2.0f;

					ImGui::TextColored(warn ? ImVec4(1.0f, 0.8f, 0.2f, 1.0f) : ImVec4(0.7f, 0.7f, 0.7f, 1.0f),
						"%d / %d frames  %.3fs -> x%.2f", endF - clip.startFrame, total, clipSec, speed);
				}
				else
				{
					ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "アニメーションが見つかりません");
				}
				DrawSegments(clip, (curIdx == i) ? curLocal : -1.0f);
			}
			ImGui::PopID();
		}
	}

	if (atk != nullptr && ImGui::CollapsingHeader("Telegraph"))
	{
		int type = (int)atk->telegraph.type;
		if (ImGui::Combo("type", &type, kTelegraphNames, 3))
		{
			PushUndo();
			atk->telegraph.type = (TelegraphType)type;
			MarkEdited();
		}
		inputText("effectName", atk->telegraph.effectName);

		if (ImGui::BeginCombo("anchorSlot", atk->telegraph.anchorSlot.empty() ? "(root)" : atk->telegraph.anchorSlot.c_str()))
		{
			if (ImGui::Selectable("(root)", atk->telegraph.anchorSlot.empty()))
			{
				PushUndo();
				atk->telegraph.anchorSlot.clear();
				MarkEdited();
			}
			for (const SlotInfo& s : m_slots)
			{
				if (ImGui::Selectable(s.slot.c_str(), s.slot == atk->telegraph.anchorSlot))
				{
					PushUndo();
					atk->telegraph.anchorSlot = s.slot;
					MarkEdited();
				}
			}
			ImGui::EndCombo();
		}
		dragFloat3("offset", atk->telegraph.offset, 0.05f);
		dragFloat("leadTime", atk->telegraph.leadTime, 0.01f, 0.0f, 5.0f);
	}

	if (ImGui::CollapsingHeader("Move"))
	{
		dragFloat("stepDistance", d.moveData.stepDistance, 0.05f, 0.0f, 50.0f);
		dragFloat("stepDuration", d.moveData.stepDuration, 0.01f, 0.0f, 5.0f);
		dragFloat("engageDistance", d.moveData.engageDistance, 0.05f, 0.0f, 50.0f);
		dragFloat3("stepDirection", d.moveData.stepDirection, 0.05f);
	}

	if (ImGui::CollapsingHeader("Weapon Slots", ImGuiTreeNodeFlags_DefaultOpen))
	{
		for (const SlotInfo& s : m_slots)
		{
			auto it = std::find(d.weaponSlots.begin(), d.weaponSlots.end(), s.slot);
			bool on = (it != d.weaponSlots.end());

			if (ImGui::Checkbox(s.slot.c_str(), &on))
			{
				PushUndo();
				if (on) { d.weaponSlots.push_back(s.slot); }
				else { d.weaponSlots.erase(it); }
				MarkEdited();
			}
		}
	}

	if (ImGui::CollapsingHeader("Damage"))
	{
		AttackDamageData& dd = d.damageData;
		dragFloat("damage", dd.damage, 0.1f, 0.0f, 1000.0f);
		dragFloat("postureDamage", dd.postureDamage, 0.1f, 0.0f, 1000.0f);
		dragFloat("guardDamageRatio", dd.guardDamageRatio, 0.01f, 0.0f, 1.0f);
		dragFloat("guardPostureDamageRatio", dd.guardPostureDamageRatio, 0.01f, 0.0f, 1.0f);
		dragFloat("parryPostureDamage", dd.parryPostureDamage, 0.1f, 0.0f, 1000.0f);
		checkbox("isParryable", dd.isParryable);
		checkbox("isReboundable", dd.isReboundable);
	}

	if (ImGui::CollapsingHeader("Hit Feedback"))
	{
		// 当たった時の演出(SE/エフェクト/ヒットストップ等)。ブロック/パリィの演出は被弾側のFeedbackコンポーネントで設定する
		if (ComponentInspector::DrawFeedbackActions(d.visualData.hitFeedback, false, [this]() { PushUndo(); }))
		{
			MarkEdited();
		}
	}

	if (ImGui::CollapsingHeader("On Deflected"))
	{
		DeflectReaction& pr = d.visualData.deflected;

		// 空なら跳ね返さない。候補はPrefabのBoneOffsetに定義された鎖
		if (ImGui::BeginCombo("recoilChain", pr.recoilChain.empty() ? "(none)" : pr.recoilChain.c_str()))
		{
			if (ImGui::Selectable("(none)", pr.recoilChain.empty()))
			{
				PushUndo();
				pr.recoilChain.clear();
				MarkEdited();
			}
			for (const std::string& n : m_recoilChains)
			{
				if (ImGui::Selectable(n.c_str(), n == pr.recoilChain))
				{
					PushUndo();
					pr.recoilChain = n;
					MarkEdited();
				}
			}
			ImGui::EndCombo();
		}

		const bool known = std::find(m_recoilChains.begin(), m_recoilChains.end(), pr.recoilChain) != m_recoilChains.end();
		if (m_recoilChains.empty())
		{
			ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "PrefabにBoneOffsetの鎖が定義されていません");
		}
		else if (!pr.recoilChain.empty() && !known)
		{
			ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "Prefabに鎖 '%s' がありません", pr.recoilChain.c_str());
		}

		ImGui::BeginDisabled(pr.recoilChain.empty());
		dragFloat("recoilStrength", pr.recoilStrength, 0.01f, 0.0f, 10.0f);
		ImGui::EndDisabled();

		if (!d.damageData.isParryable) { ImGui::TextDisabled("isParryableがfalseのため、パリィされず発動しません"); }
	}

	ImGui::End();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// Timeline(ゲーム時間の帯 + クリップのフレーム帯)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void ActionEditor::DrawTimeline()
{
	ImGui::Begin("Action Timeline");
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }

	AttackData* ad = CurrentAttackData();
	if (ad == nullptr)
	{
		ImGui::TextDisabled("攻撃を選択してください");
		ImGui::End();
		return;
	}

	const float total = PhaseTotalTime(*ad);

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
	ImGui::Checkbox("Loop", &m_loop);
	ImGui::SameLine();
	if (ImGui::Checkbox("Show inactive hitbox", &m_showInactiveHitbox)) {}
	ImGui::SameLine();
	ImGui::Text("%.3f / %.3f s  (%d / %d f @60)", m_time, total, (int)std::round(m_time * 60.0f), (int)std::round(total * 60.0f));

	DrawGameTimeStrip(*ad, CurrentAttack());
	ImGui::Spacing();
	DrawClipStrip(*ad);

	ImGui::End();
}

// 1フェーズ分のsegments編集(区間の追加・削除・並べ替えと、再生位置のグラフ)。
// markerSecが0以上なら、フェーズ内の現在時刻をグラフに表示する。
void ActionEditor::DrawSegments(MotionClipData& clip, float markerSec)
{
	if (!ImGui::TreeNodeEx("segments", ImGuiTreeNodeFlags_DefaultOpen, "segments (%d)", (int)clip.segments.size())) { return; }

	auto drag = [&](const char* id, float& v, float speed, float mn, float mx)
		{
			ImGui::SetNextItemWidth(64.0f);
			if (ImGui::DragFloat(id, &v, speed, mn, mx, "%.3f")) { MarkEdited(); }
			if (ImGui::IsItemActivated()) { PushUndo(); }
		};

	float totalWeight = 0.0f;
	for (const MotionSegment& s : clip.segments) { totalWeight += std::max(s.weight, 0.0f); }

	if (clip.segments.empty()) { ImGui::TextDisabled("空なら等速再生"); }
	else { ImGui::TextDisabled("   from      to     weight    ease"); }

	int removeIdx = -1;
	int swapIdx = -1;	// swapIdxとswapIdx+1を入れ替える
	for (int i = 0; i < (int)clip.segments.size(); ++i)
	{
		MotionSegment& s = clip.segments[i];
		const float sec = (totalWeight > 0.0f) ? clip.duration * std::max(s.weight, 0.0f) / totalWeight : 0.0f;
		const char* kind = (s.from == s.to) ? "hold" : (s.to < s.from) ? "reverse" : "forward";

		ImGui::PushID(i);
		ImGui::AlignTextToFramePadding();
		ImGui::Text("%d", i);

		ImGui::SameLine();
		drag("##from", s.from, 0.005f, 0.0f, 1.0f);
		ImGui::SameLine();
		drag("##to", s.to, 0.005f, 0.0f, 1.0f);
		ImGui::SameLine();
		drag("##weight", s.weight, 0.05f, 0.0f, 100.0f);

		ImGui::SameLine();
		ImGui::SetNextItemWidth(90.0f);
		int ease = (int)s.ease;
		if (ImGui::Combo("##ease", &ease, kEaseNames, 4))
		{
			PushUndo();
			s.ease = (SegmentEase)ease;
			MarkEdited();
		}

		ImGui::SameLine();
		if (ImGui::SmallButton("^") && i > 0) { swapIdx = i - 1; }
		ImGui::SameLine();
		if (ImGui::SmallButton("v") && i + 1 < (int)clip.segments.size()) { swapIdx = i; }
		ImGui::SameLine();
		if (ImGui::SmallButton("x")) { removeIdx = i; }

		ImGui::SameLine();
		ImGui::TextDisabled("%s %.2fs", kind, sec);
		ImGui::PopID();
	}

	if (removeIdx >= 0)
	{
		PushUndo();
		clip.segments.erase(clip.segments.begin() + removeIdx);
		MarkEdited();
	}
	else if (swapIdx >= 0)
	{
		PushUndo();
		std::swap(clip.segments[swapIdx], clip.segments[swapIdx + 1]);
		MarkEdited();
	}

	// 追加は末尾の区間のtoから続ける(空なら0から)
	const float last = clip.segments.empty() ? 0.0f : clip.segments.back().to;
	auto add = [&](float from, float to)
		{
			PushUndo();
			MotionSegment s;
			s.from = from;
			s.to = to;
			clip.segments.push_back(s);
			MarkEdited();
		};
	if (ImGui::SmallButton("+ Forward")) { add(last, 1.0f); }
	ImGui::SameLine();
	if (ImGui::SmallButton("+ Hold")) { add(last, last); }
	ImGui::SameLine();
	if (ImGui::SmallButton("+ Reverse")) { add(last, std::max(last - 0.2f, 0.0f)); }
	ImGui::SameLine();
	ImGui::BeginDisabled(clip.segments.empty());
	if (ImGui::SmallButton("Clear"))
	{
		PushUndo();
		clip.segments.clear();
		MarkEdited();
	}
	ImGui::EndDisabled();

	if (!clip.segments.empty())
	{
		const ImVec4 warnCol(1.0f, 0.8f, 0.2f, 1.0f);
		if (totalWeight <= 0.0f) { ImGui::TextColored(warnCol, "weightの合計が0です"); }
		else if (clip.segments.back().to != 1.0f) { ImGui::TextColored(warnCol, "最後のtoが1.0でないため、フェーズ末尾は途中のポーズになります"); }
	}

	// 再生位置のグラフ(縦:クリップ範囲内の位置 0〜1、横:フェーズ内の時間)
	if (clip.duration > 0.0f)
	{
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float w = std::max(ImGui::GetContentRegionAvail().x - 8.0f, 100.0f);
		constexpr float h = 56.0f;
		const ImVec2 o = ImGui::GetCursorScreenPos();
		dl->AddRectFilled(o, ImVec2(o.x + w, o.y + h), IM_COL32(30, 30, 30, 255));

		if (totalWeight > 0.0f)
		{
			float acc = 0.0f;
			for (const MotionSegment& s : clip.segments)
			{
				acc += std::max(s.weight, 0.0f);
				if (acc >= totalWeight) { break; }

				const float x = o.x + w * (acc / totalWeight);
				dl->AddLine(ImVec2(x, o.y), ImVec2(x, o.y + h), IM_COL32(255, 255, 255, 50));
			}
		}

		constexpr int kN = 96;
		ImVec2 pts[kN + 1];
		for (int k = 0; k <= kN; ++k)
		{
			const float u = (float)k / (float)kN;
			pts[k] = ImVec2(o.x + w * u, o.y + h - 4.0f - (h - 8.0f) * clip.EvaluatePosition(clip.duration * u));
		}
		dl->AddPolyline(pts, kN + 1, IM_COL32(255, 220, 60, 255), 0, 2.0f);

		if (markerSec >= 0.0f)
		{
			const float x = o.x + w * std::clamp(markerSec / clip.duration, 0.0f, 1.0f);
			dl->AddLine(ImVec2(x, o.y), ImVec2(x, o.y + h), IM_COL32(255, 255, 255, 255), 2.0f);
		}

		ImGui::Dummy(ImVec2(w, h));
	}

	ImGui::TreePop();
}
void ActionEditor::DrawGameTimeStrip(AttackData& ad, const EnemyAttackDefinition* enemy)
{
	AttackPhaseData& ph = ad.phaseData;
	const float chargeLen = PhaseDuration(ad, kPhaseCharge);	// Windup開始までのオフセット

	// プレイヤー用: Recovery内のキャンセル受付開始(M=移動 / E=回避 / A=攻撃)
	struct CancelMarker { const char* initial; const char* name; float* value; ImU32 color; };
	CancelMarker markers[3] = {
		{ "M", "Move cancel", &ad.cancelData.recoveryMoveCancelStart, IM_COL32(255, 200, 80, 255) },
		{ "E", "Evade cancel", &ad.cancelData.recoveryEvadeCancelStart, IM_COL32(120, 255, 160, 255) },
		{ "A", "Attack cancel", &ad.cancelData.recoveryAttackCancelStart, IM_COL32(120, 200, 255, 255) },
	};
	ImDrawList* dl = ImGui::GetWindowDrawList();
	ImGuiIO& io = ImGui::GetIO();

	const float total = PhaseTotalTime(ad);
	const float width = std::max(ImGui::GetContentRegionAvail().x - 8.0f, 100.0f);
	constexpr float kHeight = 44.0f;
	const ImVec2 origin = ImGui::GetCursorScreenPos();

	// ドラッグ中に全体の長さが変わっても境界がマウスからずれないよう、表示スケールを固定する
	// プレイヤーは、Recovery後のコンボ受付窓も表示範囲に含める
	const float tail = (enemy == nullptr) ? std::max(ad.cancelData.comboWindowAfterRecovery, 0.0f) : 0.0f;
	if (!m_draggingTimeline) { m_viewSec = std::max((total + tail) * 1.1f, 1.0f); }
	const float pxPerSec = width / m_viewSec;

	// 背景クリックでシーク、フェーズ選択
	ImGui::InvisibleButton("##scrub", ImVec2(width, kHeight));
	const float mouseSec = (io.MousePos.x - origin.x) / pxPerSec;
	if (ImGui::IsItemClicked())
	{
		float local = 0.0f;
		m_selectedPhase = PhaseIndexAt(ad, std::max(mouseSec, 0.0f), local);
	}
	if (ImGui::IsItemActive())
	{
		m_time = std::clamp(mouseSec, 0.0f, total);
		m_playing = false;
		m_poseDirty = true;
	}

	// 目盛り
	for (float s = 0.0f; s <= m_viewSec; s += 0.5f)
	{
		const float x = origin.x + s * pxPerSec;
		const bool whole = (std::fmod(s, 1.0f) < 0.01f);
		dl->AddLine(ImVec2(x, origin.y + kHeight), ImVec2(x, origin.y + kHeight + (whole ? 6.0f : 3.0f)), IM_COL32(150, 150, 150, 255));
	}

	// フェーズ帯
	float acc = 0.0f;
	for (int i = 0; i < kPhaseCount; ++i)
	{
		if (i == kPhaseCharge && !ad.chargeData.isEnabled) { continue; }

		const MotionClipData& clip = PhaseClip(ad, i);
		const float dur = std::max(clip.duration, 0.0f);
		const ImVec2 p0(origin.x + acc * pxPerSec, origin.y);
		const ImVec2 p1(origin.x + (acc + dur) * pxPerSec, origin.y + kHeight);

		dl->AddRectFilled(p0, p1, kPhaseColors[i]);
		// 区間の境界と、停止(暗)・逆再生(橙)の区間を重ねて描く
		if (!clip.segments.empty() && dur > 0.0f)
		{
			float totalW = 0.0f;
			for (const MotionSegment& s : clip.segments) { totalW += std::max(s.weight, 0.0f); }

			float accW = 0.0f;
			for (size_t k = 0; k < clip.segments.size() && totalW > 0.0f; ++k)
			{
				const MotionSegment& s = clip.segments[k];
				const float sx0 = p0.x + (p1.x - p0.x) * (accW / totalW);
				accW += std::max(s.weight, 0.0f);
				const float sx1 = p0.x + (p1.x - p0.x) * (accW / totalW);

				const bool hold = (s.from == s.to);
				const bool rev = (s.to < s.from);
				if (hold) { dl->AddRectFilled(ImVec2(sx0, p0.y), ImVec2(sx1, p1.y), IM_COL32(0, 0, 0, 110)); }
				if (rev) { dl->AddRectFilled(ImVec2(sx0, p0.y), ImVec2(sx1, p1.y), IM_COL32(255, 170, 0, 130)); }
				if (k > 0) { dl->AddLine(ImVec2(sx0, p0.y), ImVec2(sx0, p1.y), IM_COL32(255, 255, 255, 140)); }

				if (hold || rev)
				{
					dl->PushClipRect(ImVec2(sx0, p0.y), ImVec2(sx1, p1.y), true);
					dl->AddText(ImVec2(sx0 + 2.0f, p1.y - 15.0f), IM_COL32(255, 255, 255, 220), hold ? "HOLD" : "REV");
					dl->PopClipRect();
				}
			}
		}
		dl->AddRect(p0, p1, (i == m_selectedPhase) ? IM_COL32(255, 255, 255, 255) : IM_COL32(20, 20, 20, 255), 0.0f, 0, (i == m_selectedPhase) ? 2.0f : 1.0f);

		char text[96];
		snprintf(text, sizeof(text), "%s  %.2fs\n[%d-%d]f", kPhaseNames[i], dur, clip.startFrame, clip.endFrame);
		dl->PushClipRect(p0, p1, true);
		dl->AddText(ImVec2(p0.x + 4.0f, p0.y + 3.0f), IM_COL32(255, 255, 255, 255), text);
		dl->PopClipRect();

		//// Charge帯: 溜め完了(maxChargeTime)の位置
		//if (i == kPhaseCharge && ad.chargeData.maxChargeTime < dur)
		//{
		//	const float fx = p0.x + ad.chargeData.maxChargeTime * pxPerSec;
		//	dl->AddLine(ImVec2(fx, p0.y), ImVec2(fx, p1.y), IM_COL32(255, 255, 255, 200), 2.0f);
		//	dl->AddText(ImVec2(fx + 2.0f, p0.y + kHeight - 15.0f), IM_COL32(255, 255, 255, 220), "full");
		//}

		acc += dur;
	}

	// 予備動作エフェクトの発生位置(Windup終了のleadTime前)
	if (enemy != nullptr && enemy->telegraph.type != TelegraphType::None)
	{
		const float tt = chargeLen + std::max(ph.windup.duration - enemy->telegraph.leadTime, 0.0f);
		const float x = origin.x + tt * pxPerSec;
		dl->AddLine(ImVec2(x, origin.y - 6.0f), ImVec2(x, origin.y + kHeight), IM_COL32(255, 220, 60, 255), 2.0f);
		dl->AddText(ImVec2(x + 3.0f, origin.y - 18.0f), IM_COL32(255, 220, 60, 255), "Telegraph");
	}

	// コンボ判定のタイミング(Recovery内のlinkStart)
	if (enemy != nullptr && !enemy->comboLinks.empty())
	{
		const float ct = chargeLen + std::max(ph.windup.duration, 0.0f) + std::max(ph.active.duration, 0.0f)
			+ std::min(ad.cancelData.recoveryAttackCancelStart, std::max(ph.recovery.duration, 0.0f));
		const float x = origin.x + ct * pxPerSec;
		dl->AddLine(ImVec2(x, origin.y - 6.0f), ImVec2(x, origin.y + kHeight), IM_COL32(120, 200, 255, 255), 2.0f);
		dl->AddText(ImVec2(x + 3.0f, origin.y - 18.0f), IM_COL32(120, 200, 255, 255), "Combo");
	}

	// プレイヤー: コンボ受付窓(Recovery終了後)とキャンセルマーカー
	if (enemy == nullptr)
	{
		const float recStart = chargeLen + std::max(ph.windup.duration, 0.0f) + std::max(ph.active.duration, 0.0f);
		const float recDur = std::max(ph.recovery.duration, 0.0f);

		if (tail > 0.0f)
		{
			const float wx0 = origin.x + total * pxPerSec;
			dl->AddRectFilled(ImVec2(wx0, origin.y), ImVec2(wx0 + tail * pxPerSec, origin.y + kHeight), IM_COL32(120, 200, 255, 60));
			dl->AddText(ImVec2(wx0 + 3.0f, origin.y + 3.0f), IM_COL32(120, 200, 255, 255), "combo window");
		}

		for (const CancelMarker& m : markers)
		{
			const float x = origin.x + (recStart + std::min(*m.value, recDur)) * pxPerSec;
			dl->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + kHeight), m.color, 2.0f);
			dl->AddText(ImVec2(x + 3.0f, origin.y + kHeight - 15.0f), m.color, m.initial);
		}
	}

	// 再生位置
	const float px = origin.x + m_time * pxPerSec;
	dl->AddLine(ImVec2(px, origin.y - 4.0f), ImVec2(px, origin.y + kHeight + 4.0f), IM_COL32(255, 255, 255, 255), 2.0f);

	// 各フェーズ終端のドラッグでdurationを変える(秒は1/60刻み)
	acc = 0.0f;
	for (int i = 0; i < kPhaseCount; ++i)
	{
		if (i == kPhaseCharge && !ad.chargeData.isEnabled) { continue; }

		MotionClipData& clip = PhaseClip(ad, i);
		const float start = acc;
		acc += std::max(clip.duration, 0.0f);

		ImGui::SetCursorScreenPos(ImVec2(origin.x + acc * pxPerSec - 4.0f, origin.y));
		ImGui::PushID(i);
		ImGui::InvisibleButton("##edge", ImVec2(8.0f, kHeight));

		if (ImGui::IsItemActivated()) { PushUndo(); m_draggingTimeline = true; }
		if (ImGui::IsItemActive())
		{
			clip.duration = std::max(SnapSec(mouseSec - start), kSimStep);
			MarkEdited();
		}
		if (ImGui::IsItemDeactivated()) { m_draggingTimeline = false; }
		if (ImGui::IsItemHovered() || ImGui::IsItemActive()) { ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW); }
		ImGui::PopID();
	}

	// プレイヤー: キャンセルマーカーのドラッグ(Recovery開始からの秒。1/60刻み)
	if (enemy == nullptr)
	{
		const float recStart = chargeLen + std::max(ph.windup.duration, 0.0f) + std::max(ph.active.duration, 0.0f);
		const float recDur = std::max(ph.recovery.duration, 0.0f);

		for (int i = 0; i < 3; ++i)
		{
			float& v = *markers[i].value;
			const float x = origin.x + (recStart + std::min(v, recDur)) * pxPerSec;

			ImGui::SetCursorScreenPos(ImVec2(x - 4.0f, origin.y + kHeight * 0.5f));
			ImGui::PushID(100 + i);
			ImGui::InvisibleButton("##cancel", ImVec2(8.0f, kHeight * 0.5f));

			if (ImGui::IsItemActivated()) { PushUndo(); m_draggingTimeline = true; }
			if (ImGui::IsItemActive())
			{
				v = std::max(SnapSec(mouseSec - recStart), 0.0f);
				MarkEdited();
			}
			if (ImGui::IsItemDeactivated()) { m_draggingTimeline = false; }
			if (ImGui::IsItemHovered() || ImGui::IsItemActive())
			{
				ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
				ImGui::SetTooltip("%s  %.3fs", markers[i].name, v);
			}
			ImGui::PopID();
		}
	}

	ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + kHeight + 10.0f));
	ImGui::Dummy(ImVec2(width, 0.0f));
}

void ActionEditor::DrawClipStrip(AttackData& ad)
{
	// 無効なChargeを選択中のままなら、Windupを表示する
	if (m_selectedPhase == kPhaseCharge && !ad.chargeData.isEnabled) { m_selectedPhase = 1; }
	MotionClipData& target = PhaseClip(ad, m_selectedPhase);

	const auto anim = m_model.IsEnable() ? m_model.GetAnimation(target.animationName) : nullptr;
	if (!anim)
	{
		ImGui::TextDisabled("クリップ表示: アニメーション '%s' が見つかりません", target.animationName.c_str());
		return;
	}

	ImDrawList* dl = ImGui::GetWindowDrawList();
	ImGuiIO& io = ImGui::GetIO();

	const int totalFrames = std::max(ClipTotalFrames(*anim), 1);
	const float width = std::max(ImGui::GetContentRegionAvail().x - 8.0f, 100.0f);
	constexpr float kHeight = 28.0f;
	const float pxPerFrame = width / (float)totalFrames;

	ImGui::Text("Clip: %s  (%d frames @%dfps)", target.animationName.c_str(), totalFrames, anim->m_fps);

	const ImVec2 origin = ImGui::GetCursorScreenPos();
	dl->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + kHeight), IM_COL32(40, 40, 40, 255));

	// 同じクリップを使うフェーズの範囲を塗る
	for (int i = 0; i < kPhaseCount; ++i)
	{
		if (i == kPhaseCharge && !ad.chargeData.isEnabled) { continue; }
		const MotionClipData& c = PhaseClip(ad, i);
		if (c.animationName != target.animationName) { continue; }

		const float x0 = origin.x + c.startFrame * pxPerFrame;
		const float x1 = origin.x + ClipEndFrame(c, totalFrames) * pxPerFrame;
		dl->AddRectFilled(ImVec2(x0, origin.y), ImVec2(x1, origin.y + kHeight), (kPhaseColors[i] & 0x00FFFFFF) | 0x90000000);
	}

	// ハンドル: 同じフレームの境界(Windup終端とActive始端など)は1つにまとめて連動して動かす
	struct Handle { std::vector<int*> ptrs; int frame; };
	std::vector<Handle> handles;
	auto addHandle = [&](int* p, int frame)
		{
			for (Handle& h : handles)
			{
				if (h.frame == frame) { h.ptrs.push_back(p); return; }
			}
			handles.push_back({ { p }, frame });
		};
	for (int i = 0; i < kPhaseCount; ++i)
	{
		if (i == kPhaseCharge && !ad.chargeData.isEnabled) { continue; }
		MotionClipData& c = PhaseClip(ad, i);
		if (c.animationName != target.animationName) { continue; }

		addHandle(&c.startFrame, c.startFrame);
		addHandle(&c.endFrame, ClipEndFrame(c, totalFrames));
	}

	for (Handle& h : handles)
	{
		const float x = origin.x + h.frame * pxPerFrame;

		ImGui::SetCursorScreenPos(ImVec2(x - 5.0f, origin.y));
		ImGui::PushID((void*)h.ptrs[0]);
		ImGui::InvisibleButton("##handle", ImVec2(10.0f, kHeight));

		if (ImGui::IsItemActivated()) { PushUndo(); }
		if (ImGui::IsItemActive())
		{
			const int f = std::clamp((int)std::round((io.MousePos.x - origin.x) / pxPerFrame), 0, totalFrames);
			for (int* p : h.ptrs) { *p = f; }
			h.frame = f;
			MarkEdited();
		}
		if (ImGui::IsItemHovered() || ImGui::IsItemActive()) { ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW); }
		ImGui::PopID();

		const float hx = origin.x + h.frame * pxPerFrame;
		dl->AddLine(ImVec2(hx, origin.y), ImVec2(hx, origin.y + kHeight), IM_COL32(255, 255, 255, 255), 2.0f);

		char text[16];
		snprintf(text, sizeof(text), "%d", h.frame);
		dl->AddText(ImVec2(hx + 3.0f, origin.y + 2.0f), IM_COL32(255, 255, 255, 255), text);
	}

	// 現在時刻のクリップ位置
	float local = 0.0f;
	const int idx = PhaseIndexAt(ad, m_time, local);
	const MotionClipData& cur = PhaseClip(ad, idx);
	if (cur.animationName == target.animationName && cur.duration > 0.0f)
	{
		const float endF = (float)ClipEndFrame(cur, totalFrames);
		const float frame = (float)cur.startFrame + cur.EvaluatePosition(local) * (endF - (float)cur.startFrame);
		const float x = origin.x + frame * pxPerFrame;
		dl->AddLine(ImVec2(x, origin.y - 3.0f), ImVec2(x, origin.y + kHeight + 3.0f), IM_COL32(255, 255, 0, 255), 2.0f);
	}

	ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + kHeight + 6.0f));
	ImGui::Dummy(ImVec2(width, 0.0f));
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// プレビュー
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void ActionEditor::DrawPreviewWindow()
{
	m_preview.DrawWindow("Action Preview", 0, [this]()
		{
			if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) { m_focused = true; }

			const AttackData* ad = CurrentAttackData();
			if (ad == nullptr) { return; }

			float local = 0.0f;
			const int idx = PhaseIndexAt(*ad, m_time, local);
			const MotionClipData& clip = PhaseClip(*ad, idx);

			float frame = (float)clip.startFrame;
			if (const auto anim = m_model.IsEnable() ? m_model.GetAnimation(clip.animationName) : nullptr)
			{
				const int total = ClipTotalFrames(*anim);
				const float endF = (float)ClipEndFrame(clip, total);
				frame += clip.EvaluatePosition(local) * (endF - frame);
			}

			const float rootDist = std::sqrt(m_rootMotionAccum.x * m_rootMotionAccum.x + m_rootMotionAccum.z * m_rootMotionAccum.z);

			char text[160];
			snprintf(text, sizeof(text), "%s  t=%.3fs  clip frame %.1f  root motion %.2fm", kPhaseNames[idx], m_time, frame, rootDist);

			const ImVec2 pos = m_preview.GetScreenPos();
			ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x + 8.0f, pos.y + 8.0f), IM_COL32(255, 255, 255, 255), text);
		});
}

// 専用カメラ・専用バッファへ、モデルと判定ワイヤーを描画する
void ActionEditor::RenderPreviewViewport()
{
	if (!m_preview.IsReady()) { return; }

	if (m_poseDirty) { EvaluatePose(); }

	m_preview.Render(m_previewTarget, [this]()
		{
			if (m_model.IsEnable())
			{
				if (m_model.NeedCalcNodeMatrices()) { m_model.CalcNodeMatrices(); }

				auto& shader = KdShaderManager::Instance().m_StandardShader;
				shader.BeginGenerateDepthMapFromLight();
				shader.DrawModel(m_model, m_modelWorld);
				shader.EndGenerateDepthMapFromLight();
				shader.BeginLit();
				shader.DrawModel(m_model, m_modelWorld);
				shader.EndLit();
			}

			DrawHitboxWires();
		});
}

// 実行時と同じ手順(フェーズごとにクリップをduration秒へ収めて再生)で、時刻m_timeのポーズを作る。
// 毎回先頭から1/60秒刻みで進めるので、シークも逆再生も同じ結果になる(ブレンドは省略)
void ActionEditor::EvaluatePose()
{
	m_poseDirty = false;
	m_rootMotionAccum = Math::Vector3::Zero;
	m_modelWorld = Math::Matrix::CreateScale(m_rootScale);

	const AttackData* ad = CurrentAttackData();
	if (ad == nullptr || !m_model.IsEnable()) { return; }

	float local = 0.0f;
	m_phaseAtTime = PhaseIndexAt(*ad, m_time, local);

	KdAnimator animator;
	RootMotionExtractor rootMotion;
	rootMotion.SetConfig(m_rootMotionConfig);

	float remaining = m_time;
	std::string prevAnim;

	for (int i = 0; i < kPhaseCount; ++i)
	{
		if (i == kPhaseCharge && !ad->chargeData.isEnabled) { continue; }

		const MotionClipData& clip = PhaseClip(*ad, i);
		const float duration = std::max(clip.duration, kSimStep);

		if (const auto anim = m_model.GetAnimation(clip.animationName))
		{
			animator.SetAnimation(anim, false, clip.startFrame, clip.endFrame);
			rootMotion.SetActive(clip.useRootMotion);
			rootMotion.NotifyAnimationChanged(clip.animationName == prevAnim);
			prevAnim = clip.animationName;

			// Playと同じ速度スケーリング(クリップの尺 ÷ duration)
			const float speed = animator.GetDuration() / duration;
			// 区間再生は実行時(ModelAnimatorComponent)と同じく、経過秒から再生位置を直接決める
			const bool useSegments = !clip.segments.empty();
			MotionClipData timing;
			if (useSegments) { timing = clip; timing.duration = duration; }
			const int steps = (int)(std::min(remaining, duration) / kSimStep + 0.0001f) + 1;

			for (int s = 0; s < steps; ++s)
			{
				rootMotion.PrepareFrame(m_model);
				if (useSegments) { animator.ApplyAtNormalizedTime(m_model.WorkNodes(), timing.EvaluatePosition((float)s * kSimStep)); }
				else { animator.AdvanceTime(m_model.WorkNodes(), kSimStep * speed); }
				rootMotion.FinalizeFrame(false);
				m_rootMotionAccum += rootMotion.ConsumeDelta();
			}
		}

		remaining -= duration;
		if (remaining < 0.0f) { break; }
	}

	m_modelWorld = Math::Matrix::CreateScale(m_rootScale) * Math::Matrix::CreateTranslation(m_rootMotionAccum);
}

// 選択中の攻撃のweaponSlotsのHitBoxを、現在のポーズに追従させて描く。Activeの間は赤、それ以外は灰
void ActionEditor::DrawHitboxWires()
{
	const AttackData* ad = CurrentAttackData();
	if (ad == nullptr || !m_model.IsEnable()) { return; }

	const bool isActive = (m_phaseAtTime == kPhaseActive);
	if (!isActive && !m_showInactiveHitbox) { return; }

	const Math::Color col = isActive ? kRedColor : Math::Color(0.5f, 0.5f, 0.5f, 1.0f);

	for (const std::string& slotName : ad->weaponSlots)
	{
		const SlotInfo* slot = FindSlot(slotName);
		if (slot == nullptr) { continue; }

		const KdModelWork::Node* node = m_model.FindNode(slot->bone);
		if (node == nullptr) { continue; }

		const Math::Matrix world = ComputeSlotWorld(slot->attachPos, slot->attachRot, slot->selfScale, m_rootScale,
			node->m_worldTransform, m_modelWorld);

		for (const ColliderShapeParams& s : slot->hitShapes)
		{
			WireFrameComponent::AddShapeWire(m_wire, ToPreviewEntry(s), world, col);
		}
	}

	m_wire.Draw();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// Prefab・攻撃テーブルの読み込みと保存
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool ActionEditor::HasAttackTable(const nlohmann::json& prefab)
{
	if (!prefab.is_object() || !prefab.contains("components") || !prefab["components"].is_array()) return false;

	for (const auto& c : prefab["components"])
	{
		if (!c.is_object()) continue;

		const std::string type = c.value("type", std::string());
		if (type != "EnemyAIController" && type != "PlayerAttackSelector") continue;
		if (c.contains("params") && c["params"].contains("attackTablePath")) return true;
	}
	return false;
}

void ActionEditor::RequestLoad(const std::string& path)
{
	if (!m_dirty) { LoadPrefab(path); return; }

	m_pendingPath = path;
	m_openPopupRequested = true;
}

// 保存に失敗したら読み込まない
void ActionEditor::DrawUnsavedConfirm(bool canSave)
{
	const auto choice = EditorFileUI::DrawUnsavedPopup(m_openPopupRequested, canSave);
	if (choice == EditorFileUI::UnsavedChoice::Discard || (choice == EditorFileUI::UnsavedChoice::Save && Save()))
	{
		LoadPrefab(m_pendingPath);
	}
}

bool ActionEditor::LoadPrefab(const std::string& path)
{
	nlohmann::ordered_json root;
	if (!JsonLoader::Load(path, root))
	{
		KdDebugGUI::Instance().AddLog("ActionEditor: Prefab読み込み失敗 %s\n", path.c_str());
		return false;
	}

	// 攻撃テーブルのパスは、EnemyAIController(敵)かPlayerAttackSelector(プレイヤー)のparamsから取る
	std::string tablePath;
	Target target = Target::Enemy;
	if (nlohmann::ordered_json* ai = FindComponent(root, "EnemyAIController"))
	{
		if (ai->contains("params")) { tablePath = (*ai)["params"].value("attackTablePath", std::string()); }
	}
	else if (nlohmann::ordered_json* sel = FindComponent(root, "PlayerAttackSelector"))
	{
		target = Target::Player;
		if (sel->contains("params")) { tablePath = (*sel)["params"].value("attackTablePath", std::string()); }
	}
	if (tablePath.empty())
	{
		KdDebugGUI::Instance().AddLog("ActionEditor: attackTablePathが見つかりません(EnemyAIController/PlayerAttackSelector)\n");
		return false;
	}

	EnemyAttackTable table;
	PlayerAttackTable playerTable;
	const bool tableLoaded = (target == Target::Player)
		? PlayerAttackTableLoader::LoadFromFile(tablePath, playerTable)
		: EnemyAttackTableLoader::LoadFromFile(tablePath, table);
	if (!tableLoaded)
	{
		KdDebugGUI::Instance().AddLog("ActionEditor: 攻撃テーブル読み込み失敗 %s\n", tablePath.c_str());
		return false;
	}

	// 保存時に残す_commentだけ、生のJSONから拾う
	m_tableComment.clear();
	nlohmann::ordered_json tableRoot;
	if (JsonLoader::Load(tablePath, tableRoot)) { m_tableComment = tableRoot.value("_comment", std::string()); }

	// モデル・アニメーションフォルダ
	std::string modelPath, animDir;
	if (nlohmann::ordered_json* mr = FindComponent(root, "ModelRender"))
	{
		if (mr->contains("params"))
		{
			const EditorUtil::ModelRef ref = EditorUtil::ReadModelRef((*mr)["params"]);
			modelPath = ref.model;
			animDir = ref.animations;
		}
	}

	// ルートモーション設定(ModelAnimatorのparams)
	m_rootMotionConfig = RootMotionConfig();
	if (nlohmann::ordered_json* ma = FindComponent(root, "ModelAnimator"))
	{
		if (ma->contains("params") && (*ma)["params"].contains("rootMotion"))
		{
			m_rootMotionConfig = ReadRootMotionConfig(ToJson((*ma)["params"]["rootMotion"]));
		}
	}

	// 跳ね返しの鎖名(BoneOffsetのparams.chains[].name)
	m_recoilChains.clear();
	if (nlohmann::ordered_json* bo = FindComponent(root, "BoneOffset"))
	{
		if (bo->contains("params") && (*bo)["params"].contains("chains") && (*bo)["params"]["chains"].is_array())
		{
			for (auto& c : (*bo)["params"]["chains"])
			{
				const std::string n = c.value("name", std::string());
				if (!n.empty()) { m_recoilChains.push_back(n); }
			}
		}
	}

	// 武器スロット(Weaponコンポーネントを持つ子)
	m_rootScale = ReadScale(root);
	m_slots.clear();
	if (root.contains("children") && root["children"].is_array())
	{
		for (auto& child : root["children"])
		{
			nlohmann::ordered_json* weapon = FindComponent(child, "Weapon");
			if (weapon == nullptr) { continue; }

			SlotInfo s;
			s.slot = weapon->contains("params") ? (*weapon)["params"].value("slot", std::string("Main")) : std::string("Main");	// 未指定は"Main"とみなす
			s.selfScale = ReadScale(child);

			if (nlohmann::ordered_json* attach = FindComponent(child, "AttachToBone"))
			{
				const nlohmann::json params = attach->contains("params") ? ToJson((*attach)["params"]) : nlohmann::json::object();
				s.bone = params.value("bone", std::string());
				try
				{
					if (params.contains("position")) { s.attachPos = params["position"].get<Math::Vector3>(); }
					if (params.contains("rotationEulerDeg") && params["rotationEulerDeg"].is_array() && params["rotationEulerDeg"].size() >= 3)
					{
						const auto& e = params["rotationEulerDeg"];
						s.attachRot = Math::Quaternion::CreateFromYawPitchRoll(
							DirectX::XMConvertToRadians(e[1].get<float>()),
							DirectX::XMConvertToRadians(e[0].get<float>()),
							DirectX::XMConvertToRadians(e[2].get<float>()));
					}
				}
				catch (const nlohmann::json::exception&) {}
			}

			if (nlohmann::ordered_json* col = FindComponent(child, "Collider"))
			{
				try
				{
					if (col->contains("params"))
					{
						const ColliderParams cp = ToJson((*col)["params"]).get<ColliderParams>();
						for (const ColliderShapeParams& shape : cp.shapes)
						{
							if (shape.name == "HitBox") { s.hitShapes.push_back(shape); }
						}
					}
				}
				catch (const nlohmann::json::exception&) {}
			}

			m_slots.push_back(std::move(s));
		}
	}

	m_prefabPath = path;
	m_target = target;
	m_table = std::move(table);
	m_playerTable = std::move(playerTable);
	m_tablePath = tablePath;
	CollectAnimNames();

	// モデル(アニメーションが未登録の時だけフォルダを読み込む)
	if (modelPath != m_modelPath || !m_model.IsEnable())
	{
		m_modelPath = modelPath;
		m_model = KdModelWork();

		if (std::shared_ptr<KdModelData> data = KdAssets::Instance().m_modeldatas.GetData(modelPath))
		{
			m_model.SetModelData(data);

			const bool hasAnim = !m_animNames.empty() && m_model.GetAnimation(m_animNames[0]);
			if (!hasAnim && !animDir.empty()) { data->LoadAnimationDirectory(animDir); }
		}
		else
		{
			KdDebugGUI::Instance().AddLog("ActionEditor: モデル読み込み失敗 %s\n", modelPath.c_str());
		}
	}

	m_previewTarget = Math::Vector3(0.0f, 0.8f * m_rootScale.y, 0.0f);
	m_history.Clear();
	m_dirty = false;
	m_loaded = true;

	m_pool = (target == Target::Player) ? Pool::PlayerAttacks : Pool::Attacks;
	m_index = -1;
	const bool noAttacks = (target == Target::Player) ? m_playerTable.attacks.empty() : m_table.attacks.empty();
	SelectAttack(m_pool, noAttacks ? -1 : 0);

	KdDebugGUI::Instance().AddLog("ActionEditor: 読み込みました %s\n", tablePath.c_str());
	return true;
}

bool ActionEditor::Save()
{
	if (!m_loaded) { return false; }

	bool saved = false;
	if (m_target == Target::Player)
	{
		saved = PlayerAttackTableLoader::SaveToFile(m_tablePath, m_playerTable);
	}
	else
	{
		nlohmann::ordered_json out;
		if (!m_tableComment.empty()) { out["_comment"] = m_tableComment; }
		out["attacks"] = m_table.attacks;
		out["gapCloserAttacks"] = m_table.gapCloserAttacks;
		saved = JsonLoader::Save(m_tablePath, out);
	}

	if (!saved)
	{
		KdDebugGUI::Instance().AddLog("ActionEditor: 保存失敗 %s\n", m_tablePath.c_str());
		return false;
	}

	m_dirty = false;
	KdDebugGUI::Instance().AddLog("ActionEditor: 保存しました %s\n", m_tablePath.c_str());

	// シーンの再読み込みはエディタを閉じた時に行う
	EditorHost::Instance().MarkSceneDirty();
	return true;
}

// テーブル内で使われているクリップ名を、重複なしで集める(Inspectorの選択候補)
void ActionEditor::CollectAnimNames()
{
	m_animNames.clear();

	auto collect = [&](const std::vector<EnemyAttackDefinition>& vec)
		{
			for (const EnemyAttackDefinition& a : vec)
			{
				for (int i = 0; i < kPhaseCount; ++i)
				{
					const std::string& n = PhaseClip(a.attackData, i).animationName;
					if (!n.empty() && std::find(m_animNames.begin(), m_animNames.end(), n) == m_animNames.end())
					{
						m_animNames.push_back(n);
					}
				}
			}
		};
	collect(m_table.attacks);
	collect(m_table.gapCloserAttacks);

	for (const PlayerAttackDefinition& a : m_playerTable.attacks)
	{
		for (int i = 0; i < kPhaseCount; ++i)
		{
			const std::string& n = PhaseClip(a.attack, i).animationName;
			if (!n.empty() && std::find(m_animNames.begin(), m_animNames.end(), n) == m_animNames.end())
			{
				m_animNames.push_back(n);
			}
		}
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 選択・編集操作
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
std::vector<EnemyAttackDefinition>& ActionEditor::PoolVec(Pool pool)
{
	return (pool == Pool::Attacks) ? m_table.attacks : m_table.gapCloserAttacks;
}

EnemyAttackDefinition* ActionEditor::CurrentAttack()
{
	if (!m_loaded || m_target != Target::Enemy) { return nullptr; }

	std::vector<EnemyAttackDefinition>& vec = PoolVec(m_pool);
	return (m_index >= 0 && m_index < (int)vec.size()) ? &vec[m_index] : nullptr;
}

PlayerAttackDefinition* ActionEditor::CurrentPlayerAttack()
{
	if (!m_loaded || m_target != Target::Player) { return nullptr; }

	std::vector<PlayerAttackDefinition>& vec = m_playerTable.attacks;
	return (m_index >= 0 && m_index < (int)vec.size()) ? &vec[m_index] : nullptr;
}

// 敵・プレイヤー共通で、選択中の攻撃のAttackData(タイムライン・プレビューが使う)
AttackData* ActionEditor::CurrentAttackData()
{
	if (m_target == Target::Player)
	{
		PlayerAttackDefinition* p = CurrentPlayerAttack();
		return (p != nullptr) ? &p->attack : nullptr;
	}

	EnemyAttackDefinition* e = CurrentAttack();
	return (e != nullptr) ? &e->attackData : nullptr;
}

const ActionEditor::SlotInfo* ActionEditor::FindSlot(const std::string& slot) const
{
	for (const SlotInfo& s : m_slots)
	{
		if (s.slot == slot) { return &s; }
	}
	return nullptr;
}

std::string ActionEditor::MakeUniqueName(const std::string& base) const
{
	return EditorUtil::MakeUniqueName(base, [this](const std::string& n)
		{
			for (const EnemyAttackDefinition& a : m_table.attacks) { if (a.name == n) return true; }
			for (const EnemyAttackDefinition& a : m_table.gapCloserAttacks) { if (a.name == n) return true; }
			return false;
		});
}

std::string ActionEditor::MakeUniqueId(const std::string& base) const
{
	return EditorUtil::MakeUniqueName(base, [this](const std::string& n) { return CountAttackId(n) > 0; });
}

int ActionEditor::CountAttackId(const std::string& id) const
{
	int count = 0;
	if (m_target == Target::Player)
	{
		for (const PlayerAttackDefinition& a : m_playerTable.attacks) { if (a.id == id) { ++count; } }
		return count;
	}

	for (const EnemyAttackDefinition& a : m_table.attacks) { if (a.id == id) { ++count; } }
	for (const EnemyAttackDefinition& a : m_table.gapCloserAttacks) { if (a.id == id) { ++count; } }
	return count;
}

// 両プールの非空idを、重複なしで集める(comboLinksの繋ぎ先候補)
std::vector<std::string> ActionEditor::CollectAttackIds() const
{
	std::vector<std::string> ids;
	if (m_target == Target::Player)
	{
		for (const PlayerAttackDefinition& a : m_playerTable.attacks)
		{
			if (!a.id.empty() && std::find(ids.begin(), ids.end(), a.id) == ids.end()) { ids.push_back(a.id); }
		}
		return ids;
	}

	for (const auto* vec : { &m_table.attacks, &m_table.gapCloserAttacks })
	{
		for (const EnemyAttackDefinition& a : *vec)
		{
			if (!a.id.empty() && std::find(ids.begin(), ids.end(), a.id) == ids.end()) { ids.push_back(a.id); }
		}
	}
	return ids;
}

void ActionEditor::SelectAttack(Pool pool, int index)
{
	m_pool = pool;
	m_index = index;
	m_time = 0.0f;
	m_playing = false;
	m_poseDirty = true;
}

void ActionEditor::ClampSelection()
{
	const int count = (m_target == Target::Player) ? (int)m_playerTable.attacks.size() : (int)PoolVec(m_pool).size();
	if (m_index >= count) { m_index = count - 1; }
	m_poseDirty = true;
}

void ActionEditor::MarkEdited()
{
	m_dirty = true;
	m_poseDirty = true;
}

void ActionEditor::PushUndo()
{
	m_history.Push({ m_table, m_playerTable });
}

void ActionEditor::Undo()
{
	Snapshot s{ m_table, m_playerTable };
	if (!m_history.Undo(s)) { return; }
	m_table = std::move(s.enemy);
	m_playerTable = std::move(s.player);

	ClampSelection();
	MarkEdited();
}

void ActionEditor::Redo()
{
	Snapshot s{ m_table, m_playerTable };
	if (!m_history.Redo(s)) { return; }
	m_table = std::move(s.enemy);
	m_playerTable = std::move(s.player);

	ClampSelection();
	MarkEdited();
}