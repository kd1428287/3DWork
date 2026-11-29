#pragma once

//============================================================
// KdDebugGUI
//	・ログウィンドウ(Log Window)を提供するエディタツールの一つ。
//	  MapEditorなどと同様に、EditorHostから Init / Update / Release が呼ばれる。
//	・ImGuiのContext生成/破棄やフレーム境界はEditorHostの責務。このクラスは関知しない。
//	・AddLog/ClearLogはどこからでも呼べる(エディタ非搭載ビルドでは何もしない)。
//============================================================

struct ImGuiAppLog;	// 実体はKdDebugGUI.cpp

class KdDebugGUI
{
public:
	// EditorHost::Init()から、ImGui Context生成後に呼ばれる
	void Init();

	// EditorHost::Draw()から毎フレーム呼ばれる(Log Windowを描画する)
	void Update();

	// EditorHost::Release()から、ImGui破棄より前に呼ばれる
	void Release();

	void AddLog(const char* fmt, ...);
	void ClearLog();

private:
	std::unique_ptr<ImGuiAppLog> m_uqLog;

	//=====================================================
	// シングルトンパターン
	//=====================================================
private:
	KdDebugGUI();
	~KdDebugGUI();	// unique_ptr<ImGuiAppLog>が不完全型のためcpp側で定義

public:
	static KdDebugGUI& Instance() {
		static KdDebugGUI Instance;
		return Instance;
	}
};