#pragma once


class KdInputCollector;

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 様々な入力を管理するクラス：複数のInputCollectorを管理
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// キーボードやゲームパッド等の複数の入力を同時に受付可能（各デバイスの有効無効の切り替え機能あり）
// 運用はUpdate()を毎ループの初めに呼び出す必要がある
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class KdInputManager
{
public:

	static KdInputManager& Instance()
	{
		static KdInputManager instance;
		return instance;
	}

	void Update();

	// 直近で入力のあったデバイスの登録名。入力が無い間は前回のまま
	const std::string& GetLastActiveDevice() const { return m_lastActiveDevice; }
	// 直近デバイスが切り替わるたびに増える(表示の更新判定用)
	uint32_t GetLastActiveDeviceVersion() const { return m_lastActiveDeviceVersion; }

	// deviceのactionボタンに割り当てられた入力コード(VK_*など)を返す。deviceが空なら直近のデバイス
	// 未登録のデバイス・ボタンならfalse(assertしない)
	bool GetButtonCodes(std::string_view action, std::vector<int>& out, std::string_view device = "") const;

	// deviceのaction軸の、方向ごとの入力コードを返す(上・右・下・左の順の4要素)。deviceが空なら直近のデバイス
	// キーで構成された軸のみ対象。未登録の軸・キーを持たない軸(マウスやスティック)ならfalse(assertしない)
	bool GetAxisDirectionCodes(std::string_view action, std::vector<std::vector<int>>& out, std::string_view device = "") const;

	// trueの間、アプリが前面にない時は全入力を無効化する(既定ON)
	void SetRequireFocus(bool enable) { m_requireFocus = enable; }

	// 全ての有効な入力装置からのボタン入力状態を取得
	short GetButtonState(std::string_view name) const;

	bool IsFree(std::string_view name) const;
	bool IsPress(std::string_view name) const;
	bool IsHold(std::string_view name) const;
	bool IsRelease(std::string_view name) const;

	// 全ての有効な入力装置からの軸入力状態を取得
	Math::Vector2 GetAxisState(std::string_view name) const;

	// name軸がマウス軸(KdInputAxisForWindowsMouse)であれば、カーソルの
	// 閉じ込め/再センタリングを設定する。登録されている全デバイスの中から
	// 名前が一致する軸を探して適用する(GetAxisState等と同じ、
	// 呼び出し側がデバイスの実体を意識しなくてよい名前ベースのアクセス)。
	// ウィンドウハンドルは軸側が内部で取得するため指定不要。
	// 該当する軸が1つも見つからなければfalseを返す。
	bool SetAxisConfineToWindowCenter(std::string_view name, bool enable);

	// 入力装置の登録
	void AddDevice(std::string_view name, KdInputCollector* pDevice);
	void AddDevice(std::string_view name, std::unique_ptr<KdInputCollector>& pDevice);

	const std::unique_ptr<KdInputCollector>& GetDevice(std::string_view name) const;
	std::unique_ptr<KdInputCollector>& WorkDevice(std::string_view name);

	void Release();

private:

	KdInputManager() {}
	~KdInputManager() { Release(); }

	std::unordered_map<std::string, std::unique_ptr<KdInputCollector>> m_pInputDevices;

	bool m_requireFocus = true;

	std::string m_lastActiveDevice;
	uint32_t m_lastActiveDeviceVersion = 0;
};


class KdInputButtonBase;
class KdInputAxisBase;

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 単一の入力デバイスからの入力をコレクションするクラス
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// キーボードやゲームパッド等、それぞれのInputCollecterが必要
// ゲームで使う入力Indexの管理もここで行う
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class KdInputCollector
{
public:

	enum class ActiveState
	{
		Disable,	// 無効：完全に停止している状態
		Monitoring,	// 監視：デバイスの入力を更新、アプリに入力の影響はない
		Enable,		// 有効：アプリに入力の影響を与える
	};

	KdInputCollector() {}
	~KdInputCollector() {}

	// focused=falseの時は有効/監視でも全入力を無入力にする
	void Update(bool focused = true);

	// 何かしらの入力を検知したか
	bool IsSomethingInput();

	// 任意の入力状況の取得
	short GetButtonState(std::string_view name) const;
	Math::Vector2 GetAxisState(std::string_view name) const;

	// name軸がマウス軸(KdInputAxisForWindowsMouse)であれば、カーソルの
	// 閉じ込め/再センタリングを設定する。型が違う、または該当する軸が
	// 無ければfalseを返す。ウィンドウハンドルは軸側が内部で取得するため、
	// ここでも指定不要。
	bool SetAxisConfineToWindowCenter(std::string_view name, bool enable);

	// 入力デバイスの状態の取得と設定
	ActiveState GetActiveState() const { return m_state; }
	void SetActiveState(ActiveState state) { m_state = state; }

	// アプリケーションボタンの追加：上書き
	void AddButton(std::string_view name, KdInputButtonBase* pButton);
	void AddButton(std::string_view name, std::shared_ptr<KdInputButtonBase> spButton);
	// 入力軸の追加：上書き
	void AddAxis(std::string_view name, KdInputAxisBase* pAxis);
	void AddAxis(std::string_view name, std::shared_ptr<KdInputAxisBase> spAxis);

	const std::shared_ptr<KdInputButtonBase> GetButton(std::string_view name) const;

	// ボタンに割り当てられた入力コードを取得する。未登録ならfalse(GetButtonと違いassertしない)
	bool GetButtonCodes(std::string_view name, std::vector<int>& out) const;

	// 軸の方向ごとの入力コードを取得する。未登録・キーを持たない軸ならfalse(assertしない)
	bool GetAxisDirectionCodes(std::string_view name, std::vector<std::vector<int>>& out) const;

	const std::shared_ptr<KdInputAxisBase> GetAxis(std::string_view name) const;

private:

	void Release();

	std::unordered_map<std::string, std::shared_ptr<KdInputButtonBase>> m_spButtons;

	std::unordered_map<std::string, std::shared_ptr<KdInputAxisBase>> m_spAxes;

	ActiveState m_state = ActiveState::Enable;
};


// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 単一のボタンの入力状態を保持する機能を持った基底クラス
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// ボタンの入力状態を示すBitFlag（enum State）
// BitFlagの組み合わせでボタンの入力状態をパラメータとして保持する機能を持つ
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class KdInputButtonBase
{
public:

	enum State
	{
		Free,				// 入力が無い
		Press,				// 押された瞬間
		Hold = Press << 1,	// 押している間
		Release = Press << 2// 離された瞬間
	};

	KdInputButtonBase() {}
	virtual ~KdInputButtonBase() {}

	void PreUpdate() { m_needUpdate = true; }

	virtual void Update() = 0;

	// 強制的に入力無しの状態にする
	void NoInput() { m_state = Free; }

	short GetState() const { return m_state; }

	virtual void GetCode(std::vector<int>& ret) const = 0;

protected:
	// 入力の状態
	short m_state = Free;

	// 重複しての更新を防ぐ
	bool m_needUpdate = true;
};


// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// WinAPIのGetAsyncKeyStateを利用したキー制御：マウスとキーボードの入力
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 複数の入力キーコードを登録できる
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class KdInputButtonForWindows : public KdInputButtonBase
{
public:

	// 引き付きコンストラクター
	KdInputButtonForWindows(int keyCode);
	KdInputButtonForWindows(std::initializer_list<int> keyCodeList);
	KdInputButtonForWindows(const std::vector<int>& keyCodeList);

	void Update() override;

	void GetCode(std::vector<int>& ret) const override;

private:
	std::list<int>   m_keyCodes;
};


// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 単一の軸の入力状態を保持する機能を持った基底クラス
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// ジョイスティックや十字キーなど入力を二次元の移動ベクトルに変換して保持する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class KdInputAxisBase
{
public:
	KdInputAxisBase() {}
	virtual ~KdInputAxisBase() {}

	virtual void PreUpdate() {}

	virtual void Update() = 0;

	// フォーカス喪失中に毎フレーム呼ばれる(状態の持ち越し防止用)
	virtual void OnFocusLost() {}

	// 方向ごとの入力コードを上・右・下・左の順に返す。キーで構成されていない軸はfalse
	virtual bool GetDirectionCodes(std::vector<std::vector<int>>&) const { return false; }

	// 強制的に入力無しの状態にする
	void NoInput() { m_axis = Math::Vector2::Zero; }

	void SetValueRate(float rate) { m_valueRate = rate; }
	void SetLimitValue(float limit) { m_limitValue = limit; }

	Math::Vector2 GetState() const;

protected:
	Math::Vector2	m_axis;

	// 軸の数値にかける補正
	float m_valueRate = 1.0f;

	// 軸の限界値
	float m_limitValue = FLT_MAX;
};


// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// WinAPIのGetAsyncKeyStateの入力を利用した軸制御
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 指定した上下左右のキーの入力状況を軸情報として保持する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class KdInputAxisForWindows : public KdInputAxisBase
{
public:

	// 引き付きコンストラクター
	KdInputAxisForWindows(int upCode, int rightCode, int downCode, int leftCode);
	KdInputAxisForWindows(std::initializer_list<int> upCodes, std::initializer_list<int> rightCodes,
		std::initializer_list<int> downCodes, std::initializer_list<int> leftCodes);
	KdInputAxisForWindows(const std::vector<int>& upCodes, const std::vector<int>& rightCodes,
		const std::vector<int>& downCodes, const std::vector<int>& leftCodes);
	KdInputAxisForWindows(const std::shared_ptr<KdInputButtonBase> upButton,
		const std::shared_ptr<KdInputButtonBase> rightButton,
		const std::shared_ptr<KdInputButtonBase> downButton,
		const std::shared_ptr<KdInputButtonBase> leftButton);

	void PreUpdate() override;

	void Update() override;

	bool GetDirectionCodes(std::vector<std::vector<int>>& ret) const override;

private:

	enum DIR
	{
		Up, Right, Down, Left, Max
	};

	std::vector<std::shared_ptr<KdInputButtonBase>> m_spDirButtons;
};


// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// Windowsのマウス移動を利用した軸制御
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// マウスの移動量を軸情報として保持する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class KdInputAxisForWindowsMouse : public KdInputAxisBase
{
public:

	KdInputAxisForWindowsMouse() {}

	KdInputAxisForWindowsMouse(int fixCode);
	KdInputAxisForWindowsMouse(std::initializer_list<int> fixCodes);
	KdInputAxisForWindowsMouse(const std::vector<int>& fixCodes);
	KdInputAxisForWindowsMouse(const std::shared_ptr<KdInputButtonBase> fixButton);

	void PreUpdate() override;

	void Update() override;

	// 復帰直後に巨大な移動量が出ないよう、次回を開始フレーム扱いにする
	void OnFocusLost() override { m_beginFrame = true; }

	// m_spFixButton(固定ボタン中だけ軸を有効にするモード)とは
	// 想定用途が異なるため、通常はどちらか一方のみを使うこと。
	// 無効化(enable=false)すればいつでも通常のマウス移動に戻せる
	// (メニュー画面などでカーソルを自由に動かしたい場合に使う)。
	void SetConfineToWindowCenter(bool enable);

private:

	POINT m_prevMousePos = { 0 ,0 };

	bool m_beginFrame = true;

	// マウスの1フレームの移動量ではなく、固定された中心位置からの現座標を軸情報として管理する
	// マウスで疑似ジョイスティック操作をしたり、スマホの疑似コントローラーのような動作をさせたい時に利用。
	// 押している間、軸の中心位置が固定される
	std::shared_ptr<KdInputButtonBase>	m_spFixButton;

	// --- カーソル閉じ込め/再センタリング -----------------------------------
	void RecenterCursor();

	bool m_confineEnabled = false;
};