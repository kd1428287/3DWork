#include "Application/main.h"

#include "EditorHost.h"

#ifdef EDITOR_ENABLED

#include "Common/EditorViewport.h"
#include "Tools/MapEditor.h"
#include "Tools/EffectEditor.h"
#include "Tools/ShapeEffectEditor.h"
#include "Tools/ShaderTuningEditor.h"
#include "Tools/BTEditor.h"
#include "Tools/UIEditor.h"
#include "Tools/ColliderEditor.h"
#include "Tools/ActionEditor.h"
#include "Tools/FatalityCueEditor.h"
#include "Tools/CharacterEditor.h"
#include "Tools/SlashTrailEditor.h"

#include "Application/Core/EventBus/Events/SceneEvents.h"

// DockBuilder系APIを使うために必要(公式にも初期配置構築の定番として使われる内部ヘッダ)
// ※ドッキングレイアウトはエディタ固有の関心事のためこちらに置く
#include "imgui_internal.h"

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 初期ウィンドウ配置(Unity風)
//	左：Hierarchy(全高) / 中央：Scene(上) / 右：Inspector(全高) / 下：Assets + Log(タブ)
//	imgui.ini に保存された配置が存在しない(=初回起動、またはiniを削除した直後)場合のみ呼ばれる
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
static void SetupDefaultDockLayout(ImGuiID dockspaceId)
{
	ImGui::DockBuilderRemoveNode(dockspaceId);
	ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetMainViewport()->Size);

	ImGuiID center = dockspaceId;

	// 左：Hierarchy(画面幅の18%、全高)
	ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);

	// 右：Inspector(画面幅の22%、全高)
	// ※center は既に左18%分を差し引いた幅になっているため、
	//   画面全体基準で22%になるよう比率を 0.22/(1-0.18) に補正している
	ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.22f / (1.0f - 0.18f), nullptr, &center);

	// 下：Assets + Log(画面高さの30%) 、残った部分がScene(中央上)
	ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.30f, nullptr, &center);

	ImGui::DockBuilderDockWindow("Hierarchy", left);
	ImGui::DockBuilderDockWindow("Inspector", right);
	ImGui::DockBuilderDockWindow("Scene", center);
	ImGui::DockBuilderDockWindow("Assets", bottom);
	ImGui::DockBuilderDockWindow("Log Window", bottom);	// Assetsと同じノードなのでタブ化される

	ImGui::DockBuilderFinish(dockspaceId);
}

void EditorHost::SetEnabled(bool enabled)
{
	enabled_ = enabled;
	KdInputManager::Instance().SetAxisConfineToWindowCenter("Look", !enabled_);
	Application::Instance().ShowCursolEnable(enabled_);

	// 閉じた時、編集中に保存されたデータがある場合のみシーンを再読み込みする
	if (!enabled_ && sceneDirty_) { Reload(); }
}

void EditorHost::Reload()
{
	sceneDirty_ = false;
	GLOBALEVENT->Publish(Events::ReloadingScene());
}

void EditorHost::Init(int w, int h)
{
	// 初期化済みなら動作させない
	if (imguiReady_) return;

	// Setup Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;	// ドッキング機能を有効化(要 Dear ImGui docking ブランチ)
	io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;	// マルチビューポート機能を有効化(ウィンドウを画面外に出すと別OSウィンドウになる)

	// Setup Dear ImGui style
	ImGui::StyleColorsClassic();

	// Setup Platform/Renderer bindings
	// ※ ImGui_ImplWin32_Init は hwnd 一つだけを引数に取る関数のため、サイズは渡さない
	ImGui_ImplWin32_Init(Application::Instance().GetWindowHandle());
	ImGui_ImplDX11_Init(KdDirect3D::Instance().WorkDev(), KdDirect3D::Instance().WorkDevContext());

#include "imgui/ja_glyph_ranges.h"

	ImFontConfig configDefault;
	configDefault.SizePixels = 13.0f; // ← 明示的に指定(マージ側と揃える)
	io.Fonts->AddFontDefault(&configDefault);

	ImFontConfig config;
	config.MergeMode = true;
	// 日本語対応
	io.Fonts->AddFontFromFileTTF("c:\\Windows\\Fonts\\msgothic.ttc", 13.0f, &config, glyphRangesJapanese);

	imguiReady_ = true;

	// ImGui Context生成後に各ツールを初期化
	KdDebugGUI::Instance().Init();
}

void EditorHost::BeginSceneDraw()
{
	// EditorViewportは自分では有効/無効を持たない。EditorHostが一元管理するenabled_を
	// そのまま渡すことで、「今エディタ表示中かどうか」の情報源を一箇所に集約している
	EditorViewport::Instance().BeginSceneDraw(enabled_);
}

void EditorHost::RenderPreviewViewports()
{
	// 無効な間は、プレビュー描画のコストも払わない
	if (!enabled_) { return; }

	KdShaderManager::Instance().ChangeRasterizerState(KdRasterizerState::CullNone);

	// エフェクトプレビュー専用ビューポートへの描画
	EffectEditor::Instance().RenderPreviewViewport();
	// 一枚テクスチャエフェクトのプレビュー
	ShapeEffectEditor::Instance().RenderPreviewViewport();
	// マッププレビュー
	MapEditor::Instance().RenderPreviewViewport();
	// UIプレビュー
	UIEditor::Instance().RenderPreviewViewport();
	// コライダー調整プレビュー
	ColliderEditor::Instance().RenderPreviewViewport();
	// アクション調整プレビュー
	ActionEditor::Instance().RenderPreviewViewport();
	// 致命キュー調整プレビュー
	FatalityCueEditor::Instance().RenderPreviewViewport();

	SlashTrailEditor::Instance().RenderPreviewViewport();

	KdShaderManager::Instance().UndoRasterizerState();
}

void EditorHost::Draw()
{
	// 初期化されてないなら動作させない
	if (!imguiReady_) return;

	//-----------------------------------------------------
	// フレーム開始(NewFrame三点セット)
	//-----------------------------------------------------
	ImGui_ImplDX11_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();

	// エディタ表示中のみ、ドッキングUI一式(Hierarchy/Inspector/Assets/Scene/Log)を描画する
	// (F1キーでのトグル。main.cpp Execute()内を参照)
	if (enabled_)
	{
		// 画面全体を覆うドックスペースの土台
		ImGuiID dockspaceId = ImGui::GetID("MainDockSpace");

		// このIDのノードがまだ存在しない(=imgui.iniに保存された配置が無い)場合のみ、
		// Unity風の既定レイアウトを構築する。2回目以降はユーザーが動かした配置がそのまま復元される
		if (ImGui::DockBuilderGetNode(dockspaceId) == nullptr)
		{
			SetupDefaultDockLayout(dockspaceId);
		}

		ImGui::DockSpaceOverViewport(dockspaceId, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);

		// ゲーム画面を表示するSceneウィンドウ(中身はオフスクリーンに描画されたゲーム画面)
		EditorViewport::Instance().DrawSceneWindow(enabled_);

		// ログウィンドウ
		KdDebugGUI::Instance().Update();

		// マップエディタ
		MapEditor::Instance().Update();

		// シェーダーエディタ
		ShaderTuningEditor::Instance().Update();

		// エフェクトエディタ
		EffectEditor::Instance().Update();

		// 一枚テクスチャエフェクトエディタ
		ShapeEffectEditor::Instance().Update();

		// BTエディタ
		BTEditor::Instance().Update();

		// UIエディタ
		UIEditor::Instance().Update();

		// コライダーエディタ
		ColliderEditor::Instance().Update();

		// アクションエディタ
		ActionEditor::Instance().Update();

		// 致命キューエディタ
		FatalityCueEditor::Instance().Update();

		CharacterEditor::Instance().Update();

		SlashTrailEditor::Instance().Update();
	}

	//-----------------------------------------------------
	// フレーム終了(Render〜マルチビューポート処理)
	//	ここより上にImGuiの描画はする事
	//-----------------------------------------------------
	ImGui::Render();
	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

	// マルチビューポート：ドッキングウィンドウを画面外にドラッグして分離した「別ウィンドウ」の更新・描画
	if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		ImGui::UpdatePlatformWindows();
		ImGui::RenderPlatformWindowsDefault();
	}
}

void EditorHost::Release()
{
	// 初期化されてない(または解放済み)なら何もしない
	if (!imguiReady_) return;
	imguiReady_ = false;

	// ツール側の後始末は、ImGui本体が破棄される前に行う
	// (BTEditor::Shutdown()は「ImGui本体が破棄される前に明示的に呼ぶこと」という制約あり。BTEditor.h参照)
	BTEditor::Instance().Shutdown();
	KdDebugGUI::Instance().Release();

	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
}

#endif // EDITOR_ENABLED
