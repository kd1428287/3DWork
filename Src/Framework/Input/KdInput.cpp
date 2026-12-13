#include "KdInput.h"
#include "../../Application/main.h"


// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####
// InputManager
// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 入力デバイス統合マネージャの更新
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 登録された入力デバイスのUpdateを行う
// 毎ループの初めに呼び出す必要がある
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputManager::Update()
{
	// フォーカス外は入力をリセットし、復帰時に状態を持ち越さない
	const bool focused = !m_requireFocus || Application::Instance().IsAppForeground();

	for (auto& device : m_pInputDevices)
	{
		device.second->Update(focused);
	}

	// 入力のあったデバイスを記録する。同フレームに複数あれば現在のものを優先
	bool keep = false;
	std::string next;
	for (auto& device : m_pInputDevices)
	{
		if (device.second->GetActiveState() != KdInputCollector::ActiveState::Enable) continue;
		if (!device.second->IsSomethingInput()) continue;

		if (device.first == m_lastActiveDevice) keep = true;
		else if (next.empty()) next = device.first;
	}
	if (!keep && !next.empty())
	{
		m_lastActiveDevice = next;
		++m_lastActiveDeviceVersion;
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意のアプリケーションボタンの入力状態を取得
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 全ての有効状態の入力デバイスから任意のボタンの入力状状態を取得する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
short KdInputManager::GetButtonState(std::string_view name) const
{
	short buttonState = KdInputButtonBase::Free;

	for (auto& device : m_pInputDevices)
	{
		// 有効な時のみ入力に影響を与える
		if (device.second->GetActiveState() == KdInputCollector::ActiveState::Enable)
		{
			buttonState |= device.second->GetButtonState(name);
		}
	}

	return buttonState;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意のアプリケーションボタンが「押されていない状態」か判定
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputManager::IsFree(std::string_view name) const
{
	return (GetButtonState(name) == KdInputButtonBase::Free);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意のアプリケーションボタンが「押された瞬間」か判定
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputManager::IsPress(std::string_view name) const
{
	return (GetButtonState(name) & KdInputButtonBase::Press);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意のアプリケーションボタンが「押されている状態」か判定
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputManager::IsHold(std::string_view name) const
{
	return (GetButtonState(name) & KdInputButtonBase::Hold);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意のアプリケーションボタンが「離された瞬間」か判定
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputManager::IsRelease(std::string_view name) const
{
	return (GetButtonState(name) & KdInputButtonBase::Release);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意の軸入力状態を取得
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 指定した入力デバイスの任意の軸の入力状状態を2次元ベクトルで取得する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
Math::Vector2 KdInputManager::GetAxisState(std::string_view name) const
{
	float leftValue = 0.0f, rightValue = 0.0f, topValue = 0.0f, bottomValue = 0.0f;

	for (auto& collector : m_pInputDevices)
	{
		// 有効な時のみ入力に影響を与える
		if (collector.second->GetActiveState() == KdInputCollector::ActiveState::Enable)
		{
			Math::Vector2 nowDeviceAxis;

			nowDeviceAxis = collector.second->GetAxisState(name);

			// 入力が無ければスキップ
			if (nowDeviceAxis.LengthSquared() == 0.0f) { continue; }

			// 左右の入力をX軸数値で判定
			// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
			if (nowDeviceAxis.x < 0.0f)
			{
				// 左なら最小値を保持
				leftValue = std::min(nowDeviceAxis.x, leftValue);
			}
			else
			{
				// 右なら最大値を保持
				rightValue = std::max(nowDeviceAxis.x, rightValue);
			}

			// 上下の入力をY軸数値で判定
			// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
			if (nowDeviceAxis.y < 0.0f)
			{
				// 下なら最小値を保持
				bottomValue = std::min(nowDeviceAxis.y, bottomValue);
			}
			else
			{
				// 上なら最大値を保持
				topValue = std::max(nowDeviceAxis.y, topValue);
			}
		}
	}

	// 最終的に左右と上下の入力値をそれぞれ合成したものを出力する
	return Math::Vector2(leftValue + rightValue, topValue + bottomValue);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// name軸がマウス軸であれば、カーソルの閉じ込め/再センタリングを設定する。
// GetAxisState等と同じく、登録されている全デバイスに対して名前で問い合わせる
// (呼び出し側はどのデバイスがその軸を持っているか意識しなくてよい)。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputManager::SetAxisConfineToWindowCenter(std::string_view name, bool enable)
{
	bool applied = false;

	for (auto& device : m_pInputDevices)
	{
		if (device.second->SetAxisConfineToWindowCenter(name, enable))
		{
			applied = true;
		}
	}

	return applied;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 指定デバイスのボタンに割り当てられた入力コードを取得する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputManager::GetButtonCodes(std::string_view action, std::vector<int>& out, std::string_view device) const
{
	const std::string key = device.empty() ? m_lastActiveDevice : std::string(device);

	auto it = m_pInputDevices.find(key);
	if (it == m_pInputDevices.end() || !it->second) return false;

	return it->second->GetButtonCodes(action, out);
}

bool KdInputManager::GetAxisDirectionCodes(std::string_view action, std::vector<std::vector<int>>& out, std::string_view device) const
{
	const std::string key = device.empty() ? m_lastActiveDevice : std::string(device);

	auto it = m_pInputDevices.find(key);
	if (it == m_pInputDevices.end() || !it->second) return false;

	return it->second->GetAxisDirectionCodes(action, out);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 入力コレクター（入力デバイス）の追加
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputManager::AddDevice(std::string_view name, KdInputCollector* pDevice)
{
	std::unique_ptr<KdInputCollector> pNewDevice(pDevice);

	AddDevice(name, pNewDevice);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputManager::AddDevice(std::string_view name, std::unique_ptr<KdInputCollector>& pDevice)
{
	m_pInputDevices[name.data()] = std::move(pDevice);

	// 最初に登録したデバイスを初期値にする
	if (m_lastActiveDevice.empty())
	{
		m_lastActiveDevice = name.data();
		++m_lastActiveDeviceVersion;
	}
}

const std::unique_ptr<KdInputCollector>& KdInputManager::GetDevice(std::string_view name) const
{
	auto device = m_pInputDevices.find(name.data());

	if (device == m_pInputDevices.end())
	{
		assert(0 && "KdInputManager::GetDevice:未登録のデバイスです、名前を確認してください");
	}

	return device->second;
}

std::unique_ptr<KdInputCollector>& KdInputManager::WorkDevice(std::string_view name)
{
	auto device = m_pInputDevices.find(name.data());

	if (device == m_pInputDevices.end())
	{
		assert(0 && "KdInputManager::WorkDevice:未登録のデバイスです、名前を確認してください");
	}

	return device->second;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 登録している入力コレクターを全て解放
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputManager::Release()
{
	m_pInputDevices.clear();
	m_lastActiveDevice.clear();
	++m_lastActiveDeviceVersion;
}


// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####
// InputCollector
// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 入力デバイスの入力状況更新
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 登録されたアプリケーションボタンに紐づけた入力キーを調査し、ボタンの入力状況を更新する
// 同じく軸情報の状況更新を行う
// 無効（入力を受け付けない）に設定している場合は全て入力無しにする
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputCollector::Update(bool focused)
{
	// 更新前の準備　PreUpdate
	{
		for (auto& button : m_spButtons)
		{
			button.second->PreUpdate();
		}

		for (auto& axis : m_spAxes)
		{
			axis.second->PreUpdate();
		}
	}

	// 有効 or 監視 かつ フォーカス中：ボタンの状態を更新
	if (focused && GetActiveState() != ActiveState::Disable)
	{
		for (auto& button : m_spButtons)
		{
			button.second->Update();
		}

		for (auto& axis : m_spAxes)
		{
			axis.second->Update();
		}
	}
	// 無効 or フォーカス外：全て入力されていない状態に更新
	else
	{
		for (auto& button : m_spButtons)
		{
			button.second->NoInput();
		}

		for (auto& axis : m_spAxes)
		{
			axis.second->NoInput();
			axis.second->OnFocusLost();
		}
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 何かしらの入力を検知した時に「true」を返す
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputCollector::IsSomethingInput()
{
	for (auto& button : m_spButtons)
	{
		if (!button.second) { continue; }

		// 入力を受け付けていたら「True」
		if (button.second->GetState() != KdInputButtonBase::State::Free) { return true; }
	}

	for (auto& axis : m_spAxes)
	{
		if (!axis.second) { continue; }

		// 入力を受け付けていたら「True」
		if (axis.second->GetState().LengthSquared() != 0.0f) { return true; }
	}

	// 何の入力も検知できなかった
	return false;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意のアプリケーションボタンの入力情報取得
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
short KdInputCollector::GetButtonState(std::string_view name) const
{
	const std::shared_ptr<KdInputButtonBase>& spButton = GetButton(name);

	if (!spButton)
	{
		return KdInputButtonBase::Free;
	}

	return spButton->GetState();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 任意の軸の入力情報取得
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
Math::Vector2 KdInputCollector::GetAxisState(std::string_view name) const
{
	const std::shared_ptr<KdInputAxisBase>& spAxis = GetAxis(name);

	if (!spAxis)
	{
		return Math::Vector2::Zero;
	}

	return spAxis->GetState();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// アプリケーションボタンの追加
// 生ポインタの追加関数も用意（必ず new した生ポインタを引数として渡す事
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputCollector::AddButton(std::string_view name, KdInputButtonBase* pButton)
{
	AddButton(name.data(), std::shared_ptr<KdInputButtonBase>(pButton));
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputCollector::AddButton(std::string_view name, std::shared_ptr<KdInputButtonBase> spButton)
{
	m_spButtons[name.data()] = spButton;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputCollector::AddAxis(std::string_view name, KdInputAxisBase* pAxis)
{
	AddAxis(name.data(), std::shared_ptr<KdInputAxisBase>(pAxis));
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputCollector::AddAxis(std::string_view name, std::shared_ptr<KdInputAxisBase> spAxis)
{
	m_spAxes[name.data()] = spAxis;
}

const std::shared_ptr<KdInputButtonBase> KdInputCollector::GetButton(std::string_view name) const
{
	auto buttonIter = m_spButtons.find(name.data());

	if (buttonIter == m_spButtons.end())
	{
		assert(0 && "KdInputCollector::GetButton:指定されたボタンは未登録です、名前を確認してください");

		return nullptr;
	}

	return buttonIter->second;
}

bool KdInputCollector::GetButtonCodes(std::string_view name, std::vector<int>& out) const
{
	auto it = m_spButtons.find(std::string(name));
	if (it == m_spButtons.end() || !it->second) return false;

	it->second->GetCode(out);
	return true;
}

bool KdInputCollector::GetAxisDirectionCodes(std::string_view name, std::vector<std::vector<int>>& out) const
{
	auto it = m_spAxes.find(std::string(name));
	if (it == m_spAxes.end() || !it->second) return false;

	return it->second->GetDirectionCodes(out);
}

const std::shared_ptr<KdInputAxisBase> KdInputCollector::GetAxis(std::string_view name) const
{
	auto AxisIter = m_spAxes.find(name.data());

	if (AxisIter == m_spAxes.end())
	{
		assert(0 && "KdInputCollector::GetAxis:指定された軸は未登録です、名前を確認してください");

		return nullptr;
	}

	return AxisIter->second;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// name軸がマウス軸(KdInputAxisForWindowsMouse)であれば、カーソルの
// 閉じ込め/再センタリングを設定する。呼び出し側にdynamic_pointer_castを
// 書かせないための薄いラッパー。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool KdInputCollector::SetAxisConfineToWindowCenter(std::string_view name, bool enable)
{
	auto axisIter = m_spAxes.find(name.data());
	if (axisIter == m_spAxes.end()) { return false; }

	auto mouseAxis = std::dynamic_pointer_cast<KdInputAxisForWindowsMouse>(axisIter->second);
	if (!mouseAxis) { return false; }

	mouseAxis->SetConfineToWindowCenter(enable);
	return true;
}


// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 管理しているボタンと入力軸・入力ポインタの解放
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputCollector::Release()
{
	m_spButtons.clear();
	m_spAxes.clear();
}


// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####
// InputButtonForWindows
// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 引数付きコンストラクター：キーコードを指定してボタンを作成する
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 単一のキーコード（整数）
// 複数のキーコード（初期化リスト：整数）
// 複数のキーコード（Vector配列：整数）
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
KdInputButtonForWindows::KdInputButtonForWindows(int keyCode)
{
	m_keyCodes.push_back(keyCode);
}

KdInputButtonForWindows::KdInputButtonForWindows(std::initializer_list<int> keyCodeList)
{
	for (int keyCode : keyCodeList) m_keyCodes.push_back(keyCode);
}

KdInputButtonForWindows::KdInputButtonForWindows(const std::vector<int>& keyCodeList)
{
	for (int keyCode : keyCodeList) m_keyCodes.push_back(keyCode);
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// GetAsyncKeyStateを使ってアプリケーションボタンに紐づけたキーコードの入力状況を取得
// その情報を基にアプリケーションボタンの入力状況を更新する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputButtonForWindows::Update()
{
	// 既に状態更新済み
	if (!m_needUpdate) { return; }

	short keyState = 0;

	for (int keyCode : m_keyCodes)
	{
		keyState |= GetAsyncKeyState(keyCode);
	}

	if (keyState & 0x8000)
	{
		if (m_state & Hold)
		{
			m_state &= ~Press;
		}
		else
		{
			m_state |= Press | Hold;
		}
	}
	else
	{
		if (m_state & Hold)
		{
			m_state &= ~Press;
			m_state &= ~Hold;
			m_state |= Release;
		}
		else
		{
			m_state &= ~Release;
		}
	}

	m_needUpdate = false;
}

void KdInputButtonForWindows::GetCode(std::vector<int>& ret) const
{
	// 登録された全ての入力コードを受け取る
	for (int code : m_keyCodes)
	{
		ret.push_back(code);
	}
}



// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####
// InputAxisBase
// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 軸の入力状況の取得
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 軸の数値に倍率を合成
// 限界値に設定された値を超えないようにclamp
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
Math::Vector2 KdInputAxisBase::GetState() const
{
	Math::Vector2 retAxis = m_axis * m_valueRate;

	retAxis.x = std::clamp(retAxis.x, -m_limitValue, m_limitValue);
	retAxis.y = std::clamp(retAxis.y, -m_limitValue, m_limitValue);

	return retAxis;
}


// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####
// InputAxisForWindowsKeyBoard
// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 引数付きコンストラクター：キーコードを指定して上下左右ボタンを作成・登録する
// ----- ----- ----- ----- ----- ----- ----- ----- ----- -----
// 上下左右4ボタンに1つのキーコード（整数）
// 上下左右4ボタンに複数のキーコード（初期化リスト：整数）
// 上下左右4ボタンに複数のキーコード（Vector配列：整数）
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
KdInputAxisForWindows::KdInputAxisForWindows(int upCode, int rightCode, int downCode, int leftCode)
{
	m_spDirButtons.resize(DIR::Max);

	m_spDirButtons[Up] = std::make_shared<KdInputButtonForWindows>(upCode);
	m_spDirButtons[Right] = std::make_shared<KdInputButtonForWindows>(rightCode);
	m_spDirButtons[Down] = std::make_shared<KdInputButtonForWindows>(downCode);
	m_spDirButtons[Left] = std::make_shared<KdInputButtonForWindows>(leftCode);
}

KdInputAxisForWindows::KdInputAxisForWindows(std::initializer_list<int> upCodes,
	std::initializer_list<int> rightCodes, std::initializer_list<int> downCodes, std::initializer_list<int> leftCodes)
{
	m_spDirButtons.resize(DIR::Max);

	m_spDirButtons[Up] = std::make_shared<KdInputButtonForWindows>(upCodes);
	m_spDirButtons[Right] = std::make_shared<KdInputButtonForWindows>(rightCodes);
	m_spDirButtons[Down] = std::make_shared<KdInputButtonForWindows>(downCodes);
	m_spDirButtons[Left] = std::make_shared<KdInputButtonForWindows>(leftCodes);
}

KdInputAxisForWindows::KdInputAxisForWindows(const std::vector<int>& upCodes, const std::vector<int>& rightCodes,
	const std::vector<int>& downCodes, const std::vector<int>& leftCodes)
{
	m_spDirButtons.resize(DIR::Max);

	m_spDirButtons[Up] = std::make_shared<KdInputButtonForWindows>(upCodes);
	m_spDirButtons[Right] = std::make_shared<KdInputButtonForWindows>(rightCodes);
	m_spDirButtons[Down] = std::make_shared<KdInputButtonForWindows>(downCodes);
	m_spDirButtons[Left] = std::make_shared<KdInputButtonForWindows>(leftCodes);
}

KdInputAxisForWindows::KdInputAxisForWindows(const std::shared_ptr<KdInputButtonBase> upButton,
	const std::shared_ptr<KdInputButtonBase> rightButton,
	const std::shared_ptr<KdInputButtonBase> downButton,
	const std::shared_ptr<KdInputButtonBase> leftButton)
{
	m_spDirButtons.push_back(upButton);
	m_spDirButtons.push_back(rightButton);
	m_spDirButtons.push_back(downButton);
	m_spDirButtons.push_back(leftButton);
}

bool KdInputAxisForWindows::GetDirectionCodes(std::vector<std::vector<int>>& ret) const
{
	// Up, Right, Down, Leftの順
	ret.clear();
	ret.resize(DIR::Max);

	for (size_t i = 0; i < m_spDirButtons.size() && i < ret.size(); ++i)
	{
		if (m_spDirButtons[i]) m_spDirButtons[i]->GetCode(ret[i]);
	}
	return true;
}

void KdInputAxisForWindows::PreUpdate()
{
	for (auto& button : m_spDirButtons)
	{
		button->PreUpdate();
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// GetAsyncKeyStateを使って軸に紐づけた上下左右のキーコードの入力状況を更新
// その情報を基に軸の入力状況を更新する
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputAxisForWindows::Update()
{
	m_axis = Math::Vector2::Zero;

	for (auto& dirButton : m_spDirButtons)
	{
		dirButton->Update();
	}

	if (m_spDirButtons[Up]->GetState()) { m_axis.y += 1.0f; }
	if (m_spDirButtons[Right]->GetState()) { m_axis.x += 1.0f; }
	if (m_spDirButtons[Down]->GetState()) { m_axis.y -= 1.0f; }
	if (m_spDirButtons[Left]->GetState()) { m_axis.x -= 1.0f; }
}


// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####
// InputAxisForWindowsMouse
// ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### ##### #####

KdInputAxisForWindowsMouse::KdInputAxisForWindowsMouse(int fixCode)
{
	m_spFixButton = std::make_shared<KdInputButtonForWindows>(fixCode);
}

KdInputAxisForWindowsMouse::KdInputAxisForWindowsMouse(std::initializer_list<int> fixCodes)
{
	m_spFixButton = std::make_shared<KdInputButtonForWindows>(fixCodes);
}

KdInputAxisForWindowsMouse::KdInputAxisForWindowsMouse(const std::vector<int>& fixCodes)
{
	m_spFixButton = std::make_shared<KdInputButtonForWindows>(fixCodes);
}

KdInputAxisForWindowsMouse::KdInputAxisForWindowsMouse(const std::shared_ptr<KdInputButtonBase> fixButton)
{
	m_spFixButton = fixButton;
}

void KdInputAxisForWindowsMouse::PreUpdate()
{
	if (!m_spFixButton) { return; }

	m_spFixButton->PreUpdate();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// マウスの毎フレームの移動量を使って軸の入力状況を更新
// 初めの1フレーム目はマウスの前フレーム座標が無く移動量を求められないので0ベクトル
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputAxisForWindowsMouse::Update()
{
	bool needCreateAxisState = true;
	bool needUpdatePrevPos = true;

	// 軸固定モードで固定ボタンが押されている時は軸情報を作成し、軸の中心を更新しない
	if (m_spFixButton)
	{
		m_spFixButton->Update();

		if (m_spFixButton->GetState())
		{
			needUpdatePrevPos = false;
		}
		else
		{
			needCreateAxisState = false;
		}
	}

	POINT nowPos;

	GetCursorPos(&nowPos);

	// 開始フレームではない ＋ 軸情報の生成を必要とする時
	if (!m_beginFrame && needCreateAxisState)
	{
		m_axis.x = float(nowPos.x - m_prevMousePos.x);
		m_axis.y = float(m_prevMousePos.y - nowPos.y);
	}
	else
	{
		m_axis = Math::Vector2::Zero;
	}

	if (needUpdatePrevPos)
	{
		// 座標を保持、次回以降はこの座標との差で移動量を求める
		m_prevMousePos = nowPos;
	}

	// 閉じ込めモードが有効なら、このフレームのデルタを確定させた後、
	// カーソルをウィンドウ中央へ戻す。RecenterCursor()内でm_prevMousePosも
	// 中央位置に上書きするため、次フレームの差分計算はそこを基準に行われる。
	// (needUpdatePrevPosがfalseの時=固定ボタン押下中は、そもそも軸の中心を
	//  更新しない設計と矛盾するため、その間はセンタリングをスキップする)
	// 編集パネル(別OSウィンドウ)操作中は引き戻さない
	if (m_confineEnabled && needUpdatePrevPos && Application::Instance().IsMainWindowForeground())
	{
		RecenterCursor();
	}

	m_beginFrame = false;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// カーソルをウィンドウ中央へ強制的に戻す(閉じ込め/再センタリング用)
// ウィンドウハンドルはApplication::Instance().GetWindowHandle()から都度取得する
// (ウィンドウはアプリ生存中1つだけなので、呼び出し側に持ち回らせず内部で完結させる)。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void KdInputAxisForWindowsMouse::RecenterCursor()
{
	HWND hwnd = Application::Instance().GetWindowHandle();
	if (!hwnd) { return; }

	RECT rect;
	GetClientRect(hwnd, &rect);

	POINT center{ (rect.right - rect.left) / 2, (rect.bottom - rect.top) / 2 };
	ClientToScreen(hwnd, &center);

	SetCursorPos(center.x, center.y);

	// 次フレームの差分計算がこの中央位置を基準にするよう合わせておく
	m_prevMousePos = center;
}

void KdInputAxisForWindowsMouse::SetConfineToWindowCenter(bool enable)
{
	// 状態が変わらない呼び出し(毎フレーム呼ばれる場合)では何もしない
	if (m_confineEnabled == enable) { return; }

	m_confineEnabled = enable;

	if (m_confineEnabled)
	{
		// 有効化した瞬間の生ポジションと中央位置がズレていると、
		// 次のUpdate()で巨大な移動量が発生してカメラが一瞬で暴れる。
		// それを避けるため、有効化時に一度センタリングしてから
		// 「開始フレーム」として扱い、直後の1フレームは移動量を0にする。
		RecenterCursor();
		m_beginFrame = true;
	}
}