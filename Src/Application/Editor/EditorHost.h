#pragma once

//============================================================
// EditorHost
//	・エディタ関連(EditorViewport / MapEditor / EffectEditor / ShaderTuningEditor / BTEditor / UIEditor /
//	  KdDebugGUI など)への唯一の窓口。Applicationやmain.cppはこのクラス以外のエディタ関連クラスを直接知らない。
//	・ImGuiのインフラ(Context生成/破棄、フレーム境界)と、
//	  「何を描くか(ドッキングレイアウト、各ツールのUpdate)」の判断は全てこちらが持つ。
//	・KdDebugGUI(ログウィンドウ)も他のエディタツールと同じ扱いで、
//	  Init / Update / Release をこのクラスが呼び出す。
//	・「エディタ表示を行うかどうか」の状態は、このクラスだけが保持する唯一の情報源(Single
//	  Source of Truth)。EditorViewport等の個別クラスは自分では有効/無効を持たず、
//	  EditorHostから渡された値をその都度使うだけ、という一方向の依存にしてある。
//============================================================

#ifdef EDITOR_ENABLED

class EditorHost
{
public:
	static EditorHost& Instance() { static EditorHost i; return i; }

	//=====================================================
	// エディタ表示の有効/無効(唯一のスイッチ)
	//	・falseの間は、Draw()内のドッキングUI一式とRenderPreviewViewports()
	//	  (エフェクト/マップ/UIプレビュー)が丸ごとスキップされ、BeginSceneDraw()も
	//	  ゲーム画面をオフスクリーンを経由せずバックバッファへ直接描画する側に回る。
	//	  (ImGui自体のNewFrame/Renderは継続して呼ばれるため、ImGui内部状態が壊れる心配はない)
	//=====================================================
	void SetEnabled(bool enabled);
	bool IsEnabled() const { return enabled_; }
	void ToggleEnabled() { SetEnabled(!IsEnabled()); }

	// シーン再読み込み(ダーティ方式)
	//	・シーンに影響するデータを保存したエディタは、MarkSceneDirty()を呼ぶだけでよい。
	//	  実際の再読み込みは、エディタを閉じた時(SetEnabled(false))に1回だけ行われる。
	//	・Reload()は即時に再読み込みし、ダーティ状態もクリアする
	void MarkSceneDirty() { sceneDirty_ = true; }
	void Reload();

	// アプリケーション初期化時に一度だけ呼ぶ(ImGui Context生成、フォント読み込み、KdDebugGUI初期化)
	void Init(int w, int h);

	// 3D描画開始時に毎フレーム呼ぶ(KdBeginDraw()から)
	//	IsEnabled()の値に応じて、EditorViewportがオフスクリーンに描くかバックバッファに
	//	直接描くかを切り替える
	void BeginSceneDraw();

	// メインループの描画パスから呼ぶ(Draw()の後、PostDraw()の前)
	void RenderPreviewViewports();

	// KdPostDraw()から呼ぶ。ImGui NewFrame〜各エディタ/ログのUpdate〜Render〜マルチビューポート処理まで
	void Draw();

	// アプリケーション終了時に呼ぶ(BTEditor::Shutdown / KdDebugGUI::Release → ImGui破棄の順)
	// 多重呼び出し安全
	void Release();

private:
	EditorHost() {}

	bool enabled_ = false;
	bool sceneDirty_ = false;	// エディタ内でシーンに影響するデータが保存された(閉じる時に再読み込みする)
	bool imguiReady_ = false;	// ImGui Context生成済みか(Init/Releaseの多重呼び出し防止)
};

#else

// エディタ非搭載ビルド用のダミー実装(Nullオブジェクトパターン)
//	EDITOR_ENABLEDを定義しないビルド構成(出荷相当ビルド)では、
//	このクラスの中身は空になり、エディタ関連コードは一切バイナリに含まれない。
//	呼び出し側(Application等)はこの切り替えを意識する必要が無い。
class EditorHost
{
public:
	static EditorHost& Instance() { static EditorHost i; return i; }

	void SetEnabled(bool) {}
	bool IsEnabled() const { return false; }
	void ToggleEnabled() {}

	void MarkSceneDirty() {}
	void Reload() {}

	void Init(int, int) {}
	// 何もしない = デバイス初期化時点の既定レンダーターゲット(バックバッファ)へそのまま描画される想定
	void BeginSceneDraw() {}
	void RenderPreviewViewports() {}
	void Draw() {}
	void Release() {}

private:
	EditorHost() {}
};

#endif