// 접속·송수신·패킷 틀(옛 BotEngine.cpp에서 옮김, CC4b) — 논블로킹 소켓 연결, 로그인 송신, 재시도, 수신 버퍼 → 패킷 단위
#include "Bot/BotInternal.h"

namespace BotDetail
{
void CloseBot(Bot& b, bool unexpected)
{
	if (b.sock != INVALID_SOCKET)
	{
		closesocket(b.sock);
		b.sock = INVALID_SOCKET;
	}
	if (b.state == BotState::LoggingIn || b.state == BotState::InGame)
	{
		GStat.connected.fetch_sub(1);
		if (b.state == BotState::InGame) GStat.inGame.fetch_sub(1);
	}
	if (unexpected && !GShuttingDown.load()) GStat.unexpectedClose.fetch_add(1);
	b.state = BotState::Closed;
	b.rbuf.clear();
	b.rpos = 0;
	b.pending.clear();
	b.monsters.clear();
	b.deadMonsters.clear();
}

// 로그인 재시도 예약(A5.2, D-300): 1·2·4·…·30초(±25%) 뒤 다시 접속한다. 횟수를 넘으면 포기(loginGiveUp)
void ScheduleRetry(Bot& b)
{
	if (GShuttingDown.load()) return;
	if (b.retryCount >= GConfig.loginRetries) { GStat.loginGiveUp.fetch_add(1); b.retryAtUs = 0; return; }
	const long long baseMs = min(30000LL, 1000LL << min(b.retryCount, 5));
	const long long jitter = baseMs / 4;
	b.retryAtUs = NowUs() + (baseMs - jitter + rand() % (2 * jitter + 1)) * 1000LL;
	++b.retryCount;
	GStat.loginRetry.fetch_add(1);
}

bool FlushPending(Bot& b)
{
	while (!b.pending.empty())
	{
		int n = send(b.sock, reinterpret_cast<const char*>(b.pending.data()), static_cast<int>(b.pending.size()), 0);
		if (n == SOCKET_ERROR)
			return WSAGetLastError() == WSAEWOULDBLOCK;
		b.pending.erase(b.pending.begin(), b.pending.begin() + n);
	}
	return true;
}

void SendPacket(Bot& b, uint16_t id, const google::protobuf::Message& msg)
{
	const size_t payload = msg.ByteSizeLong();
	vector<uint8_t> out(sizeof(Header) + payload);
	Header h{ static_cast<uint16_t>(out.size()), id };
	memcpy(out.data(), &h, sizeof(h));
	(void)msg.SerializeToArray(out.data() + sizeof(h), static_cast<int>(payload));   // 크기는 위에서 쟀고 proto3라 실패하지 않음 — 36.x [[nodiscard]](CC4f)

	if (b.pending.size() > (1u << 20)) { GStat.sendDropped.fetch_add(1); return; }

	if (b.pending.empty())
	{
		int n = send(b.sock, reinterpret_cast<const char*>(out.data()), static_cast<int>(out.size()), 0);
		if (n == SOCKET_ERROR)
		{
			if (WSAGetLastError() != WSAEWOULDBLOCK) return; // 오류는 poll 쪽에서 닫힘 처리
			n = 0;
		}
		if (static_cast<size_t>(n) < out.size())
			b.pending.insert(b.pending.end(), out.begin() + n, out.end());
	}
	else
	{
		b.pending.insert(b.pending.end(), out.begin(), out.end());
	}
	GStat.pktSent.fetch_add(1);
}

void StartConnect(Bot& b)
{
	GStat.connectAttempts.fetch_add(1);

	b.sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (b.sock == INVALID_SOCKET) { GStat.connectFail.fetch_add(1); b.state = BotState::Closed; ScheduleRetry(b); return; }

	u_long nonBlocking = 1;
	ioctlsocket(b.sock, FIONBIO, &nonBlocking);
	BOOL noDelay = TRUE;
	setsockopt(b.sock, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));

	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(static_cast<u_short>(GConfig.port));
	inet_pton(AF_INET, GConfig.host.c_str(), &addr.sin_addr);

	b.connectStartUs = NowUs();
	if (b.firstConnectUs == 0) b.firstConnectUs = b.connectStartUs;
	b.state = BotState::Connecting;
	if (connect(b.sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR &&
		WSAGetLastError() != WSAEWOULDBLOCK)
	{
		GStat.connectFail.fetch_add(1);
		closesocket(b.sock);
		b.sock = INVALID_SOCKET;
		b.state = BotState::Closed;
		ScheduleRetry(b);
	}
}

void OnConnected(Bot& b)
{
	GStat.connectOk.fetch_add(1);
	GStat.connected.fetch_add(1);
	b.state = BotState::LoggingIn;

	if (GConfig.accountLogin)
	{
		// SQL로 미리 만든 부하 시험 계정(D-296)으로 일반 로그인한다 — 로그인·아이템·저장이 실제 플레이어와 같은 DB 경로
		Protocol::CS_LOGIN_PACKET login;
		login.set_account_id("bot_" + to_string(b.index + GConfig.accountStart));
		login.set_account_pw("1234");
		b.loginSentUs = NowUs();
		SendPacket(b, Protocol::CS_LOGIN, login);
		return;
	}
	if (GConfig.body == "female")
	{
		// 여성 체형 계정은 먼저 가입(이미 있으면 서버가 무시)하고 잠시 뒤 일반 로그인한다. (dummy 계정은 MALE)
		Protocol::CS_SIGNUP_PACKET signup;
		signup.set_account_id("fem_" + to_string(b.index));
		signup.set_account_pw("1234");
		signup.set_player_type(Protocol::PLAYER_TYPE_FEMALE);
		SendPacket(b, Protocol::CS_SIGNUP, signup);
		b.loginDueUs = NowUs() + 700 * 1000LL;
		return;
	}

	Protocol::CS_LOGIN_PACKET login;
	login.set_account_id("bot_" + to_string(b.index));
	login.set_account_pw("1234");
	login.set_is_dummy(true);   // 서버가 dummy 계정으로 치환한다([Debug] AllowDummyLogin일 때만, D-291)
	b.loginSentUs = NowUs();
	SendPacket(b, Protocol::CS_LOGIN, login);
}


// 수신 버퍼에서 완성된 패킷을 모두 처리한다. 프레임이 잘못되면 false.
bool ProcessRecvBuffer(Bot& b, SampleBuffer& samples)
{
	while (b.rbuf.size() - b.rpos >= sizeof(Header))
	{
		Header h;
		memcpy(&h, b.rbuf.data() + b.rpos, sizeof(h));
		if (h.size < sizeof(Header)) { GStat.protocolError.fetch_add(1); return false; }
		if (b.rbuf.size() - b.rpos < h.size) break;

		GStat.pktRecv.fetch_add(1);
		HandlePacket(b, samples, h.id, b.rbuf.data() + b.rpos + sizeof(Header), h.size - static_cast<int>(sizeof(Header)));
		b.rpos += h.size;
	}
	if (b.rpos > 0 && b.rpos == b.rbuf.size()) { b.rbuf.clear(); b.rpos = 0; }
	else if (b.rpos > 65536) { b.rbuf.erase(b.rbuf.begin(), b.rbuf.begin() + b.rpos); b.rpos = 0; }
	return true;
}

}
