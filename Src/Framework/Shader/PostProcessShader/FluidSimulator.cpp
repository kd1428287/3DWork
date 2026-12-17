#include "FluidSimulator.h"

#include <DirectXPackedVector.h>

namespace
{
	// 整数ハッシュによる-1〜1の値(格子点ごとの乱数)
	float Hash1(int i, int seed)
	{
		uint32_t n = static_cast<uint32_t>(i) * 374761393u + static_cast<uint32_t>(seed) * 668265263u;
		n = (n ^ (n >> 13)) * 1274126177u;
		n ^= n >> 16;

		return static_cast<float>(n & 0xFFFFu) / 32767.5f - 1.0f;
	}

	// 格子点の乱数をなめらかにつないだ1次元ノイズ(-1〜1)
	float Noise1D(float x, int seed)
	{
		int i = static_cast<int>(std::floor(x));
		float f = x - i;
		float u = f * f * (3.0f - 2.0f * f);

		return Hash1(i, seed) + (Hash1(i + 1, seed) - Hash1(i, seed)) * u;
	}

	// 粗い揺らぎに、細かい揺らぎを重ねる(周期のない自然な動き)
	float Fbm1D(float x, int seed)
	{
		return 0.65f * Noise1D(x, seed) + 0.35f * Noise1D(x * 2.3f, seed + 100);
	}

	// 現在バインドされているRT(0番)のサイズを取得する
	bool GetBoundRTSize(ID3D11DeviceContext* devCon, float& width, float& height)
	{
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
		devCon->OMGetRenderTargets(1, rtv.GetAddressOf(), nullptr);
		if (!rtv) { return false; }

		Microsoft::WRL::ComPtr<ID3D11Resource> resource;
		rtv->GetResource(resource.GetAddressOf());

		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		if (FAILED(resource.As(&texture))) { return false; }

		D3D11_TEXTURE2D_DESC desc;
		texture->GetDesc(&desc);

		width = static_cast<float>(desc.Width);
		height = static_cast<float>(desc.Height);

		return true;
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// シェーダーとRTの生成
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool FluidSimulator::Init(int simWidth, float aspect, const FloorSettings* floorSettings, float prewarmSeconds)
{
	// 全画面描画用のVSとInputLayout(KdPostProcessShaderと同じVSを使う)
	{
#include "KdPostProcessShader_VS.shaderInc"

		if (FAILED(KdDirect3D::Instance().WorkDev()->CreateVertexShader(compiledBuffer, sizeof(compiledBuffer), nullptr, &m_VS)))
		{
			assert(0 && "頂点シェーダー作成失敗(Fluid)");
			Release();
			return false;
		}

		std::vector<D3D11_INPUT_ELEMENT_DESC> layout = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		};

		if (FAILED(KdDirect3D::Instance().WorkDev()->CreateInputLayout(
			&layout[0], (UINT)layout.size(), compiledBuffer, sizeof(compiledBuffer), &m_inputLayout)))
		{
			assert(0 && "CreateInputLayout失敗(Fluid)");
			Release();
			return false;
		}
	}

	{
#include "KdFluid_PS.shaderInc"

		if (FAILED(KdDirect3D::Instance().WorkDev()->CreatePixelShader(compiledBuffer, sizeof(compiledBuffer), nullptr, &m_PS)))
		{
			assert(0 && "ピクセルシェーダー作成失敗(Fluid)");
			Release();
			return false;
		}
	}

	m_cb.Create();

	// 格子を指定の縦横比(未指定なら画面)に合わせる。テクセルが正方形になり、速度をtexel単位で等方に扱える
	if (aspect <= 0.0f)
	{
		const std::shared_ptr<KdTexture>& backBuffer = KdDirect3D::Instance().GetBackBuffer();
		aspect = static_cast<float>(backBuffer->GetWidth()) / backBuffer->GetHeight();
	}

	m_simWidth = simWidth;
	m_simHeight = (std::max)(1, static_cast<int>(simWidth / aspect + 0.5f));

	m_floorMode = (floorSettings != nullptr);
	if (m_floorMode)
	{
		m_floor = *floorSettings;
		m_worldHeight = m_floor.worldWidth / aspect;
		m_texelsPerMeter = m_simWidth / m_floor.worldWidth;
	}

	m_velocity.Create(m_simWidth, m_simHeight, DXGI_FORMAT_R16G16_FLOAT);
	// 濃度だけ高解像度にして、墨の筋がぼけないようにする
	const int densityScale = m_floorMode ? 1 : kDensityScale;
	m_density.Create(m_simWidth * densityScale, m_simHeight * densityScale, DXGI_FORMAT_R16_FLOAT);
	m_pressure.Create(m_simWidth, m_simHeight, DXGI_FORMAT_R16_FLOAT);
	m_divergence.CreateRenderTarget(m_simWidth, m_simHeight, false, DXGI_FORMAT_R16_FLOAT);
	m_curl.CreateRenderTarget(m_simWidth, m_simHeight, false, DXGI_FORMAT_R16_FLOAT);

	if (!m_floorMode)
	{
		// 占有率の計測用：縮小グリッドと、CPUへ読み戻すためのステージング
		m_gridWidth = kCoverageGridWidth;
		m_gridHeight = (std::max)(1, static_cast<int>(kCoverageGridWidth / aspect + 0.5f));
		m_coverageGrid.CreateRenderTarget(m_gridWidth, m_gridHeight, false, DXGI_FORMAT_R16_FLOAT);

		Microsoft::WRL::ComPtr<ID3D11Resource> gridResource;
		m_coverageGrid.m_RTTexture->WorkRTView()->GetResource(gridResource.GetAddressOf());
		gridResource.As(&m_coverageTexture);

		D3D11_TEXTURE2D_DESC stagingDesc;
		m_coverageTexture->GetDesc(&stagingDesc);
		stagingDesc.Usage = D3D11_USAGE_STAGING;
		stagingDesc.BindFlags = 0;
		stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		stagingDesc.MiscFlags = 0;

		for (int i = 0; i < kStagingCount; ++i)
		{
			if (FAILED(KdDirect3D::Instance().WorkDev()->CreateTexture2D(&stagingDesc, nullptr, m_staging[i].GetAddressOf())))
			{
				assert(0 && "ステージングテクスチャ作成失敗(Fluid)");
				Release();
				return false;
			}
		}
	}

	cbFluid& cb = m_cb.Work();
	cb.TexelSize = { 1.0f / m_simWidth, 1.0f / m_simHeight };
	cb.Aspect = aspect;
	cb.Diffusion = kDensityDiffusion;
	cb.Vorticity = m_floorMode ? kFloorVorticity : kVorticity;
	cb.FloorMode = m_floorMode ? 1 : 0;
	cb.InletCrop = m_floorMode ? 0.0f : kInletCrop;
	cb.Gravity = kGravity;
	cb.AmbientForce = kAmbientForce;
	cb.AmbientScale = kAmbientScale;

	if (m_floorMode)
	{
		// 長さはワールドのmで決め、格子の単位(texel)へ換算する。水流の速さは、速度の減衰とつり合う力から求める
		cb.Gravity = 0.0f;
		cb.AmbientForce = kFloorAmbientSpeed * kFloorVelocityDissipation * m_texelsPerMeter;
		cb.AmbientScale = m_worldHeight / kFloorNoiseCell;
	}

	// 画面全体に書き込む用の頂点
	m_screenVert[0] = { {-1,-1,0}, {0, 1} };
	m_screenVert[1] = { {-1, 1,0}, {0, 0} };
	m_screenVert[2] = { { 1,-1,0}, {1, 1} };
	m_screenVert[3] = { { 1, 1,0}, {1, 0} };

	m_velocity.Clear();
	m_density.Clear();
	m_pressure.Clear();

	m_prewarmSeconds = m_floorMode ? 0.0f : prewarmSeconds;
	// 先行計算の間は太さを制御しないので、下限の太さから始める
	m_streamHalfWidth = kStreamWidthMin;

	return true;
}

void FluidSimulator::Release()
{
	KdSafeRelease(m_VS);
	KdSafeRelease(m_inputLayout);
	KdSafeRelease(m_PS);

	m_cb.Release();

	m_velocity.Release();
	m_density.Release();
	m_pressure.Release();
	m_divergence.m_RTTexture.reset();
	m_curl.m_RTTexture.reset();

	m_coverageGrid.m_RTTexture.reset();
	m_coverageTexture.Reset();
	for (auto& staging : m_staging) { staging.Reset(); }
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 濃度を墨と紙の見た目に変換して、現在のレンダーターゲット全体へ描く
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::Draw()
{
	if (!m_PS) { return; }

	KdShaderManager& shaderMgr = KdShaderManager::Instance();
	ID3D11DeviceContext* devCon = KdDirect3D::Instance().WorkDevContext();

	BindPipeline();

	// 直前の描画で小さなビューポートが残っていても、描画先の全面に描く
	UINT numVP = 1;
	D3D11_VIEWPORT oldVP = {};
	devCon->RSGetViewports(&numVP, &oldVP);

	float width = 0.0f, height = 0.0f;
	bool changedVP = GetBoundRTSize(devCon, width, height);
	if (changedVP)
	{
		D3D11_VIEWPORT vp = { 0.0f, 0.0f, width, height, 0.0f, 1.0f };
		devCon->RSSetViewports(1, &vp);
	}

	shaderMgr.ChangeSamplerState(KdSamplerState::Linear_Clamp);
	shaderMgr.ChangeDepthStencilState(KdDepthStencilState::ZDisable);

	DrawQuad(Pass::Display, m_density.Read().m_RTTexture.get(), nullptr);

	shaderMgr.UndoDepthStencilState();
	shaderMgr.UndoSamplerState();

	if (changedVP) { devCon->RSSetViewports(1, &oldVP); }
}

void FluidSimulator::BindPipeline()
{
	ID3D11DeviceContext* devCon = KdDirect3D::Instance().WorkDevContext();

	if (KdShaderManager::Instance().SetVertexShader(m_VS))
	{
		devCon->IASetInputLayout(m_inputLayout);
	}
	KdShaderManager::Instance().SetPixelShader(m_PS);
	devCon->PSSetConstantBuffers(0, 1, m_cb.GetAddress());
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 1フレーム分のシミュレーション
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::Step(float deltaTime)
{
	if (!m_PS)
	{
		m_splats.clear();
		return;
	}

	KdShaderManager& shaderMgr = KdShaderManager::Instance();

	BindPipeline();

	// 既定のサンプラーは補間なしのため、線形補間+端クランプへ切り替える
	shaderMgr.ChangeSamplerState(KdSamplerState::Linear_Clamp);

	// 初回だけ、墨が広がった状態まで先に進める(GPUを使うので描画フェーズで行う)
	if (m_prewarmSeconds > 0.0f)
	{
		const int steps = static_cast<int>(m_prewarmSeconds / kMaxDeltaTime);
		m_prewarmSeconds = 0.0f;

		m_prewarming = true;
		for (int i = 0; i < steps; ++i)
		{
			Simulate(kMaxDeltaTime);
			if (i % kPrewarmFlushInterval == 0) { KdDirect3D::Instance().WorkDevContext()->Flush(); }
		}
		m_prewarming = false;
	}

	Simulate(std::clamp(deltaTime, kMinDeltaTime, kMaxDeltaTime));

	shaderMgr.UndoSamplerState();
}

void FluidSimulator::Simulate(float dt)
{
	m_cb.Work().DeltaTime = dt;

	// 床は湧き点だけ(入口・重力・乱れ・占有率の制御は使わない)
	if (m_floorMode)
	{
		UpdateSources(dt);
	}
	else
	{
		UpdateStream(dt);
		UpdateDisturbance(dt);
		UpdateSplash(dt);
		UpdateMidInk(dt);
	}
	ApplySplats(dt);
	if (!m_floorMode) { AddBuoyancy(); }
	AddAmbientFlow();

	// 速度の自己移流 → 渦度強調 → 圧力投影で非圧縮にする
	Advect(m_velocity, m_velocity, m_floorMode ? kFloorVelocityDissipation : kVelocityDissipation);
	AddVorticity();
	Project();

	// 密度を移流する(滲ませるのは床だけ) → 入口から墨を流し込む(床は濃いほど消えやすくして、飽和を防ぐ)
	if (m_floorMode) { Advect(m_velocity, m_density, kFloorDensityDissipation, kFloorDissipationGain); }
	else { Advect(m_velocity, m_density, kDensityDissipation); }
	if (m_floorMode) { Diffuse(m_density); }

	if (!m_floorMode)
	{
		Emit(Pass::EmitDensity, m_density);

		// 次の制御に使う、墨の占有率を計測する(先行計算中は読み戻しが追いつかないので省く)
		if (!m_prewarming) { MeasureCoverage(); }
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 移流：velocityで逆向きにたどった位置の値をfieldへ書き、fieldを入れ替える
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::Advect(FluidDoubleRT& velocity, FluidDoubleRT& field, float dissipation, float dissipationGain)
{
	m_cb.Work().Dissipation = dissipation;
	m_cb.Work().DissipationGain = dissipationGain;
	m_cb.Work().ClearOutside = (!m_floorMode && &field == &m_density) ? 1 : 0;

	DrawPass(Pass::Advect, velocity.Read().m_RTTexture.get(), field.Read().m_RTTexture.get(), field.Write());

	field.Swap();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 圧力投影：発散(湧き出し・吸い込み)を圧力の勾配で打ち消し、流れが回り込むようにする
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::Project()
{
	DrawPass(Pass::Divergence, m_velocity.Read().m_RTTexture.get(), nullptr, m_divergence);

	// 前フレームの圧力から始めるので、反復が少なくても収束しやすい
	for (int i = 0; i < kJacobiIterations; ++i)
	{
		DrawPass(Pass::Jacobi, m_pressure.Read().m_RTTexture.get(), m_divergence.m_RTTexture.get(), m_pressure.Write());
		m_pressure.Swap();
	}

	DrawPass(Pass::Gradient, m_pressure.Read().m_RTTexture.get(), m_velocity.Read().m_RTTexture.get(), m_velocity.Write());
	m_velocity.Swap();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 渦度強調：渦の中心へ向かう方向と直交する力を加え、数値拡散で弱まる渦を保つ
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::AddVorticity()
{
	DrawPass(Pass::Curl, m_velocity.Read().m_RTTexture.get(), nullptr, m_curl);

	DrawPass(Pass::VorticityForce, m_curl.m_RTTexture.get(), m_velocity.Read().m_RTTexture.get(), m_velocity.Write());
	m_velocity.Swap();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 拡散：隣のマスとなじませる(合計は変わらず、輪郭だけが滲む)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::Diffuse(FluidDoubleRT& field)
{
	DrawPass(Pass::Diffuse, field.Read().m_RTTexture.get(), nullptr, field.Write());
	field.Swap();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// ストリーム：左端の入口から墨を注ぎ続ける(出口は右端)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::UpdateStream(float dt)
{
	ReadCoverage();

	m_streamTime += dt;

	// 占有率の計測値をなめらかにし、目標との差から、太さの基準を少しずつ変える
	if (m_coverageValid)
	{
		if (!m_coverageFilterInit)
		{
			m_coverageFiltered = m_coverage;
			m_coverageFilterInit = true;
		}

		m_coverageFiltered += (m_coverage - m_coverageFiltered) * (1.0f - std::exp(-dt / kCoverageFilterTime));

		float error = kTargetCoverage - m_coverageFiltered;

		if (std::abs(error) > kCoverageDeadband)
		{
			float rate = std::clamp(error * kStreamWidthGain, -kStreamWidthMaxRate, kStreamWidthMaxRate);

			m_streamHalfWidth = std::clamp(m_streamHalfWidth + rate * dt, kStreamWidthMin, kStreamWidthMax);
		}
	}

	// 入口はお手本の流れの根元に置き、ノイズで少し上下させる
	float centerY = GuideY(0.0f) + kStreamCenterSwing * Fbm1D(m_streamTime * kStreamCenterSpeed, 0);

	// 濃度と太さに、ゆっくりしたゆらぎを与える(太さは基準に対する倍率)
	float densityNoise = 0.5f + 0.5f * Fbm1D(m_streamTime * kStreamDensitySpeed, 1);
	float widthScale = 1.0f + kStreamWidthVar * Fbm1D(m_streamTime * kStreamWidthVarSpeed, 2);

	cbFluid& cb = m_cb.Work();
	cb.StreamCenterY = centerY;
	cb.StreamHalfWidth = (std::max)(m_streamHalfWidth * widthScale, kStreamWidthMin * 0.5f);
	cb.StreamSpeed = kStreamSpeed;
	cb.StreamDensity = kStreamDensityMin + (kStreamDensityMax - kStreamDensityMin) * densityNoise;
	cb.Time = m_streamTime;
}

void FluidSimulator::UpdateDisturbance(float dt)
{
	m_disturbTimer -= dt;
	if (m_disturbTimer > 0.0f) { return; }

	// 乱数の代わりに、発生回数から決まるハッシュ値(0〜1)を使う
	auto rand01 = [this](int k) { return 0.5f + 0.5f * Hash1(m_disturbCount * 8 + k, 7); };

	m_disturbTimer = kDisturbIntervalMin + (kDisturbIntervalMax - kDisturbIntervalMin) * rand01(0);

	// 本流が通る辺りのランダムな位置と向きへ、墨を加えない力だけを加える
	float x = 0.1f + 0.75f * rand01(1);
	float y = GuideY(x * m_cb.Get().Aspect) + (rand01(2) - 0.5f) * 0.4f;
	Math::Vector2 pos = { x, std::clamp(y, 0.1f, 0.9f) };

	float angle = rand01(3) * DirectX::XM_2PI;
	float speed = kDisturbSpeedMin + (kDisturbSpeedMax - kDisturbSpeedMin) * rand01(4);
	float radius = kDisturbRadiusMin + (kDisturbRadiusMax - kDisturbRadiusMin) * rand01(5);

	// 速度[texel/秒]がspeedになる移動量(ApplySplatsで移動量÷dtへ戻される)
	Math::Vector2 delta = { std::cos(angle) * speed * dt / m_simWidth, std::sin(angle) * speed * dt / m_simHeight };

	m_splats.push_back({ pos, delta, radius, 0.0f });

	++m_disturbCount;
}

float FluidSimulator::GuideY(float x) const
{
	return 0.38f + 0.22f * x
		+ 0.05f * std::sin(3.2f * x - 0.35f * m_streamTime)
		+ 0.02f * std::sin(7.1f * x - 0.6f * m_streamTime + 2.0f);
}

// 出る位置を周期ごとに変え、強さをなめらかに増減させて、固定の噴き出し口に見えないようにする
void FluidSimulator::UpdateMidInk(float dt)
{
	for (int i = 0; i < kMidInkCount; ++i)
	{
		float cycle = m_streamTime / kMidInkPeriod + static_cast<float>(i) / kMidInkCount;
		int n = static_cast<int>(cycle);
		float phase = cycle - n;

		auto rand01 = [n, i](int k) { return 0.5f + 0.5f * Hash1(n * kMidInkCount + i, 41 + k); };

		float drift = kStreamSpeed * kMidInkDriftRatio * phase * kMidInkPeriod / m_simWidth;
		float x = 0.45f + 0.4f * rand01(0) + drift;
		float y = GuideY(x * m_cb.Get().Aspect) + (rand01(1) - 0.5f) * 0.2f;
		float radius = kMidInkRadiusMin + (kMidInkRadiusMax - kMidInkRadiusMin) * rand01(2);
		float amount = kMidInkRate * std::sin(DirectX::XM_PI * phase) * dt;

		Splat(m_density, Pass::SplatDensity, { x, y }, radius, { amount, 0.0f, 0.0f });
	}
}

// 本流の上側へ、速度を持たない小さな墨の点を置く
void FluidSimulator::UpdateSplash(float dt)
{
	m_splashTimer -= dt;
	if (m_splashTimer > 0.0f) { return; }
	m_splashTimer = kSplashInterval;

	auto rand01 = [this](int k) { return 0.5f + 0.5f * Hash1(m_splashCount * 4 + k, 31); };

	float x = 0.6f * rand01(0);
	float y = GuideY(x * m_cb.Get().Aspect) - (0.03f + 0.2f * rand01(1));

	// 2乗して、大きい粒がまれに混じるようにする
	float size = rand01(2) * rand01(2);
	float radius = kSplashRadiusMin + (kSplashRadiusMax - kSplashRadiusMin) * size;

	m_splats.push_back({ { x, y }, { 0.0f, 0.0f }, radius, kSplashDensity });

	++m_splashCount;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 床モードの湧き点：ノイズで漂い、湧いては薄れる。濃度だけを加える
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::UpdateSources(float dt)
{
	m_streamTime += dt;
	m_cb.Work().Time = m_streamTime;

	const float radius = kFloorSourceRadius / m_worldHeight;
	const float driftTime = m_streamTime * kFloorSourceDriftSpeed;

	for (int i = 0; i < m_floor.sourceCount; ++i)
	{
		// 湧き具合のノイズが負の間は止まる
		float pulse = std::clamp(0.2f + Fbm1D(m_streamTime * kFloorSourcePulseSpeed, 100 + i), 0.0f, 1.0f);
		if (pulse < 0.01f) { continue; }

		// 基準位置は番号から決め、そこを中心にゆっくり漂わせる
		Math::Vector2 pos = {
			0.5f + 0.45f * Hash1(i, 11) + kFloorSourceSwing / m_floor.worldWidth * Fbm1D(driftTime, 200 + i * 2),
			0.5f + 0.45f * Hash1(i, 12) + kFloorSourceSwing / m_worldHeight * Fbm1D(driftTime, 201 + i * 2) };
		pos.x = std::clamp(pos.x, 0.05f, 0.95f);
		pos.y = std::clamp(pos.y, 0.05f, 0.95f);

		Splat(m_density, Pass::SplatDensity, pos, radius, { kFloorSourceRate * pulse * dt, 0.0f, 0.0f });
	}
}

void FluidSimulator::Emit(Pass pass, FluidDoubleRT& field)
{
	DrawPass(pass, field.Read().m_RTTexture.get(), nullptr, field.Write());
	field.Swap();
}

void FluidSimulator::AddAmbientFlow()
{
	DrawPass(Pass::Ambient, m_velocity.Read().m_RTTexture.get(), nullptr, m_velocity.Write());
	m_velocity.Swap();
}

void FluidSimulator::AddBuoyancy()
{
	DrawPass(Pass::Buoyancy, m_velocity.Read().m_RTTexture.get(), m_density.Read().m_RTTexture.get(), m_velocity.Write());
	m_velocity.Swap();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 占有率の計測：濃度を縮小グリッドへ平均してステージングへコピーする(読み取りは数フレーム後)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::MeasureCoverage()
{
	if (++m_measureFrame < kMeasureInterval) { return; }
	m_measureFrame = 0;

	// 読み取りが追いついていない間は、未読のバッファを上書きしないよう見送る
	if (m_stagingPending >= kStagingCount) { return; }

	m_cb.Work().DstSize = { static_cast<float>(m_gridWidth), static_cast<float>(m_gridHeight) };
	DrawPass(Pass::Coverage, m_density.Read().m_RTTexture.get(), nullptr, m_coverageGrid);

	KdDirect3D::Instance().WorkDevContext()->CopyResource(m_staging[m_stagingWrite].Get(), m_coverageTexture.Get());

	m_stagingWrite = (m_stagingWrite + 1) % kStagingCount;
	++m_stagingPending;
}

// コピーが終わったものを古い順に読み取り、最新の値を占有率とする(GPUは待たない)
void FluidSimulator::ReadCoverage()
{
	ID3D11DeviceContext* devCon = KdDirect3D::Instance().WorkDevContext();

	while (m_stagingPending > 0)
	{
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(devCon->Map(m_staging[m_stagingRead].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped)))
		{
			return;
		}

		double sum = 0.0;

		for (int y = 0; y < m_gridHeight; ++y)
		{
			const uint16_t* row = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch);

			for (int x = 0; x < m_gridWidth; ++x)
			{
				sum += DirectX::PackedVector::XMConvertHalfToFloat(row[x]);
			}
		}

		devCon->Unmap(m_staging[m_stagingRead].Get(), 0);

		m_coverage = static_cast<float>(sum / (m_gridWidth * m_gridHeight));
		m_coverageValid = true;

		m_stagingRead = (m_stagingRead + 1) % kStagingCount;
		--m_stagingPending;
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 墨の入力を記録する(反映は次のStep())
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::AddSplat(const Math::Vector2& posUV, const Math::Vector2& deltaUV, float radius, float density)
{
	if (!m_PS || radius <= 0.0f) { return; }

	if (m_floorMode)
	{
		m_splats.push_back({ posUV, deltaUV, radius, density });
		return;
	}

	// ウィンドウ外からの復帰などで位置が飛んだ入力は捨てる
	Math::Vector2 moved = { deltaUV.x * m_cb.Get().Aspect, deltaUV.y };
	if (moved.Length() > kMaxInputJump) { return; }

	// 画面座標を、左端を隠した表示範囲の座標へ直す
	const float scale = 1.0f - kInletCrop;
	m_splats.push_back({ { kInletCrop + posUV.x * scale, posUV.y }, { deltaUV.x * scale, deltaUV.y }, radius, density * kInputDensityScale });
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 記録した入力を、移動量から求めた速度と濃度として加える
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::ApplySplats(float dt)
{
	for (const SplatRequest& s : m_splats)
	{
		// 速度はtexel/秒。急な大移動で暴れないよう上限を設ける
		Math::Vector2 vel = { s.Delta.x * m_simWidth / dt, s.Delta.y * m_simHeight / dt };
		float speed = vel.Length();
		if (speed > kMaxSplatSpeed) { vel *= kMaxSplatSpeed / speed; }

		// 高速移動で点線にならないよう、軌跡を半径の半分刻みで補間する
		Math::Vector2 aspectDelta = { s.Delta.x * m_cb.Get().Aspect, s.Delta.y };
		int n = std::clamp(static_cast<int>(std::ceil(aspectDelta.Length() / (s.Radius * 0.5f))), 1, kMaxSplatSubdivision);

		Math::Vector2 prev = s.Pos - s.Delta;

		for (int i = 0; i < n; ++i)
		{
			Math::Vector2 pos = prev + s.Delta * (static_cast<float>(i + 1) / n);

			// 分割数で割り、軌跡全体の入力量が分割数に依らないようにする
			Splat(m_velocity, Pass::SplatVelocity, pos, s.Radius, { vel.x / n, vel.y / n, 0.0f });
			if (s.Density > 0.0f)
			{
				Splat(m_density, Pass::SplatDensity, pos, s.Radius, { s.Density / n, 0.0f, 0.0f });
			}
		}
	}

	m_splats.clear();
}

void FluidSimulator::Splat(FluidDoubleRT& field, Pass pass, const Math::Vector2& posUV, float radius, const Math::Vector3& value)
{
	cbFluid& cb = m_cb.Work();
	cb.SplatPos = posUV;
	cb.SplatRadius = radius;
	cb.SplatValue = value;

	DrawPass(pass, field.Read().m_RTTexture.get(), nullptr, field.Write());

	field.Swap();
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 全画面描画1回分。RT・ビューポートは描画後に元へ戻す
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
void FluidSimulator::DrawPass(Pass pass, KdTexture* src0, KdTexture* src1, KdRenderTargetPack& dst)
{
	KdRenderTargetChanger rtChanger;
	if (!rtChanger.ChangeRenderTarget(dst)) { return; }

	DrawQuad(pass, src0, src1);

	rtChanger.UndoRenderTarget();
}

void FluidSimulator::DrawQuad(Pass pass, KdTexture* src0, KdTexture* src1)
{
	ID3D11DeviceContext* devCon = KdDirect3D::Instance().WorkDevContext();

	m_cb.Work().Pass = static_cast<int>(pass);
	m_cb.Write();

	if (src0) { devCon->PSSetShaderResources(0, 1, src0->WorkSRViewAddress()); }
	if (src1) { devCon->PSSetShaderResources(1, 1, src1->WorkSRViewAddress()); }

	KdDirect3D::Instance().DrawVertices(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, 4, &m_screenVert[0], sizeof(Vertex));

	// 次のパスで書き込み先になるRTがSRVに残らないよう外す
	ID3D11ShaderResourceView* nullSRV[2] = {};
	devCon->PSSetShaderResources(0, 2, nullSRV);
}
